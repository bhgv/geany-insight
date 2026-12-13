/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Own delivery components, their cooperative virtual clock, and one worker interruption per case.
 * RU: Управляет компонентами доставки, их виртуальными часами и одной остановкой воркера на сценарий. */
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {randomUUID} = require('node:crypto');
const {setTimeout: wait} = require('node:timers/promises');
const development = require('./ai_browser_server.cjs');
const {sourceLocation} = require('./ai_browser_experiment_fault.cjs');
const {openTransport, validTransport} = require('./ai_browser_experiment_transport.cjs');
const {requestId} = require('./ai_browser_experiment_tabs.cjs');
const ACTIONS = new Set(['start-worker', 'restart-worker-at-fault', 'advance-clock', 'await-delivery', 'observe-delivery', 'switch-server', 'migrate-delivery', 'rollback-delivery', 'requeue-delivery']);
const CHECK = /^delivery:[A-Za-z][A-Za-z0-9_-]{0,39}$/;
const MAX_ADVANCE = 7 * 86400000;

/* EN: Return whether name is a delivery controller action, rather than a browser-tab action.
 * RU: Проверяет, относится ли name к управлению доставкой, а не к действию вкладки. */
function isDeliveryAction(name) {
    return ACTIONS.has(name) || name === 'start-race-worker' || name === 'hold-worker' || name === 'resume-worker' || name === 'renew-worker-lease';
}

/* EN: Accept only a bounded literal argv for the owned component and its optional version label.
 * RU: Разрешает только ограниченный argv принадлежащего прогону компонента и его метку версии. */
function validComponent(component) {
    return component && Array.isArray(component.command) && component.command.length > 0 && component.command.length <= 20 &&
        component.command.every(value => typeof value === 'string' && value.length > 0 && value.length <= 1200 && !value.includes('\0')) &&
        (component.version === undefined || (typeof component.version === 'string' && /^[A-Za-z0-9_.-]{1,60}$/.test(component.version))) &&
        (component.directory === undefined || !!sourceLocation(component.directory, 1)[0]);
}

/* EN: Validate delivery options and the order of controller actions in item before starting any child process.
 * RU: Проверяет параметры доставки и порядок шагов item до запуска процессов. */
function validateDelivery(item, objects) {
    const delivery = item.delivery;
    const actions = item.steps.filter(step => isDeliveryAction(step?.action));
    const phases = [...(item.api ?? []), ...(item.database ?? [])].flatMap(check =>
        check && typeof check === 'object' ? [check.phase, ...Object.keys(check)] : []).filter(phase => CHECK.test(phase ?? ''));
    if (delivery === undefined && actions.length === 0 && phases.length === 0) return;
    if (!delivery || !objects || !validComponent(objects.receiver) || !validComponent(objects.worker) ||
        (delivery.receiver !== undefined && !validComponent(delivery.receiver)) ||
        (delivery.worker !== undefined && !validComponent(delivery.worker)) ||
        (delivery.server !== undefined && !validComponent(delivery.server)) ||
        (delivery.migrateAt !== undefined && !['worker-start', 'manual'].includes(delivery.migrateAt)) ||
        (delivery.versions !== undefined && (!Array.isArray(delivery.versions) || !delivery.versions.length ||
            delivery.versions.length > 4 || delivery.versions.some(component => !validComponent(component)))) ||
        !validTransport(delivery.transport) ||
        (delivery.fault !== undefined && delivery.fault !== 'after-send') ||
        (objects.startMs !== undefined && (!Number.isSafeInteger(objects.startMs) || objects.startMs < 0 ||
            objects.startMs > 4102444800000)))
        throw new Error('Declare valid receiver and worker commands, versions and a delivery clock.');
    let started = false;
    let restarted = false;
    let migrated = false;
    let rolledBack = false;
    const checks = new Set();
    for (const step of actions) {
        if (step.timeoutMs !== undefined && (!Number.isInteger(step.timeoutMs) || step.timeoutMs < 100 || step.timeoutMs > 5000))
            throw new Error('Delivery waits must be between 100 and 5000 milliseconds.');
        if (isDeliveryAction(step.action) && !ACTIONS.has(step.action)) {
            if (step.action === 'start-race-worker') started = true;
        } else if (step.action === 'start-worker') {
            if (started) throw new Error('A delivery case may start its worker once.');
            started = true;
        } else if (step.action === 'restart-worker-at-fault') {
            if (!started || restarted || delivery.fault !== 'after-send')
                throw new Error('Restart an armed worker once, after starting it.');
            restarted = true;
        } else if (step.action === 'advance-clock') {
            if (!Number.isInteger(step.milliseconds) || step.milliseconds < 1 || step.milliseconds > MAX_ADVANCE)
                throw new Error('Advance the virtual clock by one millisecond to seven days.');
        } else if (step.action === 'switch-server') {
            if (!Number.isInteger(step.version) || !delivery.versions?.[step.version])
                throw new Error('Select a declared server version by its zero-based index.');
        } else if (step.action === 'requeue-delivery') {
            if (!started) throw new Error('Start the delivery worker before requeuing jobs.');
        } else if (step.action === 'migrate-delivery') {
            if (delivery.migrateAt !== 'manual' || migrated) throw new Error('Schedule one manual migration.');
            migrated = true;
        } else if (step.action === 'rollback-delivery') {
            if (delivery.migrateAt !== 'manual' || !migrated || rolledBack)
                throw new Error('Schedule rollback after the manual migration.');
            rolledBack = true;
        } else {
            const phase = 'delivery:' + step.check;
            if (!CHECK.test(phase) || !phases.includes(phase)) throw new Error('Choose a declared delivery checkpoint.');
            checks.add(phase);
        }
    }
    if (!started || (delivery.migrateAt === 'manual' && !migrated) || (delivery.fault && !restarted) || phases.some(phase => !checks.has(phase)))
        throw new Error('Start the worker and schedule all declared delivery checkpoints and faults.');
}

