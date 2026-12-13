/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run a bounded two-worker schedule with cooperative pauses across lease expiry.
 * RU: Запускает порядок событий двух воркеров с управляемыми паузами на границе аренды. */
'use strict';
const path = require('node:path');
const {randomUUID} = require('node:crypto');
const {Delivery, CHECK, publish, read, validComponent} = require('./ai_browser_experiment_delivery.cjs');
const {sourceLocation} = require('./ai_browser_experiment_fault.cjs');
const {generatedOrders} = require('./ai_browser_experiment_schedule.cjs');
const {requestId} = require('./ai_browser_experiment_tabs.cjs');
const ACTIONS = new Set(['start-race-worker', 'hold-worker', 'resume-worker', 'renew-worker-lease']);
const WORKERS = ['first', 'second'];

/* EN: Return whether name is a two-worker controller action.
 * RU: Проверяет, управляет ли name одним из двух воркеров. */
function isRaceAction(name) {
    return ACTIONS.has(name);
}

/* EN: Return the primary pair plus optional workers declared in race for schedule reduction.
 * RU: Возвращает основную пару и дополнительные воркеры race, которых можно исключить при сокращении. */
function workerNames(race) {
    return [...WORKERS, ...Object.keys(race.optionalWorkers ?? {})];
}

/* EN: Validate the declared workers, contract and wait/resume sequence in item, throwing on invalid input.
 * RU: Проверяет воркеры, условие и порядок паузы и возобновления в item. При ошибке выбрасывает исключение. */
function validateRace(item) {
    const race = item.delivery?.race;
    if (!race) {
        if (item.steps.some(step => isRaceAction(step?.action))) throw new Error('Declare a two-worker race for worker actions.');
        return;
    }
    const optional = race.optionalWorkers ?? {};
    if (!optional || typeof optional !== 'object' || Array.isArray(optional) || Object.keys(optional).length > 2 ||
        Object.keys(optional).some(name => !/^[a-z][a-z0-9-]{0,20}$/.test(name) || WORKERS.includes(name)))
        throw new Error('Declare up to two named optional race workers outside the primary pair.');
    const names = workerNames(race);
    const components = {...race, ...optional};
    if (item.delivery.fault !== undefined || item.delivery.worker !== undefined || item.steps.some(step => step?.action === 'start-worker') ||
        !names.every(name => {
        const worker = components[name];
        return validComponent(worker) && typeof worker.checkpoint === 'string' && /^[a-z][a-z0-9-]{0,47}$/.test(worker.checkpoint);
    }) || !CHECK.test('delivery:' + race.invariant) && race.invariant !== 'after')
        throw new Error('Declare both worker commands, checkpoints and a named race invariant.');
    const phase = race.invariant === 'after' ? 'after' : 'delivery:' + race.invariant;
    const hasContract = (item.api ?? []).some(check => (check.phase ?? 'after') === phase) ||
        (item.database ?? []).some(check => Object.hasOwn(check, phase));
    if (!hasContract) throw new Error('The race invariant needs a database or API assertion.');
    const states = new Map(names.map(name => [name, 'new']));
    let waits = 0;
    for (const step of item.steps) {
        if (!isRaceAction(step?.action)) continue;
        if (step.timeoutMs !== undefined && (!Number.isInteger(step.timeoutMs) || step.timeoutMs < 100 || step.timeoutMs > 5000))
            throw new Error('Worker actions allow a wait of 100 to 5000 milliseconds.');
        if (step.waitForResult !== undefined && (step.action !== 'resume-worker' || typeof step.waitForResult !== 'boolean'))
            throw new Error('Only resume-worker can wait for a worker result.');
        const current = states.get(step.worker);
        if (step.action === 'start-race-worker' && current === 'new') states.set(step.worker, 'started');
        else if (step.action === 'hold-worker' && current === 'started') {
            states.set(step.worker, 'held');
            if (WORKERS.includes(step.worker)) waits++;
        } else if (step.action === 'resume-worker' && current === 'held') states.set(step.worker, 'resumed');
        else if (step.action === 'renew-worker-lease' && current === 'held' &&
            Number.isInteger(step.milliseconds) && step.milliseconds >= 1 && step.milliseconds <= 120000 &&
            ['accepted', 'rejected'].includes(step.expect ?? 'accepted')) continue;
        else throw new Error('Start, wait and resume each race worker in order.');
    }
    if (!waits || [...states].some(([name, state]) => (WORKERS.includes(name) && state === 'new') || state === 'held'))
        throw new Error('Start both workers and release every hold within the schedule.');
}

/* EN: Expand each named order at the base race-slot. The expanded result is a standalone replayable case.
 * RU: Подставляет каждый именованный порядок вместо race-slot и получает самостоятельный сценарий. */
