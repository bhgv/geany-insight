/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run a local HTML entry in an isolated Chromium page and report console, stacks and source observations.
 * RU: Запускает локальный HTML в отдельной странице Chromium и записывает консоль, стек и наблюдения. */
'use strict';
const fs = require('node:fs');
const http = require('node:http');
const os = require('node:os');
const path = require('node:path');
const {spawn} = require('node:child_process');
const {pathToFileURL} = require('node:url');
const {runExperiment} = require('./ai_browser_experiment.cjs');
const {Journey} = require('./ai_browser_experiment_tabs.cjs');
const development = require('./ai_browser_server.cjs');
const {collectCoverage, countRequest, expectedError} = require('./ai_browser_contracts.cjs');
const {casesOf, installRecorder, replay} = require('./ai_browser_scenarios.cjs');
const {Inspector, inProject, operations, sourceMarker, write} = require('./ai_node_observe.cjs');

const contentTypes = {
    '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.mjs': 'text/javascript',
    '.css': 'text/css', '.json': 'application/json', '.map': 'application/json',
    '.svg': 'image/svg+xml', '.png': 'image/png', '.jpg': 'image/jpeg',
    '.webp': 'image/webp', '.wasm': 'application/wasm', '.woff2': 'font/woff2'
};

/* EN: Serve regular files below webRoot through an ephemeral HTTP listener, passing no directory listings.
 * RU: Раздаёт обычные файлы из webRoot через временный HTTP-порт без списка каталогов. */
function listen(webRoot) {
    const server = http.createServer((request, response) => {
        try {
            const url = new URL(request.url, 'http://127.0.0.1');
            const relative = decodeURIComponent(url.pathname).replace(/^\/+/, '');
            const file = fs.realpathSync(path.resolve(webRoot, relative));
            if (request.method !== 'GET' || !inProject(webRoot, file) || !fs.statSync(file).isFile())
                throw new Error('Invalid asset');
            const type = contentTypes[path.extname(file).toLowerCase()] || 'application/octet-stream';
            response.writeHead(200, {'Content-Type': type, 'X-Content-Type-Options': 'nosniff'});
            const stream = fs.createReadStream(file);
            stream.on('error', () => response.destroy());
            response.on('close', () => stream.destroy());
            stream.pipe(response);
        } catch {
            response.writeHead(404);
            response.end();
        }
    });
    return new Promise((resolve, reject) => {
        server.once('error', reject);
        server.listen(0, '127.0.0.1', () => resolve(server));
    });
}

class Browser extends Inspector {
    /* EN: Connect child over its private pipe. config holds the typed plan, origin/webRoot locate files.
     * RU: Подключает child по каналу. config хранит план, origin/webRoot задают файлы. */
    constructor(config, child, origin, webRoot, complete) {
        const input = {
            send: value => child.stdio[3].write(value + '\0')
        };
        super(config, input, complete);
        this.origin = origin;
        this.webRoot = webRoot;
        this.session = undefined;
        this.errorSeen = false;
        this.waiting = config.observations.length > 0;
        this.outputCount = 0;
        this.settled = false;
        this.action = 0;
        this.caseTime = 0;
        this.caseRequests = new Map((config.case?.checks ?? []).filter(check => check.kind === 'request-count')
            .map(check => [check.method + ' ' + check.path, 0]));
        let buffer = '';
        child.stdio[4].setEncoding('utf8');
        child.stdio[4].on('data', chunk => {
            buffer += chunk;
            let separator;
            while ((separator = buffer.indexOf('\0')) >= 0) {
                try {
                    this.receive(buffer.slice(0, separator));
                } catch (error) {
                    this.finish(2, error.message);
                }
                buffer = buffer.slice(separator + 1);
            }
            if (buffer.length > 24 * 1024 * 1024)
                this.finish(2, 'Chromium sent an oversized protocol message.');
        });
        child.stdio[3].on('error', error => this.finish(2, error.message));
        child.stdio[4].on('error', error => this.finish(2, error.message));
    }

    /* EN: Send method and params to the owned page unless the browser itself is the target.
     * RU: Отправляет method и params странице session или самому браузеру. */
    post(method, params = {}, session = this.session) {
        return new Promise((resolve, reject) => {
            const id = ++this.sequence;
            this.pending.set(id, {resolve, reject});
            this.socket.send(JSON.stringify({id, method, params, sessionId: session}));
        });
    }