/* EN: Resolve a component's optional source directory within root, including realpath containment.
 * RU: Разрешает необязательный каталог компонента внутри root с учётом символических ссылок. */
function componentDirectory(root, component) {
    if (!component?.directory) return root;
    const directory = fs.realpathSync(path.join(root, component.directory));
    const relative = path.relative(root, directory);
    if (relative === '..' || relative.startsWith('..' + path.sep) || path.isAbsolute(relative) || !fs.statSync(directory).isDirectory())
        throw new Error('Choose a component directory within the experiment checkout.');
    return directory;
}

/* EN: Atomically publish one small JSON control record to a private fixture path.
 * RU: Атомарно публикует небольшую управляющую JSON-запись по закрытому пути. */
function publish(filename, record) {
    const pending = filename + '.pending';
    fs.writeFileSync(pending, JSON.stringify(record), {mode: 0o600});
    fs.renameSync(pending, filename);
}

/* EN: Read a small regular JSON control record or return null before it has been published.
 * RU: Читает небольшой обычный JSON-файл или возвращает null до публикации. */
function read(filename) {
    if (!fs.existsSync(filename)) return null;
    const stat = fs.lstatSync(filename);
    if (!stat.isFile() || stat.size > 4096) throw new Error('Invalid delivery control record.');
    return JSON.parse(fs.readFileSync(filename, 'utf8'));
}

class Delivery {
    /* EN: Prepare controls for item using the owned database env, source root and scenario deadline.
     * RU: Готовит управление item с окружением своей БД, корнем исходников и сроком сценария. */
    constructor(config, item, folder, webRoot, env, emit, deadline) {
        this.options = item.delivery;
        this.fixture = config.plan.experiment.delivery;
        this.webRoot = webRoot;
        this.emit = emit;
        this.deadline = deadline;
        this.receiver = null;
        this.worker = null;
        this.closed = false;
        this.closing = null;
        this.current = null;
        this.origin = '';
        this.time = this.fixture.startMs ?? 1700000000000;
        this.clock = path.join(folder, 'delivery-clock.json');
        this.tick = path.join(folder, 'delivery-worker-tick.json');
        this.marker = path.join(folder, 'delivery-worker-fault.json');
        this.generation = '';
        this.token = randomUUID();
        this.env = {...env, GEANY_EXPERIMENT_CLOCK: this.clock};
        publish(this.clock, {nowMs: this.time});
    }

    /* EN: Launch one loopback component from a typed command with role-specific fixture environment.
     * RU: Запускает локальный компонент по типизированной команде с окружением его роли. */
    async launch(component, role, extra = {}) {
        const version = component.version ?? 'default';
        if (this.closed) throw new Error('The delivery fixture is closed.');
        const process = await development.start(component.command, componentDirectory(this.webRoot, component),
            Math.max(0.1, Math.min(20, (this.deadline - Date.now()) / 1000)),
            {...this.env, ...extra, GEANY_EXPERIMENT_COMPONENT: role, GEANY_EXPERIMENT_COMPONENT_VERSION: version}, undefined, false);
        if (this.closed) {
            await process.close();
            throw new Error('The delivery fixture was closed while starting ' + role + '.');
        }
        this.emit('SERVICE', '', 'started', '', 0, `${role} ${version} ready`);
        return process;
    }

    /* EN: Start the receiver before the app and expose its address to other owned components.
     * RU: Запускает получателя раньше приложения и передаёт адрес остальным тестовым компонентам. */
    async open() {
        this.receiver = await this.launch(this.options.receiver ?? this.fixture.receiver, 'receiver');
        this.origin = this.receiver.origin;
        if (this.options.transport) this.transport = await openTransport(this.origin, this.options.transport, this.emit);
        this.env.GEANY_EXPERIMENT_RECEIVER_URL = this.transport?.origin ?? this.origin;
    }

    /* EN: Wait for predicate within the scenario and this action's deadline; report whether it became true.
     * RU: Ждёт predicate до срока шага и сценария и сообщает, выполнилось ли условие. */
    async until(predicate, timeout) {
        const deadline = Math.min(this.deadline, Date.now() + timeout);
        while (!this.closed && Date.now() < deadline) {
            if (await predicate(deadline)) return true;
            await wait(25);
        }
        return false;
    }

