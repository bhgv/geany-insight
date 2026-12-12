/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Own a disposable, authenticated PostgreSQL fixture and execute bounded typed seed/snapshot operations.
 * RU: Управляет временной PostgreSQL с аутентификацией и ограниченными операциями наполнения и чтения. */
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {execFile, spawn} = require('node:child_process');
const {promisify} = require('node:util');
const {randomBytes} = require('node:crypto');
const {setTimeout: wait} = require('node:timers/promises');
const {loopbackPort} = require('./ai_browser_server.cjs');
const execute = promisify(execFile);

/* EN: Select the bundled/local program from an explicit bin directory, or defer to PATH.
 * RU: Выбирает программу из заданного каталога bin либо через PATH. */
function program(name) {
    const folder = process.env.GEANY_INSIGHT_POSTGRES_BIN;
    return folder ? path.join(folder, name + (process.platform === 'win32' ? '.exe' : '')) : name;
}

/* EN: Quote a regular fixture identifier without permitting schema or SQL fragments.
 * RU: Заключает допустимое имя объекта в кавычки без подстановки SQL или схемы. */
function identifier(name) {
    if (typeof name !== 'string' || !/^[A-Za-z_][A-Za-z0-9_]{0,62}$/.test(name) || /^pg_/i.test(name))
        throw new Error('Invalid PostgreSQL fixture identifier.');
    return `"${name}"`;
}

/* EN: Validate a bounded array of wide scalar rows before passing it to PostgreSQL.
 * RU: Проверяет ограниченный массив скалярных строк перед передачей в PostgreSQL. */
function validateRows(rows, width) {
    if (!Array.isArray(rows) || rows.length > 250 || rows.some(row => !Array.isArray(row) || row.length !== width || row.some(cell =>
        cell !== null && !(typeof cell === 'string' && cell.length <= 1000 && !cell.includes('\0')) &&
        !(typeof cell === 'number' && Number.isFinite(cell) && (!Number.isInteger(cell) || Number.isSafeInteger(cell))))))
        throw new Error('PostgreSQL fixtures need up to 250 rows with bounded scalar values.');
    return rows;
}

/* EN: Use standard-conforming string literals for validated seed values (no psql interpolation).
 * RU: Использует стандартные строковые литералы для проверенных значений без интерполяции psql. */
function literal(value) {
    if (value === null) return 'NULL';
    if (typeof value === 'string') return "'" + value.replaceAll("'", "''") + "'";
    return String(value);
}

/* EN: Render typed seed tables and inserts for data as a single transaction.
 * RU: Формирует таблицы и вставки для data одной транзакцией. */
function seedScript(data) {
    if (!Array.isArray(data?.tables) || data.tables.length > 12)
        throw new Error('Use up to twelve PostgreSQL fixture tables.');
    const sql = ['BEGIN;', 'SET standard_conforming_strings TO on;'];
    for (const table of data.tables) {
        const name = identifier(table.name);
        if (!Array.isArray(table.columns) || table.columns.length < 1 || table.columns.length > 16)
            throw new Error('Use one to sixteen PostgreSQL fixture columns.');
        const declared = table.columns.map(column => {
            if (!['INTEGER', 'REAL', 'TEXT'].includes(column.type)) throw new Error('Use INTEGER, REAL or TEXT columns.');
            return identifier(column.name) + ' ' + column.type;
        });
        sql.push(`CREATE TABLE ${name} (${declared.join(', ')});`);
        for (const row of validateRows(table.rows ?? [], table.columns.length))
            sql.push(`INSERT INTO ${name} VALUES (${row.map(literal).join(', ')});`);
    }
    sql.push('COMMIT;');
    return sql.join('\n');
}

/* EN: Canonically compare projected rows as multisets so ordering and duplicates are handled explicitly.
 * RU: Канонически сравнивает мультимножества строк с учётом повторов без учёта порядка. */
function keys(rows) {
    return rows.map(row => JSON.stringify(row)).sort();
}

/* EN: Remove inherited PG settings so diagnostics, DNS, authentication and connections address the owned cluster.
 * RU: Удаляет унаследованные настройки PG, направляя подключения и аутентификацию только в свой кластер. */
function environment() {
    return Object.fromEntries(Object.entries(process.env).filter(([key]) => !/^PG/i.test(key)));
}

/* EN: Run a literal PostgreSQL utility with env and timeout, returning bounded stdout.
 * RU: Выполняет утилиту PostgreSQL с env и timeout и возвращает ограниченный вывод. */
async function command(name, argv, env, timeout) {
    try {
        return (await execute(program(name), argv, {env, timeout, maxBuffer: 768 * 1024, encoding: 'utf8'})).stdout;
    } catch (error) {
        if (error.code === 'ENOENT') throw new Error('Install PostgreSQL utilities or set GEANY_INSIGHT_POSTGRES_BIN.');
        throw error;
    }
}

/* EN: Await Postgres exit after TERM, then send KILL if the owned process has not exited by the deadline.
 * RU: Ждёт завершения Postgres после TERM, затем принудительно завершает свой процесс при необходимости. */
async function stop(child) {
    if (!child.pid || child.exitCode !== null || child.signalCode !== null) return;
    child.kill('SIGTERM');
    for (let n = 0; n < 60 && child.exitCode === null && child.signalCode === null; n++) await wait(25);
    if (child.exitCode === null && child.signalCode === null) {
        child.kill('SIGKILL');
        for (let n = 0; n < 40 && child.exitCode === null && child.signalCode === null; n++) await wait(25);
    }
}