    /* EN: Resolve same-origin url to a file under webRoot, without following a link outside.
     * RU: Сопоставляет url того же источника с файлом внутри webRoot, без выхода через ссылку. */
    fileAt(url) {
        try {
            const address = new URL(url, this.origin);
            if (address.origin !== this.origin) return '';
            const relative = decodeURIComponent(address.pathname).replace(/^\/+/, '');
            const file = fs.realpathSync(path.resolve(this.webRoot, relative));
            return inProject(this.webRoot, file) && fs.statSync(file).isFile() ? file : '';
        } catch {
            return '';
        }
    }

    /* EN: Convert project file to the URL served by this browser session.
     * RU: Преобразует file проекта в URL сеанса браузера. */
    urlFor(file) {
        return this.origin + '/' + path.relative(this.webRoot, file).split(path.sep).map(encodeURIComponent).join('/');
    }

    /* EN: Write at most 60 console or exception entries, mapping frames to saved source files.
     * RU: Пишет до 60 записей консоли или исключений, сопоставляя кадры исходным файлам. */
    consoleEntry(message, stack, isError) {
        if (isError) {
            this.errorSeen = true;
            this.scenarioError ??= message.split('\n', 1)[0].slice(0, 400)
                .replace(/https?:\/\/127\.0\.0\.1:\d+/g, '<local>');
        }
        if (++this.outputCount > 60 || this.config.logBudget.remaining < 1) return;
        this.config.logBudget.remaining -= Math.min(message.length, 1000) + 600;
        write(this.action && isError ? `Browser step ${this.action}: ${message.slice(0, 1000)}` : message.slice(0, 1000));
        for (const frame of (stack?.callFrames || []).slice(0, 6)) {
            const location = this.location({location: frame});
            if (location) {
                write(`${location.file}:${location.line}: ${frame.functionName || '<module>'} · ${message.slice(0, 180).split('\n')[0]}`);
                sourceMarker(this.config.root, location);
            }
        }
    }

    /* EN: Announce step's action number without sharing a typed value with the assistant.
     * RU: Печатает номер действия step без передачи введённого значения помощнику. */
    writeAction(number, step) {
        this.action = number;
        if (this.config.logBudget.remaining > 0) {
            this.config.logBudget.remaining -= step.selector.length + 40;
            write(`Browser step ${number} · ${step.action} · ${step.selector}`);
        }
    }

    /* EN: Finish with status and elapsed time, optional message and stable failure signature.
     * RU: Завершает со статусом status, временем elapsed, сообщением message и признаком failure. */
    caseResult(status, elapsed, message, failure) {
        if (status && failure)
            write(`BROWSER-FAIL\t${this.config.case.name}\t${JSON.stringify(failure)}`);
        this.caseTime = Math.max(0, Math.round(elapsed));
        this.finish(status, message);
    }

    /* EN: Resolve a protocol response or collect page events from text.
     * RU: Обрабатывает протокольный ответ или события страницы из text. */
    receive(text) {
        const {id, method, params, sessionId} = JSON.parse(text);
        if (id) {
            super.receive(text);
        } else if (this.journey) {
            this.journey.event(method, params, sessionId);
        } else if (method === 'Debugger.scriptParsed' && this.scripts.size < 3000) {
            const file = this.fileAt(params.url);
            if (!file) return;
            let sourceMapURL = params.sourceMapURL;
            if (sourceMapURL && !sourceMapURL.startsWith('data:')) {
                const map = this.fileAt(new URL(sourceMapURL, params.url).href);
                sourceMapURL = map ? pathToFileURL(map).href : '';
            }
            this.scripts.set(params.scriptId, {file, raw: {url: pathToFileURL(file).href, sourceMapURL}, maps: null});
        } else if (method === 'Debugger.paused') {
            this.paused(params).catch(error => this.finish(2, error.message));
        } else if (method === 'Runtime.exceptionThrown') {
            const item = params.exceptionDetails;
            this.consoleEntry(item.exception?.description || item.text, item.stackTrace, true);
        } else if (method === 'Runtime.consoleAPICalled') {
            const message = params.args.map(arg => String(arg.value ?? arg.description ?? arg.type).slice(0, 400)).join(' ');
            this.consoleEntry('Console ' + params.type + ': ' + message, params.stackTrace,
                              params.type === 'error' || params.type === 'assert');
        } else if (method === 'Network.requestWillBeSent' && this.caseRequests.size) {
            countRequest(this, params.request);
        } else if (method === 'Network.responseReceived') {
            const item = params.response;
            if (item.status >= 400 && !expectedError(this, item) &&
                ['Document', 'Script', 'Stylesheet', 'Fetch', 'XHR'].includes(params.type))
                this.consoleEntry(`HTTP ${item.status} · ${item.url}`, null, true);
        } else if (method === 'Target.detachedFromTarget' && params.sessionId === this.session && !this.done) {
            this.finish(1, 'The browser tab closed before the scenario finished.');
        } else if (method === 'Runtime.bindingCalled' && this.recordEvent) {
            this.recordEvent(params);
        } else if (method === 'Page.loadEventFired' && !this.settled && !this.config.record) {
            this.settled = true;
            if (this.config.case) {
                replay(this, this.config.case).catch(error => this.finish(2, error.message));
                return;
            }
            setTimeout(() => {
                if (this.done) return;
                if (this.waiting) {
                    this.finish(1, 'The page finished before the requested browser observation.');
                    return;
                }
                collectCoverage(this).then(() => this.finish(this.errorSeen ? 1 : 0),
                    error => this.finish(2, error.message));
            }, this.config.settle).unref();
        }
    }

