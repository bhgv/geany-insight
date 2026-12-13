/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Stop only an owned fixture server at an application checkpoint and restart it against the same database.
 * RU: Останавливает только тестовый сервер на контрольной точке и запускает его с той же базой. */
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {randomUUID} = require('node:crypto');
const {setTimeout: wait} = require('node:timers/promises');
const development = require('./ai_browser_server.cjs');
const {requestId} = require('./ai_browser_experiment_tabs.cjs');
const HEADER = 'x-geany-experiment-fault';
const POINTS = ['before-write', 'after-commit', 'before-response'];

/* EN: Confirm fault is a typed one-shot interruption of a traced request, and the case has exactly one restart action.
 * RU: Проверяет разовый сбой отслеживаемого запроса и единственный шаг перезапуска в сценарии. */
function validateFault(item, paths) {
    const fault = item.fault;
    const restarts = item.steps.filter(step => step?.action === 'restart-at-fault').length;
    if (fault === undefined && !restarts) return;
    if (!fault || !POINTS.includes(fault.point) || !paths.includes(fault.path) ||
        !['POST', 'PUT', 'PATCH', 'DELETE'].includes(fault.method) || restarts !== 1 ||
        (fault.occurrence !== undefined && (!Number.isInteger(fault.occurrence) || fault.occurrence < 1 || fault.occurrence > 20)))
        throw new Error('Declare one traced fault request, its checkpoint, and a single restart-at-fault step.');
}

/* EN: Normalize relative source provenance provided by an application or migration, rejecting traversal.
 * RU: Нормализует относительный путь приложения или миграции и исключает выход из проекта. */
function sourceLocation(value, number) {
    const good = typeof value === 'string' && value.length <= 400 && /^[^/\\][^\\:\t\r\n]*$/.test(value) &&
        !value.split('/').some(part => !part || part === '.' || part === '..');
    const line = Number.isInteger(number) && number > 0 && number <= 2000000 ? number : 0;
    return [good ? value : '', good ? line : 0];
}

class FixtureService {
    /* EN: Prepare the launcher and fault token for one case. env references its allocated database and trace.
     * RU: Готовит запуск и маркер сбоя одного сценария. env содержит выделенную базу и трассу. */
    constructor(config, webRoot, folder, env, fault, emit, deadline) {
        this.config = config;
        this.webRoot = webRoot;
        this.env = env;
        this.fault = fault;
        this.emit = emit;
        this.deadline = deadline;
        this.directory = path.join(folder, 'fault');
        this.token = randomUUID();
        this.requests = 0;
        this.interrupted = false;
        this.running = null;
        this.target = '';
        if (fault) fs.mkdirSync(this.directory, {mode: 0o700});
    }

    /* EN: Start/restart the owned server on port; only the initial instance receives the test fault environment.
     * RU: Запускает принадлежащий запуску сервер на port. Только первый процесс получает параметры сбоя. */
    async launch(port) {
        const env = {...this.env, GEANY_EXPERIMENT_FAULT_DIR: '', GEANY_EXPERIMENT_FAULT_POINT: '',
            GEANY_EXPERIMENT_FAULT_TOKEN: ''};
        if (this.fault && !this.interrupted) {
            env.GEANY_EXPERIMENT_FAULT_DIR = this.directory;
            env.GEANY_EXPERIMENT_FAULT_POINT = this.fault.point;
            env.GEANY_EXPERIMENT_FAULT_TOKEN = this.token;
        }
        this.running = await development.start(this.config.dev, this.webRoot,
            Math.max(0.1, Math.min(25, (this.deadline - Date.now()) / 1000)), env, port, !this.config.deliveryOwnsSignals);
        this.emit('SERVICE', this.target, this.interrupted ? 'restarted' : 'started', '', 0,
            this.interrupted ? 'Server restarted with the same test database' : 'Test server ready');
        return this.running.origin;
    }

    /* EN: Replace the server command from version while keeping the database, receiver and browser origin.
     * RU: Переключает сервер на version, сохраняя БД, получателя и адрес браузера. */
    async switchVersion(version, directory) {
        const port = this.running.port;
        await this.close();
        this.config = {...this.config, dev: version.command};
        this.webRoot = directory;
        this.env = {...this.env, GEANY_EXPERIMENT_COMPONENT_VERSION: version.version ?? 'default'};
        await this.launch(port);
        this.emit('SERVICE', '', 'switched', '', 0, 'Server version ' + this.env.GEANY_EXPERIMENT_COMPONENT_VERSION);
        return true;
    }

    /* EN: Return the test-only header for the selected request, using the browser's own trace ID as proof of arrival.
     * RU: Возвращает заголовок только для выбранного запроса и связывает контрольную точку с ID браузера. */
    stamp(route, method, id) {
        if (!this.fault || this.interrupted || this.target || route !== this.fault.path || method !== this.fault.method)
            return null;
        if (++this.requests !== (this.fault.occurrence ?? 1)) return null;
        this.target = id;
        return {name: HEADER, value: this.token};
    }

    /* EN: Read a bounded atomic application checkpoint, checking that it matches the armed request and point.
     * RU: Читает атомарную контрольную точку и сверяет её с выбранным запросом и фазой. */
    checkpoint() {
        const file = path.join(this.directory, 'reached.json');
        if (!fs.existsSync(file)) return null;
        const stat = fs.lstatSync(file);
        if (!stat.isFile() || stat.size > 4096) throw new Error('Invalid fault checkpoint.');
        const event = JSON.parse(fs.readFileSync(file, 'utf8'));
        if (!this.target || requestId(event.requestId) !== this.target || event.point !== this.fault.point || event.token !== this.token)
            throw new Error('Fault checkpoint does not match the selected request.');
        return event;
    }

    /* EN: Wait up to timeout for the selected checkpoint, then stop and restart this server without reseeding.
     * RU: Ждёт контрольную точку до timeout, затем перезапускает этот сервер без повторного наполнения БД. */
    async interrupt(timeout) {
        if (!this.fault || !this.running || this.interrupted) return false;
        const deadline = Math.min(this.deadline, Date.now() + timeout);
        let event = null;
        while (Date.now() < deadline && this.running.alive()) {
            event = this.checkpoint();
            if (event) break;
            await wait(25);
        }
        if (!event) {
            this.emit('FAULT', this.target, 'fail', '', 0, `Checkpoint ${this.fault.point} was not reached by the live server`);
            return false;
        }
        const [source, line] = sourceLocation(event.source, event.line);
        this.emit('FAULT', this.target, 'reached', source, line, this.fault.point);
        const port = this.running.port;
        await this.running.close();
        this.running = null;
        this.interrupted = true;
        this.emit('SERVICE', this.target, 'stopped', source, line, 'Owned server terminated at checkpoint');
        await this.launch(port);
        return true;
    }

    /* EN: Close this case's last server instance, if any.
     * RU: Завершает последний процесс сервера этого сценария при его наличии. */
    async close() {
        if (this.running) await this.running.close();
        this.running = null;
    }
}

module.exports = {FixtureService, validateFault, sourceLocation};
