/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Serve both producer versions so the experiment can switch and roll back the intake process.
 * RU: Запускает обе версии производителя, чтобы сценарий мог обновить и откатить сервер приёма. */
'use strict';
const fs = require('node:fs');
const http = require('node:http');
const {randomUUID} = require('node:crypto');
const {database, trace, body} = require('./fixture.cjs');
const db = database(process.env.GEANY_EXPERIMENT_DB);
const v2 = process.argv[2] === 'v2';
const enqueue = db.prepare(v2
    ? "INSERT OR IGNORE INTO jobs (id, payload, request_id, producer) VALUES (?, ?, ?, 'v2')"
    : 'INSERT OR IGNORE INTO jobs (id, payload, request_id) VALUES (?, ?, ?)');

/* EN: Serve the fixture page and write the old payload using an explicit column list.
 * RU: Раздаёт страницу и записывает старый формат с явным списком столбцов. */
async function handle(request, response) {
    if (request.method === 'POST' && request.url === '/orders') {
        const key = await body(request);
        if (!/^[A-Za-z0-9_-]{1,60}$/.test(key)) { response.writeHead(422).end(); return; }
        const requestId = request.headers['x-request-id'] || randomUUID();
        const id = key + '-notice';
        const payload = v2 ? {version: 2, text: 'Order ' + key} : {version: 1, message: 'Order ' + key};
        enqueue.run(id, JSON.stringify(payload), requestId);
        trace(requestId, 'handler', `enqueued v${payload.version} payload ${id}`);
        response.writeHead(202, {'Content-Type': 'application/json', 'X-Request-Id': requestId}).end(JSON.stringify({id}));
    } else if (request.url === '/') {
        response.writeHead(200, {'Content-Type': 'text/html'}).end(fs.readFileSync('index.html'));
    } else if (request.url === '/form.js') {
        response.writeHead(200, {'Content-Type': 'text/javascript'}).end(fs.readFileSync('form.js'));
    } else {
        response.writeHead(404).end();
    }
}

http.createServer(handle).listen(Number(process.env.PORT), '127.0.0.1');
