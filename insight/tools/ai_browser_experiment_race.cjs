/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run a bounded two-worker schedule with cooperative pauses across lease expiry.
 * RU: Запускает порядок событий двух воркеров с управляемыми паузами на границе аренды. */
'use strict';
const path = require('node:path');
const {randomUUID} = require('node:crypto');
const {Delivery, CHECK, publish, read, validComponent} = require('./ai_browser_experiment_delivery.cjs');
const {sourceLocation} = require('./ai_browser_experiment_fault.cjs');
const {requestId} = require('./ai_browser_experiment_tabs.cjs');
const ACTIONS = new Set(['start-race-worker', 'hold-worker', 'resume-worker']);
const WORKERS = ['first', 'second'];

/* EN: Return whether name is a two-worker controller action.
 * RU: Проверяет, управляет ли name одним из двух воркеров. */
function isRaceAction(name) {
    return ACTIONS.has(name);
}

/* EN: Validate the declared workers, contract and wait/resume sequence in item, throwing on invalid input.
 * RU: Проверяет воркеры, условие и порядок паузы и возобновления в item. При ошибке выбрасывает исключение. */
function validateRace(item) {
    const race = item.delivery?.race;
    if (!race) {
        if (item.steps.some(step => isRaceAction(step?.action))) throw new Error('Declare a two-worker race for worker actions.');
        return;
    }
    if (item.delivery.fault !== undefined || item.delivery.worker !== undefined || item.steps.some(step => step?.action === 'start-worker') ||
        !WORKERS.every(name => {
        const worker = race[name];
        return validComponent(worker) && typeof worker.checkpoint === 'string' && /^[a-z][a-z0-9-]{0,47}$/.test(worker.checkpoint);
    }) || !CHECK.test('delivery:' + race.invariant) && race.invariant !== 'after')
        throw new Error('Declare both worker commands, checkpoints and a named race invariant.');
    const phase = race.invariant === 'after' ? 'after' : 'delivery:' + race.invariant;
    const hasContract = (item.api ?? []).some(check => (check.phase ?? 'after') === phase) ||
        (item.database ?? []).some(check => Object.hasOwn(check, phase));
    if (!hasContract) throw new Error('The race invariant needs a database or API assertion.');
    const states = new Map(WORKERS.map(name => [name, 'new']));
    let waits = 0;
    for (const step of item.steps) {
        if (!isRaceAction(step?.action)) continue;
        if (step.timeoutMs !== undefined && (!Number.isInteger(step.timeoutMs) || step.timeoutMs < 100 || step.timeoutMs > 5000))
            throw new Error('Worker actions allow a wait of 100 to 5000 milliseconds.');
        const current = states.get(step.worker);
        if (step.action === 'start-race-worker' && current === 'new') states.set(step.worker, 'started');
        else if (step.action === 'hold-worker' && current === 'started') {
            states.set(step.worker, 'held');
            waits++;
        } else if (step.action === 'resume-worker' && current === 'held') states.set(step.worker, 'resumed');
        else throw new Error('Start, wait and resume each race worker in order.');
    }
    if (!waits || [...states.values()].some(state => state === 'new' || state === 'held'))
        throw new Error('Start both workers and release every hold within the schedule.');
}

/* EN: Expand each named order at the base race-slot. The expanded result is a standalone replayable case.
 * RU: Подставляет каждый именованный порядок вместо race-slot и получает самостоятельный сценарий. */
function expandCases(cases) {
    if (!Array.isArray(cases)) return cases;
    return cases.flatMap(item => {
        if (!item || item.raceOrders === undefined) return [item];
        if (typeof item.name !== 'string' || !item.delivery?.race || !Array.isArray(item.steps) || !Array.isArray(item.raceOrders) ||
            !item.raceOrders.length || item.raceOrders.length > 6 || item.steps.filter(step => step?.action === 'race-slot').length !== 1)
            throw new Error('Declare one race-slot and up to six named event orders.');
        const {raceOrders, ...common} = item;
        const conditional = new Set(raceOrders.flatMap(order => Array.isArray(order?.steps) ? order.steps : [])
            .filter(step => step?.action === 'await-delivery').map(step => 'delivery:' + step.check));
        return raceOrders.map(order => {
            if (typeof order?.name !== 'string' || !order.name.trim() || order.name.length > 50 || !Array.isArray(order.steps))
                throw new Error('Each race order needs a short name and steps.');
            const steps = item.steps.flatMap(step => step?.action === 'race-slot' ? order.steps : [step]);
            const selected = new Set(steps.filter(step => step?.action === 'await-delivery').map(step => 'delivery:' + step.check));
            const api = (common.api ?? []).filter(check => !conditional.has(check?.phase) || selected.has(check.phase));
            const database = (common.database ?? []).map(check => Object.fromEntries(Object.entries(check)
                .filter(([key]) => !conditional.has(key) || selected.has(key))));
            return {...common, name: item.name + ' · ' + order.name, steps, api, database};
        });
    });
}

