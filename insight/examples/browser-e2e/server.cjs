/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Illustrate duplicate inserts in Geany's temporary SQLite database when two tabs submit the same key.
 * RU: Показывает дубли во временной SQLite Geany при отправке одного ключа из двух вкладок. */
'use strict';
const fs = require('node:fs');
const http = require('node:http');
const {randomUUID} = require('node:crypto');
const {DatabaseSync} = require('node:sqlite');

const databasePath = process.env.GEANY_EXPERIMENT_DB;
const tracePath = process.env.GEANY_EXPERIMENT_TRACE;
if (!databasePath || !tracePath || !fs.existsSync(databasePath))
    throw new Error('Start this server through the Geany end-to-end fixture runner.');
const database = new DatabaseSync(databasePath);
const insert = database.prepare('INSERT INTO entries (key) VALUES (?)');
const list = database.prepare('SELECT key FROM entries ORDER BY key');

/* EN: Attach an actual source location and structured event to requestId in Geany's test trace.
 * RU: Добавляет к requestId фактическую позицию и типизированное событие в тестовой трассе Geany. */
function trace(requestId, kind, event, table, operation) {
    const caller = new Error().stack.split('\n')[2];
    const line = Number(caller.match(/:(\d+):\d+\)?$/)?.[1] ?? 0);
    fs.appendFileSync(tracePath, JSON.stringify({requestId, kind, event, source: 'server.cjs', line, table, operation, at: Date.now()}) + '\n');
}

/* EN: Process one local request, recording its handler and SQLite write before delaying its response.
 * RU: Обрабатывает локальный запрос и записывает обработчик и изменение SQLite до задержанного ответа. */
async function handle(request, response) {
    if (request.url === '/entries' && request.method === 'POST') {
        const id = request.headers['x-request-id'] || randomUUID();
        trace(id, 'handler', 'submit entry');
        response.setHeader('X-Request-Id', id);
        let key = '';
        request.setEncoding('utf8');
        for await (const chunk of request) {
            key += chunk;
            if (key.length > 100) { response.writeHead(413).end(); return; }
        }
        if (!key.trim()) {
            trace(id, 'log', 'empty key rejected');
            response.writeHead(422).end('empty key');
            return;
        }
        const result = insert.run(key);
        trace(id, 'database', 'save entry', 'entries', result.changes ? 'insert' : 'existing');
        setTimeout(() => response.end('ok'), 250);
    } else if (request.url === '/entries' && request.method === 'GET') {
        response.setHeader('content-type', 'application/json');
        response.end(JSON.stringify({entries: list.all().map(row => row.key)}));
    } else if (request.url === '/form.js') {
        response.setHeader('content-type', 'text/javascript');
        response.end(fs.readFileSync('form.js'));
    } else if (request.url === '/') {
        response.setHeader('content-type', 'text/html');
        response.end(fs.readFileSync('index.html'));
    } else {
        response.writeHead(404).end();
    }
}

http.createServer(handle).listen(Number(process.env.PORT), '127.0.0.1');
