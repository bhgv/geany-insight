/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run isolated end-to-end fixtures with Chromium, local API assertions and private SQLite snapshots.
 * RU: Запускает сквозные тесты Chromium с проверками локального API и отдельной SQLite. */
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {execFile} = require('node:child_process');
const {promisify} = require('node:util');
const {createHash} = require('node:crypto');
const {FixtureService, validateFault, sourceLocation} = require('./ai_browser_experiment_fault.cjs');
const {openPostgres} = require('./ai_browser_experiment_pg.cjs');
const {Delivery, CHECK, componentDirectory, isDeliveryAction, validateDelivery} = require('./ai_browser_experiment_delivery.cjs');
const {RaceDelivery, expandCases, validateRace} = require('./ai_browser_experiment_race.cjs');
const {evidence, signature, reduceRace} = require('./ai_browser_experiment_reduce_race.cjs');
const {checkStep} = require('./ai_browser_scenarios.cjs');
const {requestId} = require('./ai_browser_experiment_tabs.cjs');
const execute = promisify(execFile);

/* EN: Only exact same-origin absolute paths can be used as API/trace targets.
 * RU: Для API и трассы разрешены только точные абсолютные пути того же сервера. */
function localPath(value) {
    return typeof value === 'string' && /^\/(?!\/)[A-Za-z0-9._~/-]{0,299}$/.test(value) &&
        !value.split('/').some(part => part === '.' || part === '..');
}

/* EN: Ensure each step addresses a declared tab, with bounded waits and supported actions.
 * RU: Проверяет, что действие относится к заданной вкладке и использует допустимые ожидания и команды. */
function validStep(step, tabs) {
    if (!step || (!tabs.has(step.tab) && step.action !== 'restart-at-fault') || (step.timeoutMs !== undefined &&
        (!Number.isInteger(step.timeoutMs) || step.timeoutMs < 100 || step.timeoutMs > 5000)))
        throw new Error('Each action needs a known tab and a wait between 100 and 5000 milliseconds.');
    if (step.action === 'pause') {
        if (!Number.isInteger(step.milliseconds) || step.milliseconds < 1 || step.milliseconds > 3000)
            throw new Error('Pause must be between 1 and 3000 milliseconds.');
    } else if (!['reload', 'restart-at-fault'].includes(step.action)) {
        checkStep(step);
    }
}

/* EN: Validate a versioned plan and optional API expectations before launching the server.
 * RU: Проверяет версию плана и условия API до запуска сервера. */