    /* EN: Create one blank page, enable runtime evidence and arm the first source point before navigation.
     * RU: Создаёт пустую страницу, включает сбор событий и ставит точку перед загрузкой. */
    async start() {
        if (this.config.journey) {
            this.journey = new Journey(this, this.config.journey);
            await this.journey.run();
            return;
        }
        const {targetId} = await this.post('Target.createTarget', {url: 'about:blank'});
        const {sessionId} = await this.post('Target.attachToTarget', {targetId, flatten: true});
        this.session = sessionId;
        await this.post('Runtime.enable');
        await this.post('Debugger.enable');
        if (this.waiting) {
            await this.post('Debugger.setInstrumentationBreakpoint', {instrumentation: 'beforeScriptExecution'});
            await this.arm(this.config.observations[0]);
        }
        await this.post('Network.enable');
        if (this.config.case?.latency) {
            await this.post('Network.emulateNetworkConditions', {offline: false, latency: this.config.case.latency,
                downloadThroughput: -1, uploadThroughput: -1});
        }
        if (this.config.coverage) {
            await this.post('Profiler.enable');
            await this.post('Profiler.startPreciseCoverage', {callCount: true, detailed: false});
        }
        await this.post('Page.enable');
        if (this.config.record)
            this.recordEvent = await installRecorder(this, this.config.record);
        const result = await this.post('Page.navigate', {
            url: this.config.dev ? this.origin + this.config.route : this.urlFor(this.config.entry)
        });
        if (result.errorText) this.finish(2, result.errorText);
    }

    /* EN: Remove previous markers and arm point directly or by a loaded source map.
     * RU: Снимает прежние точки и ставит point напрямую или через загруженную карту. */
    async arm(point) {
        for (const breakpointId of this.breakpoints.values())
            await this.post('Debugger.removeBreakpoint', {breakpointId});
        this.breakpoints.clear();
        if (!point.file) return;
        if (inProject(this.webRoot, point.file)) {
            const marker = await this.post('Debugger.setBreakpointByUrl', {
                url: this.urlFor(point.file), lineNumber: point.line - 1
            });
            this.breakpoints.set('direct', marker.breakpointId);
        }
        for (const [id, script] of this.scripts)
            await this.mapBreakpoint(point, id, script);
    }

    /* EN: Inspect or step from params, retaining normal page execution for the final Continue.
     * RU: Осматривает кадры или делает шаг из params, сохраняя выполнение страницы после Continue. */
    async paused(params) {
        if (this.done) return;
        const frames = params.callFrames || [];
        const point = this.config.observations[this.index];
        if (!point) {
            await this.post('Debugger.resume');
            return;
        }
        if (params.reason === 'instrumentation') {
            const id = params.data?.scriptId || frames[0]?.location.scriptId;
            const script = this.scripts.get(id);
            if (script) await this.mapBreakpoint(point, id, script);
            await this.post('Debugger.resume');
            return;
        }
        let current = point;
        while (current) {
            if (!this.stepping && operations[current.step]) {
                if (current.step === 'continue') {
                    const next = this.config.observations[this.index + 1];
                    await this.arm(next || {});
                    this.index++;
                    this.waiting = !!next;
                } else {
                    this.stepping = true;
                }
                await this.post(operations[current.step]);
                return;
            }
            await this.inspect(frames, current.frame);
            this.stepping = false;
            current = this.config.observations[++this.index];
            if (current?.file) {
                await this.arm(current);
                await this.post('Debugger.resume');
                return;
            }
        }
        this.finish(0);
    }
}

