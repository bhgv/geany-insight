/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Illustrate an unsafe stale result update with an explicit two-worker checkpoint protocol.
 * RU: Показывает ошибочную устаревшую запись результата с управляемыми паузами двух воркеров. */
'use strict';
const http = require('node:http');
const fs = require('node:fs');
const {setTimeout: wait} = require('node:timers/promises');
const {database, now, trace, publish} = require('./fixture.cjs');
const db = database(process.env.GEANY_EXPERIMENT_DB);
const receiver = process.env.GEANY_EXPERIMENT_RECEIVER_URL;
const name = process.env.GEANY_EXPERIMENT_RACE_WORKER;
const token = process.env.GEANY_EXPERIMENT_RACE_TOKEN;
const generation = process.env.GEANY_EXPERIMENT_WORKER_GENERATION;
const point = process.env.GEANY_EXPERIMENT_RACE_POINT;
const marker = process.env.GEANY_EXPERIMENT_RACE_HELD;
const resume = process.env.GEANY_EXPERIMENT_RACE_RESUME;
const renewal = process.env.GEANY_EXPERIMENT_RACE_RENEW;
const renewed = process.env.GEANY_EXPERIMENT_RACE_RENEWED;
let busy = false;
let lastTick;
let held = false;
let processed = false;

/* EN: Acquire a fresh monotonic attempt token before external delivery and retain the current lease expiry.
 * RU: Выдаёт очередной возрастающий номер попытки и сохраняет срок аренды перед доставкой. */
function claim(at) {
    db.exec('BEGIN IMMEDIATE');
    try {
        const job = db.prepare("SELECT * FROM jobs WHERE (state='pending' AND next_due<=?) OR " +
            "(state='sending' AND lease_until<=?) ORDER BY id LIMIT 1").get(at, at);
        if (job) {
            job.attempt++;
            db.prepare("UPDATE jobs SET state='sending', attempt=?, lease_until=? WHERE id=?").run(job.attempt, at + 30000, job.id);
        }
        db.exec('COMMIT');
        return job;
    } catch (error) {
        db.exec('ROLLBACK');
        throw error;
    }
}

/* EN: Use command to extend job only while this attempt still owns an active lease.
 * RU: Продлевает аренду job по command, если текущая попытка всё ещё владеет действующей арендой. */
function renew(job, command) {
    const at = now();
    const result = db.prepare("UPDATE jobs SET lease_until=max(lease_until, ?) " +
        "WHERE id=? AND attempt=? AND state='sending' AND lease_until>?")
        .run(at + command.milliseconds, job.id, job.attempt, at);
    const line = Number(new Error().stack.split('\n')[1].match(/:(\d+):\d+\)?$/)?.[1] ?? 0);
    publish(renewed, {serial: command.serial, token, generation, outcome: result.changes ? 'accepted' : 'rejected',
        source: 'race-worker.cjs', line});
}

/* EN: Hold this process once before persisting a result, and wait for its matching resume record.
 * RU: Один раз приостанавливает процесс перед записью результата и ждёт адресного разрешения продолжить. */
async function checkpoint(job) {
    if (held || point !== 'before-result') return;
    held = true;
    const line = Number(new Error().stack.split('\n')[1].match(/:(\d+):\d+\)?$/)?.[1] ?? 0);
    publish(marker, {token, generation, requestId: job.request_id, point, nowMs: now(), source: 'race-worker.cjs', line});
    let lastRenewal = '';
    while (true) {
        if (renewal && fs.existsSync(renewal)) {
            const command = JSON.parse(fs.readFileSync(renewal, 'utf8'));
            if (command.serial !== lastRenewal && command.token === token && command.generation === generation) {
                renew(job, command);
                lastRenewal = command.serial;
            }
        }
        if (fs.existsSync(resume)) {
            const command = JSON.parse(fs.readFileSync(resume, 'utf8'));
            if (command.token === token && command.generation === generation) return;
        }
        await wait(15);
    }
}

/* EN: Persist the decision and record the actual changed-row count. The initial update deliberately omits fencing.
 * RU: Сохраняет решение и число изменённых строк. В исходном UPDATE намеренно отсутствует сверка аренды. */
function result(job, accepted) {
    const state = accepted ? 'sent' : 'pending';
    const due = accepted ? 0 : now() + 1000;
    let outcome;
    db.exec('BEGIN IMMEDIATE');
    try {
        const updated = db.prepare('UPDATE jobs SET state=?, next_due=?, lease_until=0 WHERE id=?')
            .run(state, due, job.id);
        outcome = updated.changes ? 'accepted' : 'rejected';
        db.prepare('INSERT INTO decisions VALUES (?, ?, ?, ?)').run(name, job.attempt, state, outcome);
        db.exec('COMMIT');
    } catch (error) {
        db.exec('ROLLBACK');
        throw error;
    }
    trace(job.request_id, 'worker', `${name} token ${job.attempt} ${state} ${outcome}`);
    const marker = process.env.GEANY_EXPERIMENT_RACE_RESULT;
    if (marker) publish(marker, {token, generation, requestId: job.request_id, outcome, source: 'race-worker.cjs',
        line: Number(new Error().stack.split('\n')[1].match(/:(\d+):\d+\)?$/)?.[1] ?? 0)});
}

/* EN: Submit the logical notification once for this attempt, then hold at the result boundary if armed.
 * RU: Отправляет логическое уведомление в этой попытке и ждёт на границе записи результата. */
async function deliver(job) {
    const payload = JSON.parse(job.payload);
    trace(job.request_id, 'worker', `${name} claimed token ${job.attempt}`);
    const reply = await fetch(receiver + '/receive', {method: 'POST', signal: AbortSignal.timeout(2000),
        headers: {'Content-Type': 'application/json', 'X-Request-Id': job.request_id},
        body: JSON.stringify({id: job.id, text: payload.message})});
    await reply.body?.cancel();
    await checkpoint(job);
    result(job, reply.ok);
}

/* EN: Drain due work and confirm the clock tick after this worker has finished its scan.
 * RU: Завершает готовую работу и подтверждает такт часов после обработки очереди. */
async function scan() {
    if (busy) return;
    busy = true;
    try {
        const at = now();
        // EN: This fixture allows exactly one claim per worker; the schedule controls who claims next.
        // RU: В примере каждому воркеру разрешён один захват, чтобы порядок задавал сценарий.
        const job = !processed && claim(at);
        if (job) {
            await deliver(job);
            processed = true;
        }
        if (lastTick !== at) {
            publish(process.env.GEANY_EXPERIMENT_WORKER_TICK, {generation, nowMs: at});
            lastTick = at;
        }
    } finally {
        busy = false;
    }
}

/* EN: Signal readiness on the worker's private local port.
 * RU: Сообщает о готовности через локальный порт воркера. */
function health(_request, response) {
    response.writeHead(200).end('ready');
}
http.createServer(health).listen(Number(process.env.PORT), '127.0.0.1');
setInterval(() => scan().catch(error => { console.error(error.message); process.exit(2); }), 20);