function validate(plan) {
    const experiment = plan.experiment;
    if (plan.version !== 1 || !experiment?.seed || !Array.isArray(plan.cases) || plan.cases.length < 1 || plan.cases.length > 8)
        throw new Error('Expected a version 1 end-to-end plan with a SQLite seed and one to eight cases.');
    const engine = experiment.engine ?? 'sqlite';
    if (!['sqlite', 'postgresql'].includes(engine)) throw new Error('Supported fixture engines are SQLite and PostgreSQL.');
    for (const list of [experiment.setup ?? [], experiment.migrations ?? [], experiment.rollback ?? [], experiment.recovery ?? []])
        if (!Array.isArray(list) || list.length > 12 || list.some(file => !sourceLocation(file, 1)[0] || !file.endsWith('.sql')))
            throw new Error('Use up to twelve relative .sql files for setup or migrations.');
    const header = experiment.traceHeader ?? 'x-request-id';
    if (typeof header !== 'string' || !/^[a-z][a-z0-9-]{0,62}$/.test(header))
        throw new Error('Use a lowercase HTTP trace header.');
    const paths = experiment.tracePaths ?? [];
    if (!Array.isArray(paths) || paths.length > 16 || paths.some(item => !localPath(item)))
        throw new Error('Use up to sixteen exact local paths for tracing.');
    const names = new Set();
    for (const item of plan.cases) {
        if (!item || typeof item.name !== 'string' || !item.name.trim() || item.name.length > 100 ||
            /[\u0000-\u001f]/.test(item.name) || names.has(item.name))
            throw new Error('Each end-to-end case needs a unique name.');
        names.add(item.name);
        if (!Array.isArray(item.tabs) || item.tabs.length < 1 || item.tabs.length > 4 ||
            item.tabs.some(tab => typeof tab !== 'string' || !/^[A-Za-z][A-Za-z0-9_-]{0,31}$/.test(tab)))
            throw new Error('End-to-end cases need one to four named tabs.');
        const tabs = new Set(item.tabs);
        if (tabs.size !== item.tabs.length || !Array.isArray(item.steps) || !item.steps.length || item.steps.length > 60 ||
            (item.repeat !== undefined && (!Number.isInteger(item.repeat) || item.repeat < 1 || item.repeat > 5)))
            throw new Error('Use unique tabs, one to sixty steps and one to five repeats.');
        validateFault(item, paths);
        let actions = 0;
        for (const entry of item.steps) {
            const steps = entry?.parallel ?? [entry];
            if (!Array.isArray(steps) || steps.length < 1 || steps.length > 4 || new Set(steps.map(step => step?.tab)).size !== steps.length)
                throw new Error('Parallel actions must target separate tabs.');
            for (const step of steps) {
                if (entry?.parallel && (step?.action === 'restart-at-fault' || isDeliveryAction(step?.action)))
                    throw new Error('Put controller actions between groups of browser actions.');
                if (!isDeliveryAction(step?.action)) validStep(step, tabs);
            }
            actions += steps.length;
        }
        const api = item.api ?? [];
        const allowed = item.allowHttp ?? [];
        if (actions > 60 || !Array.isArray(allowed) || allowed.length > 16 || allowed.some(entry =>
            !entry || !localPath(entry.path) || !Number.isInteger(entry.status) || entry.status < 400 || entry.status > 599) ||
            !Array.isArray(api) || api.length > 16 || api.some(check => !check || !localPath(check.path) ||
                !Number.isInteger(check.status) || check.status < 100 || check.status > 599 ||
                (check.phase !== undefined && (typeof check.phase !== 'string' ||
                    (!['before', 'recovered', 'after'].includes(check.phase) && !CHECK.test(check.phase)))) ||
                (check.target !== undefined && (check.target !== 'receiver' || !item.delivery))) ||
            (item.database !== undefined && (!Array.isArray(item.database) || item.database.length > 16)))
            throw new Error('Invalid bounded API, database or allowed HTTP contracts.');
        if (item.steps.some(step => step.action === 'rollback-delivery') && !experiment.rollback?.length)
            throw new Error('Declare rollback SQL before scheduling rollback-delivery.');
        if (item.steps.some(step => step.action === 'requeue-delivery') && !experiment.recovery?.length)
            throw new Error('Declare recovery SQL before scheduling requeue-delivery.');
        validateDelivery(item, experiment.delivery);
        validateRace(item);
    }
    return {header, paths, engine};
}

/* EN: Prepare a sanitized, length-limited TSV field for terminal and Geany report consumers.
 * RU: Готовит ограниченное поле TSV для терминала и окна отчёта Geany. */
function field(value, limit = 500) {
    return String(value ?? '').replace(/[\x00-\x1f\x7f]/g, ' ').slice(0, limit);
}

/* EN: Return a canonical string of typed JSON for structural API assertions, independent of object key order.
 * RU: Нормализует JSON для структурной проверки API независимо от порядка ключей. */
function canonical(value) {
    if (Array.isArray(value)) return '[' + value.map(canonical).join(',') + ']';
    if (value && typeof value === 'object')
        return '{' + Object.keys(value).sort().map(key => JSON.stringify(key) + ':' + canonical(value[key])).join(',') + '}';
    return JSON.stringify(value);
}

/* EN: Read a bounded API JSON response from a local origin. Redirects and uncontrolled body sizes are rejected.
 * RU: Читает ограниченный JSON от локального сервера. Перенаправления и большие тела отклоняются. */
