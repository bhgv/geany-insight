/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Serve a local order fixture and expose synchronized checkpoints before writing and after commit.
 * RU: Обслуживает тестовый заказ и предоставляет синхронные контрольные точки до записи и после фиксации. */
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const http = require('node:http');
const {randomUUID} = require('node:crypto');
const {execFileSync} = require('node:child_process');

const tracePath = process.env.GEANY_EXPERIMENT_TRACE;
const sqlitePath = process.env.GEANY_EXPERIMENT_DB;
const dsn = process.env.GEANY_EXPERIMENT_PG_DSN;
if (!tracePath || (!dsn && (!sqlitePath || !fs.existsSync(sqlitePath))))
    throw new Error('Use the isolated fixture supplied by Geany.');
const db = sqlitePath ? new (require('node:sqlite').DatabaseSync)(sqlitePath) : null;

/* EN: Extract the caller's source line for a typed trace event.
 * RU: Извлекает строку вызывающего кода для типизированного события. */
function callerLine() {
    return Number(new Error().stack.split('\n')[3].match(/:(\d+):\d+\)?$/)?.[1] ?? 0);
}

/* EN: Write requestId's correlated event with its actual local source line and timestamp.
 * RU: Записывает событие requestId с фактической строкой локального исходника и временем. */
function trace(requestId, kind, event, table, operation) {
    fs.appendFileSync(tracePath, JSON.stringify({requestId, kind, event, table, operation,
        source: 'server.cjs', line: callerLine(), at: Date.now()}) + '\n');
}

/* EN: Acknowledge a single requested test checkpoint and suspend this handler until the owned server is stopped.
 * RU: Подтверждает заказанную тестовую точку и приостанавливает обработчик до остановки своего сервера. */
async function checkpoint(point, request, requestId) {
    const directory = process.env.GEANY_EXPERIMENT_FAULT_DIR;
    const token = process.env.GEANY_EXPERIMENT_FAULT_TOKEN;
    if (!directory || !token || point !== process.env.GEANY_EXPERIMENT_FAULT_POINT ||
        request.headers['x-geany-experiment-fault'] !== token) return;
    const pending = path.join(directory, 'pending.json');
    fs.writeFileSync(pending, JSON.stringify({token, point, requestId, source: 'server.cjs', line: callerLine()}));
    fs.renameSync(pending, path.join(directory, 'reached.json'));
    await new Promise(() => {});
}

/* EN: Run a literal sample query against the temporary PostgreSQL DSN; return its JSON result.
 * RU: Выполняет SQL примера только во временной PostgreSQL и возвращает JSON. */
function postgres(sql) {
    const address = new URL(dsn);
    const folder = process.env.GEANY_INSIGHT_POSTGRES_BIN;
    const executable = folder ? path.join(folder, process.platform === 'win32' ? 'psql.exe' : 'psql') : 'psql';
    const env = {...process.env, PGHOST: address.hostname, PGPORT: address.port, PGUSER: address.username,
        PGPASSWORD: address.password, PGDATABASE: address.pathname.slice(1), PGCONNECT_TIMEOUT: '2'};
    return JSON.parse(execFileSync(executable, ['-X', '-q', '-t', '-A', '-w', '-v', 'ON_ERROR_STOP=1', '-c', sql],
        {env, encoding: 'utf8', timeout: 5000}));
}

/* EN: Save order key and its outbox row atomically. SQLite deliberately reproduces duplicates in the tutorial.
 * RU: Атомарно сохраняет заказ key и запись очереди. В SQLite примера намеренно воспроизводится дубль. */
function save(key) {
    if (dsn) return postgres(`WITH orders AS (INSERT INTO entries (key) VALUES ('${key}') ON CONFLICT (key) DO NOTHING RETURNING id),
        queued AS (INSERT INTO outbox (id, key) SELECT id, '${key}' FROM orders)
        SELECT json_build_object('id', COALESCE((SELECT id FROM orders), (SELECT id FROM entries WHERE key='${key}')));`);
    db.exec('BEGIN IMMEDIATE');
    try {
        const next = db.prepare('INSERT INTO entries (key) VALUES (?)').run(key);
        const id = Number(next.lastInsertRowid);
        db.prepare('INSERT INTO outbox (id, key) VALUES (?, ?)').run(id, key);
        db.exec('COMMIT');
        return {id};
    } catch (error) {
        db.exec('ROLLBACK');
        throw error;
    }
}

/* EN: Return the ordered application-visible state of orders and the durable notification queue.
 * RU: Возвращает упорядоченное видимое приложению состояние заказов и устойчивой очереди уведомлений. */
function entries() {
    if (dsn) return postgres("SELECT json_build_object('entries', COALESCE((SELECT json_agg(row_to_json(e) ORDER BY e.id) FROM (SELECT id,key FROM entries) e), '[]'::json), 'outbox', COALESCE((SELECT json_agg(row_to_json(o) ORDER BY o.id) FROM (SELECT id,key FROM outbox) o), '[]'::json));");
    return {entries: db.prepare('SELECT id,key FROM entries ORDER BY id').all(),
        outbox: db.prepare('SELECT id,key FROM outbox ORDER BY id').all()};
}

/* EN: Process local fixture HTTP requests, retaining the correlation ID across an interrupted response.
 * RU: Обрабатывает локальные запросы и сохраняет ID трассы даже при обрыве ответа. */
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
        if (!/^[A-Za-z0-9_-]+$/.test(key)) { response.writeHead(422).end(); return; }
        await checkpoint('before-write', request, id);
        const order = save(key);
        trace(id, 'database', 'transaction committed', 'entries/outbox', 'order #' + order.id);
        await checkpoint('after-commit', request, id);
        response.setHeader('content-type', 'application/json');
        await checkpoint('before-response', request, id);
        response.end(JSON.stringify(order));
    } else if (request.url === '/entries' && request.method === 'GET') {
        response.writeHead(200, {'content-type': 'application/json'}).end(JSON.stringify(entries()));
    } else if (request.url === '/form.js') {
        response.writeHead(200, {'content-type': 'text/javascript'}).end(fs.readFileSync('form.js'));
    } else if (request.url === '/') {
        response.writeHead(200, {'content-type': 'text/html'}).end(fs.readFileSync('index.html'));
    } else {
        response.writeHead(404).end();
    }
}

http.createServer(handle).listen(Number(process.env.PORT), '127.0.0.1');
