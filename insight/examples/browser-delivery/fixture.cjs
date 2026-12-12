/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Shared app instrumentation for the isolated delivery tutorial, including typed correlated events.
 * RU: Общие функции тестового примера доставки и типизированной трассы с ID запроса. */
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {DatabaseSync} = require('node:sqlite');
const folder = process.env.GEANY_EXPERIMENT_DIR;
const tracePath = process.env.GEANY_EXPERIMENT_TRACE;
if (!folder || !tracePath || !process.env.GEANY_EXPERIMENT_CLOCK)
    throw new Error('Run this example with Geany isolated delivery fixtures.');

/* EN: Open the designated private database with predictable concurrent fixture behavior.
 * RU: Открывает указанную тестовую базу с настройками для параллельной работы компонентов. */
function database(filename) {
    const db = new DatabaseSync(filename);
    db.exec('PRAGMA busy_timeout = 1500');
    return db;
}

/* EN: Read the experiment's virtual Unix time, leaving the host clock untouched.
 * RU: Читает виртуальное время эксперимента без изменения часов системы. */
function now() {
    return JSON.parse(fs.readFileSync(process.env.GEANY_EXPERIMENT_CLOCK, 'utf8')).nowMs;
}

/* EN: Write a typed trace event with request ID, component version, and its actual caller location.
 * RU: Пишет типизированное событие с ID запроса, версией компонента и фактической позицией вызова. */
function trace(requestId, kind, event) {
    const caller = new Error().stack.split('\n')[2];
    const match = /(?:[/(\\])([^/\\:()]+\.cjs):(\d+):\d+/.exec(caller);
    const version = process.env.GEANY_EXPERIMENT_COMPONENT_VERSION ?? 'default';
    fs.appendFileSync(tracePath, JSON.stringify({requestId, kind, event: `${version} · ${event}`,
        source: match ? match[1] : '', line: match ? Number(match[2]) : 0, at: Date.now()}) + '\n');
}

/* EN: Atomically publish one small acknowledgement or checkpoint record.
 * RU: Атомарно публикует подтверждение шага или контрольную точку. */
function publish(filename, data) {
    const pending = filename + '.' + process.pid + '.tmp';
    fs.writeFileSync(pending, JSON.stringify(data), {mode: 0o600});
    fs.renameSync(pending, filename);
}

/* EN: Read a bounded UTF-8 request body from a local example client.
 * RU: Читает ограниченное тело запроса UTF-8 локального клиента примера. */
async function body(request) {
    let input = '';
    request.setEncoding('utf8');
    for await (const chunk of request) {
        input += chunk;
        if (input.length > 2000) throw new Error('Fixture body exceeds the allowed size.');
    }
    return input;
}

module.exports = {database, now, trace, publish, body, folder, path};