class RaceDelivery extends Delivery {
    /* EN: Prepare named worker processes within the same fixture queue and virtual clock.
     * RU: Готовит именованные воркеры в одной очереди и с общими виртуальными часами. */
    constructor(config, item, folder, webRoot, env, emit, deadline) {
        super(config, item, folder, webRoot, env, emit, deadline);
        this.race = item.delivery.race;
        this.folder = folder;
        this.workers = new Map();
    }

    /* EN: Start a named race worker with distinct health, tick and checkpoint paths.
     * RU: Запускает именованный воркер с отдельными файлами такта и контрольной точки. */
    async launchWorker(name) {
        const prefix = path.join(this.folder, 'race-' + name);
        const worker = {name, token: randomUUID(), tick: prefix + '-tick.json', marker: prefix + '-held.json',
            resume: prefix + '-resume.json', generation: randomUUID(), held: null, released: false};
        worker.process = await this.launch(this.race[name], 'worker-' + name, {
            GEANY_EXPERIMENT_WORKER_GENERATION: worker.generation,
            GEANY_EXPERIMENT_WORKER_TICK: worker.tick,
            GEANY_EXPERIMENT_RACE_WORKER: name,
            GEANY_EXPERIMENT_RACE_TOKEN: worker.token,
            GEANY_EXPERIMENT_RACE_POINT: this.race[name].checkpoint,
            GEANY_EXPERIMENT_RACE_HELD: worker.marker,
            GEANY_EXPERIMENT_RACE_RESUME: worker.resume
        });
        this.workers.set(name, worker);
    }

    /* EN: Read a worker's cooperative checkpoint only if it matches this process incarnation and the configured point.
     * RU: Читает контрольную точку только для текущего процесса и выбранной фазы. */
    pauseRecord(worker) {
        if (worker.released) return null;
        const event = read(worker.marker);
        if (event && (!requestId(event.requestId) || event.point !== this.race[worker.name].checkpoint ||
            event.token !== worker.token || event.generation !== worker.generation || !Number.isSafeInteger(event.nowMs)))
            throw new Error('The worker pause marker did not match its race checkpoint.');
        return event;
    }

    /* EN: Let each live worker either finish the new clock tick or deliberately wait on a checkpoint.
     * RU: Ждёт обработки нового такта или согласованной паузы каждого работающего воркера. */
    async advance(milliseconds, timeout) {
        this.time += milliseconds;
        publish(this.clock, {nowMs: this.time});
        this.emit('CLOCK', '', 'advanced', '', 0, `+${milliseconds} ms · virtual time ${this.time}`);
        return this.until(() => [...this.workers.values()].every(worker => {
            if (!worker.process.alive()) throw new Error('A race worker exited before observing the clock.');
            const marker = this.pauseRecord(worker);
            if (marker && marker.nowMs <= this.time) return true;
            const tick = read(worker.tick);
            return tick?.generation === worker.generation && tick.nowMs === this.time;
        }), timeout);
    }

    /* EN: Execute race actions without killing the paused process, sharing ordinary delivery assertions.
     * RU: Управляет гонкой без завершения приостановленного процесса и переиспользует проверки доставки. */
    async step(action, migrate, verify) {
        const timeout = action.timeoutMs ?? 3500;
        const name = action.worker;
        let ok = true;
        if (action.action === 'start-race-worker') {
            if (!this.workers.size && !await migrate()) return false;
            await this.launchWorker(name);
        } else if (action.action === 'hold-worker') {
            const worker = this.workers.get(name);
            ok = await this.until(() => {
                if (!worker.process.alive()) throw new Error('A race worker exited before its pause.');
                worker.held = this.pauseRecord(worker);
                return !!worker.held;
            }, timeout);
            if (ok) {
                const [file, line] = sourceLocation(worker.held.source, worker.held.line);
                this.emit('RACE', worker.held.requestId, 'held', file, line, `${name} · ${worker.held.point}`);
            }
        } else if (action.action === 'resume-worker') {
            const worker = this.workers.get(name);
            publish(worker.resume, {token: worker.token, generation: worker.generation});
            worker.released = true;
            this.emit('RACE', worker.held.requestId, 'resumed', '', 0, name);
        } else if (action.action === 'advance-clock') {
            ok = await this.advance(action.milliseconds, timeout);
        } else {
            return super.step(action, migrate, verify);
        }
        this.emit('DELIVERY', '', ok ? 'pass' : 'fail', '', 0, action.action + (name ? ' · ' + name : ''));
        return ok;
    }

    /* EN: Reap named workers before the shared receiver even when an action is cancelled.
     * RU: Завершает именованные воркеры перед общим получателем, в том числе при отмене шага. */
    async stop() {
        await this.current?.catch(() => {});
        try {
            const results = await Promise.allSettled([...this.workers.values()].map(worker => worker.process.close()));
            const failed = results.find(result => result.status === 'rejected');
            if (failed) throw failed.reason;
        } finally {
            await super.stop();
        }
    }
}

module.exports = {RaceDelivery, expandCases, validateRace};
