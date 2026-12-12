/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Process v1 and v2 payloads with recoverable leases, logical backoff and a bounded retry count.
 * RU: Обрабатывает данные v1 и v2 с восстанавливаемой арендой, виртуальной задержкой и пределом повторов. */
'use strict';
const http = require('node:http');
const {database, now, trace, publish} = require('./fixture.cjs');
const db = database(process.env.GEANY_EXPERIMENT_DB);
const receiver = process.env.GEANY_EXPERIMENT_RECEIVER_URL;
const token = process.env.GEANY_EXPERIMENT_WORKER_FAULT_TOKEN;
const generation = process.env.GEANY_EXPERIMENT_WORKER_GENERATION;
const limit = 3;
const leaseMs = 30000;
let busy = false;
let lastTick;

/* EN: Atomically claim one due job and persist its attempt count and lease before delivering it.
 * RU: Атомарно захватывает готовое задание и сохраняет число попыток и аренду до отправки. */
function claim(at) {
    db.exec('BEGIN IMMEDIATE');
    try {
        db.prepare("UPDATE jobs SET state='failed' WHERE state='sending' AND lease_until<=? AND attempt>=?").run(at, limit);
        const job = db.prepare("SELECT * FROM jobs WHERE attempt<? AND ((state='pending' AND next_due<=?) OR " +
            "(state='sending' AND lease_until<=?)) ORDER BY id LIMIT 1").get(limit, at, at);
        if (job) {
            job.attempt++;
            db.prepare("UPDATE jobs SET state='sending', attempt=?, lease_until=? WHERE id=?").run(job.attempt, at + leaseMs, job.id);
        }
        db.exec('COMMIT');
        return job;
    } catch (error) {
        db.exec('ROLLBACK');
        throw error;
    }
}

/* EN: Send job at virtual time at, optionally pause after success, then persist its result or next due time.
 * RU: Отправляет job в виртуальное время at, при необходимости ждёт после успеха и сохраняет результат или срок. */
async function deliver(job, at) {
    const payload = JSON.parse(job.payload);
    const text = payload.version === 1 ? payload.message : payload.text;
    trace(job.request_id, 'worker', `send ${job.id} attempt ${job.attempt} from payload v${payload.version}`);
    let accepted = false;
    try {
        const reply = await fetch(receiver + '/receive', {method: 'POST',
            headers: {'Content-Type': 'application/json', 'X-Request-Id': job.request_id},
            body: JSON.stringify({id: job.id, text}), signal: AbortSignal.timeout(2000)});
        accepted = reply.ok;
        await reply.body?.cancel();
    } catch (error) {
        trace(job.request_id, 'worker', 'receiver unavailable');
    }
    if (accepted && token) {
        trace(job.request_id, 'worker', 'receiver acknowledged before durable delivery mark');
        publish(process.env.GEANY_EXPERIMENT_WORKER_FAULT_FILE,
            {token, generation, point: 'after-send', requestId: job.request_id, source: 'worker-v2.cjs',
                line: Number(new Error().stack.split('\n')[1].match(/:(\d+):\d+\)?$/)?.[1] ?? 0)});
        await new Promise(() => {});
    }
    const state = accepted ? 'sent' : job.attempt >= limit ? 'failed' : 'pending';
    const due = state === 'pending' ? at + 1000 * 2 ** (job.attempt - 1) : 0;
    db.prepare('UPDATE jobs SET state=?, next_due=?, lease_until=0 WHERE id=? AND attempt=?')
        .run(state, due, job.id, job.attempt);
    trace(job.request_id, 'worker', `${state} ${job.id} attempt ${job.attempt}`);
}

/* EN: Drain all work due at the observed time, then acknowledge that tick to the scenario runner.
 * RU: Завершает готовую работу для текущего времени и подтверждает обработку такта сценарию. */
async function scan() {
    if (busy) return;
    busy = true;
    try {
        const at = now();
        let job;
        while ((job = claim(at))) await deliver(job, at);
        if (lastTick !== at) {
            publish(process.env.GEANY_EXPERIMENT_WORKER_TICK, {generation, nowMs: at});
            lastTick = at;
        }
    } finally {
        busy = false;
    }
}

/* EN: Serve only a readiness response for the owned worker control port.
 * RU: Отвечает только на проверку готовности своего воркера. */
function health(_request, response) {
    response.writeHead(200).end('ready');
}

http.createServer(health).listen(Number(process.env.PORT), '127.0.0.1');
setInterval(() => scan().catch(error => { console.error(error.message); process.exit(2); }), 20);
