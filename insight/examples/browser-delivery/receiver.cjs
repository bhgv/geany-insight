/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Count delivery attempts separately from effects. The tutorial starts without effect deduplication.
 * RU: Считает попытки отдельно от эффектов. В начале практикума эффекты дублируются. */
'use strict';
const http = require('node:http');
const {database, now, trace, body, folder, path} = require('./fixture.cjs');
const db = database(path.join(folder, 'received.sqlite'));
db.exec('CREATE TABLE IF NOT EXISTS attempts (id TEXT, time_ms INTEGER, accepted INTEGER); ' +
    'CREATE TABLE IF NOT EXISTS effects (id TEXT, message TEXT)');
const failFirst = Number(process.argv[2] ?? 0);
const attempt = db.prepare('INSERT INTO attempts VALUES (?, ?, ?)');
const apply = db.prepare('INSERT INTO effects VALUES (?, ?)');

/* EN: Accept a notification and durably record its transport attempt and optional effect in one transaction.
 * RU: Принимает уведомление и одной транзакцией сохраняет факт попытки и при необходимости эффект. */
function receive(notification, at) {
    db.exec('BEGIN IMMEDIATE');
    try {
        const number = db.prepare('SELECT count(*) AS n FROM attempts WHERE id=?').get(notification.id).n + 1;
        const accepted = number > failFirst;
        attempt.run(notification.id, at, Number(accepted));
        const changes = accepted ? Number(apply.run(notification.id, notification.text).changes) : 0;
        db.exec('COMMIT');
        return {accepted, changes};
    } catch (error) {
        db.exec('ROLLBACK');
        throw error;
    }
}

/* EN: Expose typed delivery totals for the run and a local test endpoint for the worker.
 * RU: Показывает итоги доставки и предоставляет локальную тестовую точку для воркера. */
async function handle(request, response) {
    if (request.method === 'POST' && request.url === '/receive') {
        const notification = JSON.parse(await body(request));
        const requestId = request.headers['x-request-id'];
        const result = receive(notification, now());
        trace(requestId, 'receiver', `attempt ${notification.id} · ${result.accepted ? 'accepted' : 'retry'} · effects +${result.changes}`);
        response.writeHead(result.accepted ? 200 : 503).end();
    } else if (request.method === 'GET' && request.url === '/state') {
        const attempts = db.prepare('SELECT id, time_ms AS ms, accepted FROM attempts ORDER BY rowid').all();
        const effects = db.prepare('SELECT id, message FROM effects ORDER BY rowid').all();
        response.writeHead(200, {'Content-Type': 'application/json'}).end(JSON.stringify({attempts, effects}));
    } else {
        response.writeHead(404).end();
    }
}

http.createServer(handle).listen(Number(process.env.PORT), '127.0.0.1');