    /* EN: Start one worker generation. Arm the cooperative checkpoint for the initial process only.
     * RU: Запускает очередной процесс воркера. Только первый процесс получает контрольную точку. */
    async startWorker(armed) {
        this.generation = randomUUID();
        this.worker = await this.launch(this.options.worker ?? this.fixture.worker, 'worker', {
            GEANY_EXPERIMENT_WORKER_GENERATION: this.generation,
            GEANY_EXPERIMENT_WORKER_TICK: this.tick,
            GEANY_EXPERIMENT_WORKER_FAULT_TOKEN: armed ? this.token : '',
            GEANY_EXPERIMENT_WORKER_FAULT_FILE: armed ? this.marker : ''
        });
    }

    /* EN: Stop the owned worker after the receiver acknowledges delivery, then restart with the same state and clock.
     * RU: Останавливает своего воркера после подтверждения доставки и запускает его с тем же состоянием и часами. */
    async restart(timeout) {
        let event;
        if (!await this.until(() => {
            event = read(this.marker);
            if (!this.worker?.alive()) throw new Error('The worker exited before acknowledging its checkpoint.');
            return event !== null;
        }, timeout)) return false;
        if (!requestId(event.requestId) || event.point !== 'after-send' || event.token !== this.token ||
            event.generation !== this.generation) throw new Error('Invalid worker delivery checkpoint.');
        const [file, line] = sourceLocation(event.source, event.line);
        this.emit('FAULT', event.requestId, 'reached', file, line, 'Worker stopped after receiver response and before delivery acknowledgement');
        await this.worker.close();
        this.worker = null;
        this.emit('SERVICE', event.requestId, 'stopped', file, line, 'Owned worker stopped');
        await this.startWorker(false);
        this.emit('SERVICE', event.requestId, 'restarted', '', 0, 'Worker restarted with the same queue and clock');
        return true;
    }

    /* EN: Perform action using optional deferred migrations and bounded checks supplied by the experiment runner.
     * RU: Выполняет action с отложенной миграцией и ограниченными проверками, заданными сценарием. */
    async step(action, migrate, verify) {
        const timeout = action.timeoutMs ?? 3500;
        let ok = true;
        if (action.action === 'start-worker') {
            if (!await migrate()) return false;
            await this.startWorker(this.options.fault === 'after-send');
        } else if (action.action === 'restart-worker-at-fault') {
            ok = await this.restart(timeout);
        } else if (action.action === 'advance-clock') {
            this.time += action.milliseconds;
            publish(this.clock, {nowMs: this.time});
            this.emit('CLOCK', '', 'advanced', '', 0, `+${action.milliseconds} ms · virtual time ${this.time}`);
            if (this.worker) ok = await this.until(() => {
                if (!this.worker.alive()) throw new Error('The worker exited before observing the virtual clock.');
                const tick = read(this.tick);
                return tick?.generation === this.generation && tick.nowMs === this.time;
            }, timeout);
        } else if (action.action === 'observe-delivery') {
            const phase = 'delivery:' + action.check;
            ok = await verify(phase, true, this.deadline);
            const [file, line] = sourceLocation(action.source, action.line);
            this.emit('INVARIANT', '', ok ? 'pass' : 'fail', file, line, action.check);
        } else {
            const phase = 'delivery:' + action.check;
            ok = await this.until(deadline => verify(phase, false, deadline), timeout);
            if (!this.closed) {
                const recorded = await verify(phase, true, this.deadline);
                ok = ok && recorded;
            }
        }
        this.emit('DELIVERY', '', ok ? 'pass' : 'fail', '', 0, action.action + (action.check ? ` · ${action.check}` : ''));
        return ok;
    }

    /* EN: Track an asynchronous operation so cancellation can safely wait for children and queries to settle.
     * RU: Отслеживает асинхронный шаг, чтобы отмена дождалась процессов и запросов. */
    async perform(operation) {
        const current = operation();
        this.current = current;
        try {
            return await current;
        } finally {
            if (this.current === current) this.current = null;
        }
    }

    /* EN: Stop only the components launched by this case, closing the worker before the receiver.
     * RU: Останавливает только процессы сценария, завершая воркер перед получателем. */
    close() {
        this.closed = true;
        this.closing ??= this.stop();
        return this.closing;
    }

    /* EN: Wait for the current controller action to leave the owned fixture, then release both children.
     * RU: Ждёт выхода текущего шага из тестового окружения и завершает оба процесса. */
    async stop() {
        await this.current?.catch(() => {});
        try {
            if (this.worker) await this.worker.close();
        } finally {
            try {
                await this.transport?.close();
            } finally {
                if (this.receiver) await this.receiver.close();
            }
        }
    }
}

module.exports = {Delivery, CHECK, componentDirectory, isDeliveryAction, publish, read, validComponent, validateDelivery};
