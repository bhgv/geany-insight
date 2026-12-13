/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Inject reproducible one-shot transport faults between owned loopback delivery components.
 * RU: Воспроизводит разовые сетевые сбои между локальными компонентами теста доставки. */
'use strict';
const http = require('node:http');
const {setTimeout: wait} = require('node:timers/promises');
const {requestId} = require('./ai_browser_experiment_tabs.cjs');

const MODES = new Set(['delay', 'drop-response', 'duplicate', 'reorder']);
const LIMIT = 65536;

/* EN: Return whether optional fault selects a bounded POST occurrence and an implemented mode.
 * RU: Проверяет необязательный fault, тип сбоя и ограниченный номер POST-запроса. */
function validTransport(fault) {
    return fault === undefined || (fault && MODES.has(fault.mode) &&
        (fault.occurrence === undefined || Number.isInteger(fault.occurrence) && fault.occurrence >= 1 && fault.occurrence <= 20) &&
        (fault.milliseconds === undefined || Number.isInteger(fault.milliseconds) && fault.milliseconds >= 1 && fault.milliseconds <= 1500));
}

/* EN: Read a bounded byte stream, preserving the original payload for duplicate delivery.
 * RU: Читает ограниченный поток байтов, сохраняя исходные данные для повторной доставки. */
async function body(stream) {
    const chunks = [];
    let length = 0;
    for await (const chunk of stream) {
        length += chunk.length;
        if (length > LIMIT) throw new Error('Delivery transport body exceeded 64 KiB.');
        chunks.push(Buffer.from(chunk));
    }
    return Buffer.concat(chunks);
}

/* EN: Open a private relay to origin and return its URL, observed fault state and cleanup operation.
 * RU: Запускает локальный прокси к origin и возвращает адрес, факт вызванного сбоя и способ завершения. */
async function openTransport(origin, fault, emit) {
    let count = 0;
    let used = false;
    let failed = false;
    let waiting = null;

    /* EN: POST payload to the owned receiver with the original content type and request identifier.
     * RU: Отправляет payload локальному получателю с исходным типом данных и ID запроса. */
    async function send(payload, type, id) {
        const response = await fetch(origin + '/receive', {method: 'POST', body: payload, redirect: 'error',
            signal: AbortSignal.timeout(2000), headers: {'Content-Type': type, 'X-Request-Id': id}});
        return {status: response.status, type: response.headers.get('content-type'), bytes: await body(response.body ?? [])};
    }

    /* EN: Handle one allowed delivery request and inject the chosen fault only once.
     * RU: Обрабатывает допустимый запрос доставки и применяет выбранный сбой только один раз. */
    async function receive(request, response) {
        if (request.method !== 'POST' || request.url !== '/receive') {
            response.writeHead(404).end();
            return;
        }
        const selected = ++count === (fault.occurrence ?? 1);
        const id = requestId(request.headers['x-request-id']) ?? '';
        if (!selected && waiting) {
            const queued = waiting;
            waiting = null;
            try {
                const forwarded = await send(await body(request), request.headers['content-type'] ?? 'application/octet-stream', id);
                response.writeHead(forwarded.status, forwarded.type ? {'Content-Type': forwarded.type} : {}).end(forwarded.bytes);
            } finally {
                used = true;
                emit('TRANSPORT', queued.id, 'reorder', '', 0, 'Later delivery reached the receiver first');
                queued.resume(true);
            }
            return;
        }
        const payload = await body(request);
        const type = request.headers['content-type'] ?? 'application/octet-stream';
        if (selected && fault.mode === 'reorder') {
            const reordered = await new Promise(resolve => {
                const timer = setTimeout(() => {
                    waiting = null;
                    resolve(false);
                }, fault.milliseconds ?? 1200);
                waiting = {id, resume: outcome => {
                    clearTimeout(timer);
                    resolve(outcome);
                }};
            });
            if (!reordered) {
                emit('TRANSPORT', id, 'fail', '', 0, 'No second request arrived inside the reorder interval');
                response.writeHead(504).end();
                return;
            }
        }
        if (selected && fault.mode === 'delay') await wait(fault.milliseconds ?? 300);
        const first = await send(payload, type, id);
        if (selected && fault.mode !== 'reorder') {
            used = true;
            emit('TRANSPORT', id, fault.mode, '', 0, 'Receiver transport fault applied');
            if (fault.mode === 'duplicate') await send(payload, type, id);
            if (fault.mode === 'drop-response') {
                response.destroy();
                return;
            }
        }
        response.writeHead(first.status, first.type ? {'Content-Type': first.type} : {}).end(first.bytes);
    }

    const relay = http.createServer((request, response) => {
        receive(request, response).catch(error => {
            failed = true;
            emit('TRANSPORT', '', 'fail', '', 0, error.message);
            if (!response.destroyed && !response.headersSent) response.writeHead(502).end();
        });
    });
    await new Promise((resolve, reject) => {
        relay.once('error', reject);
        relay.listen(0, '127.0.0.1', resolve);
    });
    return {origin: 'http://127.0.0.1:' + relay.address().port, applied: () => used && !failed, close: () => {
        waiting?.resume(false);
        relay.closeAllConnections();
        return new Promise(resolve => relay.close(resolve));
    }};
}

module.exports = {validTransport, openTransport};