async function apiCheck(origin, check, emit, deadline) {
    let status;
    let match = false;
    const signal = AbortSignal.timeout(Math.max(1, Math.min(3000, deadline - Date.now())));
    try {
        const response = await fetch(origin + check.path, {signal, redirect: 'error'});
        status = response.status;
        if (!Object.hasOwn(check, 'json')) {
            await response.body?.cancel();
            match = status === check.status;
        } else if (status === check.status && response.body) {
            const chunks = [];
            let count = 0;
            for await (const chunk of response.body) {
                count += chunk.byteLength;
                if (count > 65536) throw new Error('API body exceeds 64 KiB.');
                chunks.push(Buffer.from(chunk));
            }
            match = canonical(JSON.parse(Buffer.concat(chunks).toString('utf8'))) === canonical(check.json);
        } else {
            await response.body?.cancel();
        }
        emit('API', '', match ? 'pass' : 'fail', '', 0, `${check.phase ?? 'after'} GET ${check.path} · HTTP ${status} · expected ${check.status}` +
            (Object.hasOwn(check, 'json') ? ` · JSON ${match ? 'matches' : 'differs'}` : ''));
    } catch (error) {
        emit('API', '', 'fail', '', 0, `${check.phase ?? 'after'} GET ${check.path} · ${error.message}`);
    }
    return match;
}

/* EN: Run the Python SQLite helper under its hard deadline; return its bounded stdout.
 * RU: Запускает помощник SQLite с ограничением времени и возвращает ограниченный stdout. */
async function sqlite(config, deadline, ...args) {
    const helper = path.join(__dirname, 'ai_browser_experiment.py');
    const {stdout} = await execute(config.python, ['-I', helper, ...args],
        {timeout: Math.max(1, Math.min(8000, deadline - Date.now())), maxBuffer: 768 * 1024, encoding: 'utf8'});
    return stdout;
}

/* EN: Seed SQLite and return the same bounded database operations as the PostgreSQL fixture.
 * RU: Наполняет SQLite и возвращает те же ограниченные операции, что и у PostgreSQL. */
async function openSQLite(config, folder, seed, checks, deadline) {
    const database = path.join(folder, 'experiment.sqlite');
    const inputs = path.join(folder, 'checks.json');
    fs.writeFileSync(inputs, JSON.stringify(checks), {mode: 0o600});
    await sqlite(config, deadline, 'seed', database, seed);
    return {
        name: 'SQLite', env: {GEANY_EXPERIMENT_DB: database, GEANY_EXPERIMENT_PG_DSN: ''}, close: async () => {},
        migrate: async (_sql, filename) => sqlite(config, deadline, 'migrate', database, filename),
        inspect: async (_checks, phase) => JSON.parse(await sqlite(config, deadline, 'inspect', database, inputs, phase))
    };
}

/* EN: Inspect the selected phase, recording expected counts and bounded example rows.
 * RU: Сверяет выбранный этап, записывает ожидаемое количество и ограниченный пример строк. */
async function inspectEnvironment(database, checks, phase, emit) {
    const results = await database.inspect(checks, phase);
    for (const result of results) {
        const sample = JSON.stringify(result.rows);
        emit('DATABASE', '', result.ok ? 'pass' : 'fail', '', 0,
            `${phase} ${result.table} (${result.columns.join(', ')}) · rows ${result.count}/${result.expected} · ${sample.slice(0, 250)}`);
    }
    return results.every(result => result.ok);
}

/* EN: Read plain SQL only from checkout root and run each script with its own migration transaction.
 * RU: Читает SQL только из снимка проекта и выполняет каждый скрипт в собственной транзакции миграции. */
async function applyScripts(database, files, webRoot, phase, emit) {
    for (const file of files) {
        try {
            const fullPath = fs.realpathSync(path.join(webRoot, file));
            const relative = path.relative(webRoot, fullPath);
            if (!relative || relative.startsWith('..' + path.sep) || relative === '..' || path.isAbsolute(relative) ||
                !fs.statSync(fullPath).isFile() || fs.statSync(fullPath).size > 12288)
                throw new Error('Choose a local .sql file up to 12 KiB.');
            const sql = new TextDecoder('utf-8', {fatal: true}).decode(fs.readFileSync(fullPath));
            await database.migrate(sql, fullPath);
            emit('MIGRATION', '', 'pass', file, 1, `${phase} · ${database.name} · ${file}`);
        } catch (error) {
            const text = error.stderr || error.message;
            const line = /(?:^|\n)LINE (\d+):/.exec(text);
            emit('MIGRATION', '', 'fail', file, line ? Math.max(1, Number(line[1]) - 1) : 1, `${phase} · ${text}`);
            return false;
        }
    }
    return true;
}