function expandCases(cases) {
    if (!Array.isArray(cases)) return cases;
    return cases.flatMap(item => {
        if (!item || (item.raceOrders === undefined && item.raceMatrix === undefined)) return [item];
        if (item.raceOrders !== undefined && item.raceMatrix !== undefined)
            throw new Error('Use either explicit race orders or a generated schedule.');
        const orders = item.raceMatrix === undefined ? item.raceOrders : generatedOrders(item.raceMatrix);
        if (typeof item.name !== 'string' || !item.delivery?.race || !Array.isArray(item.steps) || !Array.isArray(orders) ||
            !orders.length || orders.length > 6 || item.steps.filter(step => step?.action === 'race-slot').length !== 1)
            throw new Error('Declare one race-slot and up to six named event orders.');
        const {raceOrders, raceMatrix, ...common} = item;
        const conditional = new Set(orders.flatMap(order => Array.isArray(order?.steps) ? order.steps : [])
            .filter(step => ['await-delivery', 'observe-delivery'].includes(step?.action)).map(step => 'delivery:' + step.check));
        return orders.map(order => {
            if (typeof order?.name !== 'string' || !order.name.trim() || order.name.length > 50 || !Array.isArray(order.steps))
                throw new Error('Each race order needs a short name and steps.');
            const steps = item.steps.flatMap(step => step?.action === 'race-slot' ? order.steps : [step]);
            const selected = new Set(steps.filter(step => ['await-delivery', 'observe-delivery'].includes(step?.action)).map(step => 'delivery:' + step.check));
            const api = (common.api ?? []).filter(check => !conditional.has(check?.phase) || selected.has(check.phase));
            const database = (common.database ?? []).map(check => Object.fromEntries(Object.entries(check)
                .filter(([key]) => !conditional.has(key) || selected.has(key))));
            return {...common, name: item.name + ' · ' + order.name, schedule: order.description, steps, api, database};
        });
    });
}

class RaceDelivery extends Delivery {
    /* EN: Prepare named worker processes within the same fixture queue and virtual clock.
     * RU: Готовит именованные воркеры в одной очереди и с общими виртуальными часами. */
    constructor(config, item, folder, webRoot, env, emit, deadline) {
        super(config, item, folder, webRoot, env, emit, deadline);
        this.race = {...item.delivery.race, ...item.delivery.race.optionalWorkers};
        this.folder = folder;
        this.workers = new Map();
    }

    /* EN: Start a named race worker with distinct health, tick and checkpoint paths.
     * RU: Запускает именованный воркер с отдельными файлами такта и контрольной точки. */
    async launchWorker(name) {
        const prefix = path.join(this.folder, 'race-' + name);
        const worker = {name, token: randomUUID(), tick: prefix + '-tick.json', marker: prefix + '-held.json',
            resume: prefix + '-resume.json', renewal: prefix + '-renew.json', renewed: prefix + '-renewed.json', result: prefix + '-result.json', generation: randomUUID(), held: null, released: false};
        worker.process = await this.launch(this.race[name], 'worker-' + name, {
            GEANY_EXPERIMENT_WORKER_GENERATION: worker.generation,
            GEANY_EXPERIMENT_WORKER_TICK: worker.tick,
            GEANY_EXPERIMENT_RACE_WORKER: name,
            GEANY_EXPERIMENT_RACE_TOKEN: worker.token,
            GEANY_EXPERIMENT_RACE_POINT: this.race[name].checkpoint,
            GEANY_EXPERIMENT_RACE_HELD: worker.marker,
            GEANY_EXPERIMENT_RACE_RESUME: worker.resume,
            GEANY_EXPERIMENT_RACE_RESULT: worker.result,
            GEANY_EXPERIMENT_RACE_RENEW: worker.renewal,
            GEANY_EXPERIMENT_RACE_RENEWED: worker.renewed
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

    /* EN: Ask the paused worker to renew its lease, then verify the acknowledgement matches action.expect.
     * RU: Просит приостановленный воркер продлить аренду и сверяет ответ с action.expect. */
    async renew(worker, action, timeout) {
        const serial = randomUUID();
        publish(worker.renewal, {serial, token: worker.token, generation: worker.generation, milliseconds: action.milliseconds});
        let acknowledgement;
        if (!await this.until(() => {
            acknowledgement = read(worker.renewed);
            return acknowledgement?.serial === serial;
        }, timeout)) return false;
        if (acknowledgement.token !== worker.token || acknowledgement.generation !== worker.generation)
            throw new Error('The renewal acknowledgement did not match the held worker.');
        const success = acknowledgement.outcome === (action.expect ?? 'accepted');
        const [file, line] = sourceLocation(acknowledgement.source, acknowledgement.line);
        this.emit('INVARIANT', worker.held.requestId, success ? 'pass' : 'fail', file, line,
            worker.name + ' lease renewal · ' + acknowledgement.outcome);
        return success;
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
        } else if (action.action === 'renew-worker-lease') {
            ok = await this.renew(this.workers.get(name), action, timeout);
        } else if (action.action === 'resume-worker') {
            const worker = this.workers.get(name);
            publish(worker.resume, {token: worker.token, generation: worker.generation});
            worker.released = true;
            this.emit('RACE', worker.held.requestId, 'resumed', '', 0, name);
            if (action.waitForResult) {
                ok = await this.until(() => {
                    const result = read(worker.result);
                    if (!result) return false;
                    if (result.token !== worker.token || result.generation !== worker.generation ||
                        result.requestId !== worker.held.requestId || !['accepted', 'rejected'].includes(result.outcome))
                        throw new Error('The result marker did not match the resumed worker.');
                    const [file, line] = sourceLocation(result.source, result.line);
                    this.emit('RACE', result.requestId, result.outcome, file, line, name + ' result persisted');
                    return true;
                }, timeout);
            }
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
