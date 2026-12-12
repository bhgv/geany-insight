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
     * RU: Отправляет method и params собственной странице или самому браузеру. */
    post(method, params = {}) {
        return new Promise((resolve, reject) => {
            const id = ++this.sequence;
            this.pending.set(id, {resolve, reject});
            this.socket.send(JSON.stringify({id, method, params, sessionId: this.session}));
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
        if (isError) this.errorSeen = true;
        if (++this.outputCount > 60) return;
        write(message);
        for (const frame of (stack?.callFrames || []).slice(0, 10)) {
            const location = this.location({location: frame});
            if (location) {
                write(`${location.file}:${location.line}: ${frame.functionName || '<module>'} · ${message.slice(0, 180).split('\n')[0]}`);
                sourceMarker(this.config.root, location);
            }
        }
    }

    /* EN: Resolve a protocol response or collect page events from text.
     * RU: Обрабатывает протокольный ответ или события страницы из text. */
    receive(text) {
        const {id, method, params} = JSON.parse(text);
        if (id) {
            super.receive(text);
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
        } else if (method === 'Network.responseReceived') {
            const item = params.response;
            if (item.status >= 400 && ['Document', 'Script', 'Stylesheet', 'Fetch', 'XHR'].includes(params.type))
                this.consoleEntry(`HTTP ${item.status} · ${item.url}`, null, true);
        } else if (method === 'Page.loadEventFired' && !this.settled) {
            this.settled = true;
            setTimeout(() => {
                if (this.waiting && !this.done)
                    this.finish(1, 'The page finished before the requested browser observation.');
                else
                    this.finish(this.errorSeen ? 1 : 0);
            }, this.config.settle).unref();
        }
    }

    /* EN: Create one blank page, enable runtime evidence and arm the first source point before navigation.
     * RU: Создаёт пустую страницу, включает сбор событий и ставит точку перед загрузкой. */
    async start() {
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
        await this.post('Page.enable');
        const result = await this.post('Page.navigate', {url: this.urlFor(this.config.entry)});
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

/* EN: Run config with its own profile, loopback listener and hard deadline. Return the observation status.
 * RU: Запускает config с отдельным профилем, loopback-портом и сроком. Возвращает статус. */
async function run(config) {
    const webRoot = fs.realpathSync(path.dirname(config.entry));
    const server = await listen(webRoot);
    const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'geany-browser-'));
    const port = server.address().port;
    const args = ['--headless', '--disable-gpu', '--disable-background-networking', '--no-first-run',
                  '--no-default-browser-check', '--remote-debugging-pipe', '--user-data-dir=' + profile,
                  '--proxy-server=http://127.0.0.1:1', '--proxy-bypass-list=<-loopback>;127.0.0.1:' + port];
    const child = spawn(config.browser, args, {stdio: ['ignore', 'ignore', 'pipe', 'pipe', 'pipe']});
    let timer;
    let stderr = '';
    try {
        return await new Promise(resolve => {
            const browser = new Browser(config, child, 'http://127.0.0.1:' + port, webRoot, resolve);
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
        server.closeAllConnections();
        server.close();
        if (child.pid && child.exitCode === null && child.signalCode === null) {
            child.stdio[3].end();
            const cleanup = setTimeout(() => child.kill('SIGKILL'), 1000);
            await new Promise(resolve => child.once('close', resolve));
            clearTimeout(cleanup);
        }
        fs.rmSync(profile, {recursive: true, force: true, maxRetries: 3});
    }
}

run(JSON.parse(fs.readFileSync(process.argv[2], 'utf8'))).then(status => {
    process.exitCode = status;
}, error => {
    write(error.message);
    process.exitCode = 2;
});