/* EN: Link typed server events from file to browser requests, preserving only validated project-relative source paths.
 * RU: Связывает типизированные события сервера из file с запросами и сохраняет проверенные пути исходников. */
function serverTrace(file, emit) {
    if (!fs.existsSync(file)) return;
    const stats = fs.lstatSync(file);
    if (!stats.isFile() || stats.size > 128 * 1024) {
        emit('SERVER', '', 'unavailable', '', 0, 'Trace is not a regular file or exceeds 128 KiB.');
        return;
    }
    for (const line of fs.readFileSync(file, 'utf8').split(/\r?\n/).slice(0, 100)) {
        if (!line || line.length > 4000) continue;
        let event;
        try { event = JSON.parse(line); } catch { continue; }
        const id = requestId(event?.requestId);
        if (!id || !['handler', 'log', 'database', 'worker', 'receiver'].includes(event.kind)) continue;
        const [source, number] = sourceLocation(event.source, event.line);
        emit(['worker', 'receiver'].includes(event.kind) ? event.kind.toUpperCase() : 'SERVER', id, event.kind, source, number,
            [event.event, event.table, event.operation].filter(value => typeof value === 'string').join(' · '), event.at);
    }
}

/* EN: Run one case/repeat with a new seed, server and browser. Clean up after API and after-state checks.
 * RU: Запускает повтор сценария с новой БД, сервером и браузером. Очищает ресурсы после проверок. */