/* EN: Run config in a fresh Chromium profile against origin/webRoot, with a hard session timeout.
 * RU: Запускает config с новым профилем, origin/webRoot и ограничением времени. */
async function runSession(config, origin, webRoot) {
    const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'geany-browser-'));
    const args = ['--disable-gpu', '--disable-background-networking', '--no-first-run',
                  '--no-default-browser-check', '--remote-debugging-pipe', '--user-data-dir=' + profile,
                  '--proxy-server=http://127.0.0.1:1', '--proxy-bypass-list=<-loopback>;' + new URL(origin).host];
    args.unshift(config.record ? '--no-startup-window' : '--headless');
    const child = spawn(config.browser, args, {stdio: ['ignore', 'ignore', 'pipe', 'pipe', 'pipe']});
    let timer;
    let stderr = '';
    try {
        return await new Promise(resolve => {
            const browser = new Browser(config, child, origin, webRoot,
                status => {
                    browser.journey?.finishRequests();
                    resolve({status, time: browser.caseTime});
                });
            child.stderr.on('data', chunk => {
                if (stderr.length < 5000) stderr += chunk.toString().slice(0, 5000 - stderr.length);
            });
            child.once('error', error => browser.finish(2, error.message));
            child.once('exit', status => browser.finish(2, stderr || 'Chromium exited: ' + status));
            timer = setTimeout(() => browser.finish(124, 'Chromium observation timed out. ' + stderr.slice(0, 800)),
                               config.timeout * 1000);
            browser.start().catch(error => browser.finish(2, error.message));
        });
    } finally {
        clearTimeout(timer);
        if (child.pid && child.exitCode === null && child.signalCode === null) {
            child.stdio[3].end();
            const cleanup = setTimeout(() => child.kill('SIGKILL'), 1000);
            await new Promise(resolve => child.once('close', resolve));
            clearTimeout(cleanup);
        }
        fs.rmSync(profile, {recursive: true, force: true, maxRetries: 3});
    }
}

/* EN: Run config against a static or development server, replaying each case in a fresh browser.
 * RU: Запускает config на статическом или dev-сервере, повторяя сценарии в чистых браузерах. */
async function run(config) {
    config.logBudget = {remaining: 15000};
    config.coverageBudget = {remaining: 36};
    const webRoot = fs.realpathSync(config.dev ? process.cwd() : path.dirname(config.entry));
    const deadline = Date.now() + config.timeout * 1000;
    if (config.plan?.experiment !== undefined)
        return runExperiment(config, webRoot, deadline, runSession);
    const cases = config.plan != null ? casesOf(config.plan) : null;
    const server = config.dev ? await development.start(config.dev, webRoot, Math.min(config.timeout, 25)) :
        await listen(webRoot);
    const origin = config.dev ? server.origin : 'http://127.0.0.1:' + server.address().port;
    try {
        const session = options => runSession({...options, timeout: Math.max(0.1, (deadline - Date.now()) / 1000)},
                                              origin, webRoot);
        if (!cases) return (await session(config)).status;
        let result = 0;
        const outcomes = [];
        for (const item of cases) {
            const times = [];
            let status = 0;
            const repetitions = config.observations.length ? 1 : (item.repeat || 1);
            for (let n = 0; n < repetitions && !status; n++) {
                if (Date.now() >= deadline) {
                    status = 124;
                    break;
                }
                write(`Browser case · ${item.name} · ${n + 1}/${repetitions}`);
                const observation = await session({...config, case: item});
                status = observation.status;
                if (observation.time) times.push(observation.time);
                if (config.observations.length && status === 0) return 0;
            }
            result = Math.max(result, status);
            outcomes.push(`BROWSER-CASE\t${item.name}\t${status}\t${times.join(',')}`);
        }
        outcomes.forEach(write);
        return result;
    } finally {
        if (config.dev) {
            await server.close();
        } else {
            server.closeAllConnections();
            server.close();
        }
    }
}

module.exports = {Browser, listen};

if (require.main === module) {
    run(JSON.parse(fs.readFileSync(process.argv[2], 'utf8'))).then(status => {
        process.exitCode = status;
    }, error => {
        write(error.message);
        process.exitCode = 2;
    });
}