/* EN: Start a password-authenticated temporary PostgreSQL cluster in folder, and seed it before returning its handle.
 * RU: Поднимает временный кластер PostgreSQL с паролем в folder и наполняет его перед возвратом управления. */
async function openPostgres(folder, data, deadline) {
    if (process.geteuid?.() === 0) throw new Error('Run the PostgreSQL fixture as an unprivileged user.');
    const base = environment();
    const cluster = path.join(folder, 'postgres');
    const passwordFile = path.join(folder, 'postgres.password');
    const password = randomBytes(24).toString('hex');
    fs.writeFileSync(passwordFile, password + '\n', {mode: 0o600});
    try {
        await command('initdb', ['-D', cluster, '-U', 'geany_fixture', '--encoding=UTF8', '--locale=C',
            '--auth=scram-sha-256', '--pwfile=' + passwordFile], base, Math.max(1, Math.min(25000, deadline - Date.now())));
    } finally {
        fs.rmSync(passwordFile, {force: true});
    }
    const port = await loopbackPort();
    fs.appendFileSync(path.join(cluster, 'postgresql.conf'), `\nlisten_addresses = '127.0.0.1'\nport = ${port}\n` +
        "unix_socket_directories = ''\nfsync = on\nsynchronous_commit = on\njit = off\n");
    const env = {...base, PGHOST: '127.0.0.1', PGPORT: String(port), PGDATABASE: 'postgres', PGUSER: 'geany_fixture',
        PGPASSWORD: password, PGCONNECT_TIMEOUT: '2', PGOPTIONS: '-c statement_timeout=6000'};
    const child = spawn(program('postgres'), ['-D', cluster], {env: base, stdio: ['ignore', 'ignore', 'pipe']});
    let error = '';
    let spawnError;
    child.on('error', value => { spawnError = value; });
    child.stderr.on('data', chunk => { if (error.length < 4096) error += chunk.toString().slice(0, 4096 - error.length); });
    let closing;

    /* EN: Share the cleanup promise when the runner is interrupted or finishes the case.
     * RU: Объединяет очистку при отмене и после завершения сценария. */
    function close() {
        process.removeListener('SIGTERM', close);
        process.removeListener('SIGINT', close);
        closing ??= stop(child);
        return closing;
    }

    /* EN: Send sql or a generated input filename to the owned cluster using a bounded noninteractive client.
     * RU: Передаёт sql или сформированный файл своему кластеру через ограниченный неинтерактивный клиент. */
    function query(sql, filename) {
        return command('psql', ['-X', '-q', '-t', '-A', '-w', '-v', 'ON_ERROR_STOP=1',
            ...(filename ? ['-f', filename] : ['-c', sql])], env, Math.max(1, Math.min(8000, deadline - Date.now())));
    }

    process.once('SIGTERM', close);
    process.once('SIGINT', close);
    try {
        let ready = false;
        while (Date.now() < deadline && !spawnError && child.exitCode === null && child.signalCode === null) {
            try {
                await query('SELECT 1');
                ready = true;
                break;
            } catch (problem) {
                if (problem.message.includes('GEANY_INSIGHT_POSTGRES_BIN')) throw problem;
                await wait(60);
            }
        }
        if (!ready) throw new Error(spawnError ? spawnError.message : `PostgreSQL fixture did not start: ${error}`);
        const filename = path.join(folder, 'postgres-seed.sql');
        fs.writeFileSync(filename, seedScript(data), {mode: 0o600});
        await query('', filename);
        return {
            name: 'PostgreSQL', close,
            env: {GEANY_EXPERIMENT_DB: '', GEANY_EXPERIMENT_PG_DSN:
                `postgresql://geany_fixture:${password}@127.0.0.1:${port}/postgres`},

            /* EN: Execute one plain-SQL migration together with its transaction boundaries.
             * RU: Выполняет одну SQL-миграцию вместе с границами её транзакции. */
            async migrate(sql) {
                await query('BEGIN;\n' + sql + '\n;\nCOMMIT;');
            },

            /* EN: Read phase's projected table rows in a read-only transaction and compare with typed expectations.
             * RU: Читает заданные колонки в режиме чтения и сопоставляет с ожидаемыми строками этапа phase. */
            async inspect(checks, phase) {
                const result = [];
                for (const check of checks) {
                    if (!Object.hasOwn(check, phase)) continue;
                    if (!Array.isArray(check.columns) || check.columns.length < 1 || check.columns.length > 16)
                        throw new Error('Choose one to sixteen projected PostgreSQL columns.');
                    const columns = check.columns.map(identifier);
                    const table = identifier(check.table);
                    const expected = validateRows(check[phase], columns.length);
                    const text = await query('BEGIN READ ONLY; SELECT COALESCE(json_agg(entries.document), \'[]\'::json)::text ' +
                        `FROM (SELECT json_build_array(${columns.join(', ')}) AS document FROM ${table} LIMIT 251) entries; COMMIT;`);
                    const rows = JSON.parse(text.trim());
                    result.push({table: check.table, columns: check.columns, count: rows.length, expected: expected.length,
                        rows: rows.slice(0, 20), ok: rows.length <= 250 && JSON.stringify(keys(rows)) === JSON.stringify(keys(expected))});
                }
                return result;
            }
        };
    } catch (failure) {
        await close();
        throw failure;
    }
}

module.exports = {openPostgres};