async function runCase(config, item, settings, webRoot, runSession, emit, deadline) {
    const folder = fs.mkdtempSync(path.join(config.experimentWorkspace, 'fixture-'));
    const seed = path.join(folder, 'seed.json');
    const trace = path.join(folder, 'trace.jsonl');
    const data = config.plan.experiment;
    const checks = item.database ?? [];
    let database;
    let service;
    let delivery;

    /* EN: Coordinate termination of owned components before the CLI or editor runner exits.
     * RU: Согласованно завершает тестовые процессы перед выходом из CLI или редактора. */
    async function abortDelivery() {
        try {
            if (delivery) await delivery.close();
        } finally {
            try {
                if (service) await service.close();
            } finally {
                if (database) await database.close();
                process.exit(130);
            }
        }
    }

    try {
        fs.writeFileSync(seed, JSON.stringify(data.seed), {mode: 0o600});
        database = settings.engine === 'postgresql' ? await openPostgres(folder, data.seed, deadline) :
            await openSQLite(config, folder, seed, checks, deadline);
        emit('DATABASE', '', 'ready', '', 0, `Fresh ${database.name} fixture`);
        const defer = item.delivery?.migrateAt;
        const migrate = async () => await applyScripts(database, data.migrations ?? [], webRoot, 'migration', emit) &&
            await inspectEnvironment(database, checks, 'migrated', emit);
        if (!await applyScripts(database, data.setup ?? [], webRoot, 'old schema', emit) ||
            !await inspectEnvironment(database, checks, 'before', emit) || (!defer && !await migrate())) return 1;
        let env = {...database.env, GEANY_EXPERIMENT_TRACE: trace, GEANY_EXPERIMENT_DIR: folder, GEANY_EXPERIMENT_SEED: seed};
        if (item.delivery) {
            process.once('SIGTERM', abortDelivery);
            process.once('SIGINT', abortDelivery);
            const Controller = item.delivery.race ? RaceDelivery : Delivery;
            delivery = new Controller(config, item, folder, webRoot, env, emit, deadline);
            await delivery.perform(() => delivery.open());
            env = {...delivery.env, GEANY_EXPERIMENT_COMPONENT: 'server',
                GEANY_EXPERIMENT_COMPONENT_VERSION: item.delivery.server?.version ?? 'default'};
        }
        const serverConfig = delivery ? {...config, dev: item.delivery.server?.command ?? config.dev, deliveryOwnsSignals: true} : config;
        const serverRoot = componentDirectory(webRoot, item.delivery?.server);
        service = new FixtureService(serverConfig, serverRoot, folder, env, item.fault, emit, deadline);
        const origin = delivery ? await delivery.perform(() => service.launch()) : await service.launch();
        if (delivery) emit('SERVICE', '', 'started', '', 0, `server ${env.GEANY_EXPERIMENT_COMPONENT_VERSION} ready`);
        const verify = async (phase, report = true, until = deadline) => {
            const output = report ? emit : () => {};
            let passed = true;
            for (const check of item.api ?? [])
                if ((check.phase ?? 'after') === phase &&
                    !await apiCheck(check.target === 'receiver' ? delivery.origin : origin, check, output, until)) passed = false;
            return passed;
        };
        if (!await verify('before')) return 1;
        /* EN: Run a delivery action with the owned server and database for this case.
         * RU: Выполняет шаг доставки на сервере и БД текущего сценария. */
        const deliveryStep = action => delivery.perform(async () => {
            if (action.action === 'switch-server') {
                const version = item.delivery.versions[action.version];
                return service.switchVersion(version, componentDirectory(webRoot, version));
            }
            if (action.action === 'migrate-delivery') return migrate();
            if (action.action === 'requeue-delivery')
                return applyScripts(database, data.recovery, webRoot, 'requeue', emit);
            if (action.action === 'rollback-delivery')
                return applyScripts(database, data.rollback, webRoot, 'rollback', emit);
            return delivery.step(action, defer === 'worker-start' ? migrate : async () => true,
                async (phase, report, until) => {
                    const matches = await inspectEnvironment(database, checks, phase, report ? emit : () => {});
                    return await verify(phase, report, until) && matches;
                });
        });
        const context = {item, header: settings.header, paths: new Set(settings.paths), emit, service, isDeliveryAction,
            deliveryStep, recovered: async () => await inspectEnvironment(database, checks, 'recovered', emit) && await verify('recovered')};
        const observation = await runSession({...config, case: undefined, journey: context,
            timeout: Math.max(0.1, (deadline - Date.now()) / 1000)}, origin, webRoot);
        let status = observation.status;
        if (delivery?.transport && !delivery.transport.applied()) {
            emit('TRANSPORT', '', 'fail', '', 0, 'The planned transport fault was never observed.');
            status ||= 1;
        }
        if (!await verify('after') && !status) status = 1;
        if (!await inspectEnvironment(database, checks, 'after', emit) && !status) status = 1;
        return status;
    } finally {
        process.removeListener('SIGTERM', abortDelivery);
        process.removeListener('SIGINT', abortDelivery);
        try {
            try {
                if (delivery) await delivery.close();
            } finally {
                if (service) await service.close();
                serverTrace(trace, emit);
            }
        } finally {
            if (database) await database.close();
            fs.rmSync(folder, {recursive: true, force: true, maxRetries: 3});
        }
    }
}

/* EN: Execute a portable experiment and emit sanitized TSV to the ordinary check log and optional report file.
 * RU: Выполняет переносимый эксперимент, пишет TSV в журнал проверки и необязательный файл отчёта. */
async function runExperiment(config, webRoot, deadline, runSession) {
    if (!config.dev || config.record || config.observations.length || !config.experimentWorkspace)
        throw new Error('End-to-end plans require a local development server and a noninteractive Chromium run.');
    const cases = expandCases(config.plan.cases);
    const settings = validate({...config.plan, cases});
    const reduce = config.plan.experiment.raceReduction;
    if (reduce !== undefined && (!Number.isInteger(reduce) || reduce < 0 || reduce > 8))
        throw new Error('Race reduction accepts a budget of zero to eight replays.');
    const hash = config.fixtureHash || createHash('sha256').update(JSON.stringify(config.plan)).digest('hex');
    const rows = ['E2E-REPORT\t1\t' + (config.revision ?? '') + '\t' + hash];
    let status = 0;
    let count = 0;
    let shortened = false;
    const browserSummary = [];
    let candidate = null;
    let failing = null;
    for (const item of cases) {
        let caseStatus = 0;
        let failure = '';
        for (let repetition = 1; repetition <= (item.repeat ?? 1); repetition++) {
            if (Date.now() >= deadline) { caseStatus = 124; status = 124; break; }
            const beginning = Date.now();
            const events = [];
            const observed = item.delivery?.race ? evidence(item) : null;
            const emit = (kind, request, outcome, source, line, detail, timestamp) => {
                observed?.emit(kind, request, outcome, source, line, detail);
                if (!failure && outcome === 'fail') failure = `${kind} · ${field(detail, 180).split(' · rows ')[0]}`;
                if (count >= 600 && kind !== 'CASE') { shortened = true; return; }
                const now = Date.now();
                const at = Number.isSafeInteger(timestamp) && timestamp >= beginning && timestamp <= now ? timestamp : now;
                const elapsed = Math.max(0, at - beginning);
                events.push({elapsed, text: ['E2E', kind, item.name, repetition, request, outcome, source, line, detail, elapsed]
                    .map(value => field(value)).join('\t')});
                count++;
            };
            if (item.schedule) emit('SCHEDULE', '', 'planned', '', 0, item.schedule);
            let result;
            try {
                result = await runCase(config, item, settings, webRoot, runSession, emit, deadline);
            } catch (error) {
                result = Date.now() >= deadline ? 124 : 2;
                emit('SETUP', '', result, '', 0, error.stderr || error.message);
            }
            if (result === 1 && !failing) failing = item;
            if (result === 1 && observed && signature(observed) && !candidate)
                candidate = {item, observed};
            emit('CASE', '', result, '', 0, result === 0 ? 'Passed' : result === 1 ? 'Assertion failed' : 'Unavailable');
            rows.push(...events.sort((a, b) => a.elapsed - b.elapsed).map(event => event.text));
            caseStatus = Math.max(caseStatus, result);
            status = Math.max(status, result);
        }
        browserSummary.push(`BROWSER-CASE\t${item.name}\t${caseStatus}\t`);
        if (caseStatus === 1 && failure) browserSummary.push(`BROWSER-FAIL\t${item.name}\t${JSON.stringify(failure)}`);
        if (status === 124) break;
    }
    if (candidate && (reduce || config.reducedScenario)) {
        try {
            const result = await reduceRace(config, candidate.item, candidate.observed, reduce || 0, deadline,
                async (item, emit) => {
                    try { return await runCase(config, item, settings, webRoot, runSession, emit, deadline); }
                    catch { return 2; }
                });
            rows.push(['E2E', 'RACE', candidate.item.name, '1', '', 'replay', '', '0',
                `Reproducing schedule · ${result.initial} → ${result.remaining} steps · ${result.tries} replays`, ''].join('\t'));
            rows.push('E2E-RACE-PLAN\t1\t' + result.encoded);
        } catch (error) {
            rows.push(['E2E', 'RACE', candidate.item.name, '1', '', 'unavailable', '', '0', field(error.message), ''].join('\t'));
        }
    }
    if (failing && !rows.some(row => row.startsWith('E2E-RACE-PLAN\t'))) {
        const {raceReduction: _enabled, ...experiment} = config.plan.experiment;
        const replay = Buffer.from(JSON.stringify({version: 1, experiment, cases: [{...failing, repeat: 1}]}, null, 2) + '\n');
        if (replay.length <= 32768) rows.push('E2E-FAIL-PLAN\t1\t' + replay.toString('base64'));
    }
    if (shortened) rows.push('E2E\tSETUP\t\t0\t\ttruncated\t\t0\tReport detail limit reached.');
    rows.push(`E2E-END\t${status}`);
    const encoded = rows.join('\n') + '\n';
    if (config.report) fs.writeFileSync(config.report, encoded, {flag: 'wx', mode: 0o600});
    process.stdout.write(encoded + browserSummary.join('\n') + '\n');
    return status;
}

module.exports = {runExperiment};
