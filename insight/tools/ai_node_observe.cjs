/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Inspect a local Node child over its ephemeral loopback endpoint and map emitted JavaScript back to TypeScript.
 * RU: Осматривает локальный процесс Node через временный loopback-порт и сопоставляет JavaScript с TypeScript. */
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const { fileURLToPath, pathToFileURL } = require('node:url');
const { spawn } = require('node:child_process');

const BASE64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
const operations = {next: 'Debugger.stepOver', step: 'Debugger.stepInto',
                     finish: 'Debugger.stepOut', continue: 'Debugger.resume'};

/* EN: Resolve a file URL or local name relative to base, returning an empty string on failure.
 * RU: Определяет файловый URL или имя относительно base, при ошибке возвращает пустую строку. */
function localFile(value, base = process.cwd()) {
    if (!value) return '';
    try {
        if (value.startsWith('file:')) return path.normalize(fileURLToPath(value));
        if (/^[A-Za-z][A-Za-z0-9+.-]*:/.test(value) && !path.isAbsolute(value)) return '';
        return path.resolve(base, value);
    } catch {
        return '';
    }
}

/* EN: Return an exact inspector pattern for the URL and raw names V8 can assign to file.
 * RU: Возвращает точный шаблон инспектора для форм URL и сырого имени file в V8. */
function scriptPattern(file) {
    const names = new Set([pathToFileURL(file).href, file, file.split(path.sep).join('/')]);
    const escaped = Array.from(names, name => name.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'));
    return `^(?:${escaped.join('|')})$`;
}

/* EN: Check whether file belongs to root without following paths outside the saved project.
 * RU: Проверяет принадлежность file к root рабочей копии без выхода наружу. */
function inProject(root, file) {
    if (!file) return false;
    const relative = path.relative(root, file);
    return relative !== '' && !path.isAbsolute(relative) && relative !== '..' && !relative.startsWith('..' + path.sep);
}

/* EN: Read base64-VLQ fields from a source map segment.
 * RU: Читает поля base64-VLQ из сегмента карты исходников segment. */
function decodeSegment(segment) {
    const values = [];
    let accumulator = 0;
    let shift = 0;
    for (const char of segment) {
        const index = BASE64.indexOf(char);
        if (index < 0 || shift > 25) return [];
        accumulator += (index & 31) * (2 ** shift);
        if (index & 32) {
            shift += 5;
        } else {
            const magnitude = Math.floor(accumulator / 2);
            values.push(accumulator & 1 ? -magnitude : magnitude);
            accumulator = 0;
            shift = 0;
        }
    }
    return shift ? [] : values;
}

/* EN: Load bounded local or inline source map for script under root. Keep useful line mappings.
 * RU: Читает ограниченную локальную или встроенную карту script из root и сохраняет строки. */
function sourceMappings(root, script) {
    const file = localFile(script.url);
    const mapURL = script.sourceMapURL;
    if (!inProject(root, file) || !mapURL) return [];
    try {
        let mapFile = file;
        let text;
        if (mapURL.startsWith('data:application/json') && mapURL.includes(',')) {
            const split = mapURL.indexOf(',');
            if (mapURL.length > 2000000) return [];
            const body = mapURL.slice(split + 1);
            text = mapURL.slice(0, split).includes(';base64') ?
                Buffer.from(body, 'base64').toString('utf8') : decodeURIComponent(body);
        } else {
            mapFile = fs.realpathSync(localFile(mapURL, path.dirname(file)));
            if (!inProject(root, mapFile) || fs.statSync(mapFile).size > 1500000) return [];
            text = fs.readFileSync(mapFile, 'utf8');
        }
        const data = JSON.parse(text);
        if (data.version !== 3 || !Array.isArray(data.sources) || typeof data.mappings !== 'string') return [];
        const base = data.sourceRoot ? localFile(data.sourceRoot, path.dirname(mapFile)) : path.dirname(mapFile);
        const sources = data.sources.map(source => localFile(source, base));
        const result = [];
        let source = 0;
        let originalLine = 0;
        let originalColumn = 0;
        const lines = data.mappings.split(';');
        for (let line = 0; line < lines.length && result.length < 50000; line++) {
            let column = 0;
            for (const encoded of lines[line].split(',')) {
                const fields = decodeSegment(encoded);
                if (!fields.length) continue;
                column += fields[0];
                if (fields.length < 4) continue;
                source += fields[1];
                originalLine += fields[2];
                originalColumn += fields[3];
                if (inProject(root, sources[source]) && originalLine >= 0 && result.length < 50000)
                    result.push({file: sources[source], originalLine, originalColumn, line, column});
            }
        }
        return result;
    } catch {
        return [];
    }
}

/* EN: Find bounded project JavaScript files with local map directives before Node loads them.
 * RU: Находит ограниченный список JavaScript с картами исходников до их загрузки Node. */
function emittedScripts(root, entry) {
    const pending = [root];
    const files = new Set([entry]);
    let visited = 0;
    while (pending.length && visited < 12000 && files.size < 3000) {
        const directory = pending.pop();
        let children;
        try {
            children = fs.readdirSync(directory, {withFileTypes: true});
        } catch {
            continue;
        }
        for (const child of children) {
            if (++visited > 12000 || files.size >= 3000) break;
            if (['.git', 'node_modules'].includes(child.name)) continue;
            const candidate = path.join(directory, child.name);
            if (child.isDirectory() && pending.length < 2000) pending.push(candidate);
            if (child.isFile() && /\.[cm]?js$/i.test(child.name)) files.add(candidate);
        }
    }
    const scripts = [];
    for (const file of files) {
        try {
            const handle = fs.openSync(file, 'r');
            try {
                const size = fs.fstatSync(handle).size;
                const tail = Buffer.alloc(Math.min(size, 65536));
                fs.readSync(handle, tail, 0, tail.length, size - tail.length);
                const map = tail.toString().match(/(?:\/\/|\/\*)[#@]\s*sourceMappingURL=(\S+)/g)?.at(-1);
                if (map) scripts.push({file, url: pathToFileURL(file).href, sourceMapURL: map.split('sourceMappingURL=')[1]});
            } finally {
                fs.closeSync(handle);
            }
        } catch {
            // Generated files can be absent or unreadable.
        }
    }
    return scripts;
}

/* EN: Write a short observation or terminal marker directly while the main Node thread is paused.
 * RU: Записывает наблюдение или итоговую отметку, пока основной поток Node остановлен. */
function write(text) {
    fs.writeSync(1, String(text).slice(0, 4000) + '\n');
}

/* EN: Emit a saved source marker for location under root when its path is safe to display.
 * RU: Печатает метку location внутри root, если путь можно показать. */
function sourceMarker(root, location) {
    if (!inProject(root, location.file)) return;
    const relative = path.relative(root, location.file).split(path.sep).join('/');
    if (!/[\t\r\n]/.test(relative))
        write(`SOURCE\t${relative}\t${location.line}`);
}

class Inspector {
    /* EN: Prepare the typed plan from config and track loaded scripts in the main thread.
     * RU: Готовит план из config и отслеживает исходники основного потока. */
    constructor(config, socket, complete) {
        this.config = config;
        this.socket = socket;
        this.complete = complete;
        this.pending = new Map();
        this.sequence = 0;
        this.continuing = false;
        this.emitted = null;
        this.scripts = new Map();
        this.breakpoints = new Map();
        this.index = 0;
        this.stepping = false;
        this.done = false;
    }

    /* EN: Send a fixed method with params and resolve its response from the owned Node child.
     * RU: Отправляет заданный метод с params и возвращает ответ запущенного процесса Node. */
    post(method, params = {}) {
        return new Promise((resolve, reject) => {
            const id = ++this.sequence;
            this.pending.set(id, {resolve, reject});
            this.socket.send(JSON.stringify({id, method, params}));
        });
    }

    /* EN: Dispatch a protocol message from the local socket to the pending request or observation.
     * RU: Передаёт сообщение локального сокета ожидающему запросу или наблюдению. */
    receive(text) {
        const {id, method, params, result, error} = JSON.parse(text);
        if (id && this.pending.has(id)) {
            const {resolve, reject} = this.pending.get(id);
            this.pending.delete(id);
            if (error) reject(new Error(error.message));
            else resolve(result || {});
        } else if (method === 'Debugger.scriptParsed' && this.scripts.size < 3000) {
            this.scripts.set(params.scriptId, {file: localFile(params.url), raw: params, maps: null});
        } else if (method === 'Debugger.paused') {
            this.paused(params).catch(error => this.finish(2, error.message));
        }
    }

    /* EN: Start tracking compiled files and arm the first observation before application startup.
     * RU: Начинает отслеживать загруженные файлы и выставляет первую точку перед стартом. */
    async start() {
        this.socket.addEventListener('message', event => this.receive(event.data));
        await this.post('Debugger.enable');
        await this.post('Debugger.setPauseOnExceptions', {state: 'uncaught'});
        await this.post('Debugger.setInstrumentationBreakpoint', {instrumentation: 'beforeScriptExecution'});
        await this.arm(this.config.observations[0]);
        await this.post('Runtime.runIfWaitingForDebugger');
    }

    /* EN: Return cached source mappings for script when used for a location or breakpoint.
     * RU: Возвращает карту script для отображения позиции или точки останова. */
    maps(script) {
        if (script.maps === null) script.maps = sourceMappings(this.config.root, script.raw);
        return script.maps;
    }

    /* EN: Bind point to script id if a preloaded URL pattern missed its actual name or source map.
     * RU: Привязывает point к скрипту id, если его фактическое имя или карта не подошли под готовый шаблон. */
    async mapBreakpoint(point, id, script) {
        if (!point.file || !script.file || this.breakpoints.has(id)) return;
        const usesPreset = new RegExp(scriptPattern(script.file)).test(script.raw.url);
        if (script.file === point.file && !usesPreset && this.breakpoints.has('direct')) {
            const {breakpointId} = await this.post('Debugger.setBreakpointByUrl', {
                url: script.raw.url, lineNumber: point.line - 1
            });
            this.breakpoints.set(id, breakpointId);
            return;
        }
        if (!script.raw.sourceMapURL || (usesPreset && this.breakpoints.has('mapped:' + script.file))) return;
        const entry = this.maps(script).find(item => item.file === point.file && item.originalLine === point.line - 1);
        if (!entry) return;
        const { breakpointId } = await this.post('Debugger.setBreakpoint', {
            location: {scriptId: id, lineNumber: entry.line, columnNumber: entry.column}
        });
        this.breakpoints.set(id, breakpointId);
    }

    /* EN: Clear previous breakpoints and arm point in original or generated project sources.
     * RU: Снимает предыдущие точки и выставляет point в исходниках или сгенерированном коде. */
    async arm(point) {
        for (const breakpointId of this.breakpoints.values())
            await this.post('Debugger.removeBreakpoint', {breakpointId});
        this.breakpoints.clear();
        if (!point.file) return;
        const { breakpointId } = await this.post('Debugger.setBreakpointByUrl', {
            urlRegex: scriptPattern(point.file), lineNumber: point.line - 1
        });
        this.breakpoints.set('direct', breakpointId);
        if (this.config.backend === 'typescript' && /\.[cm]?tsx?$/i.test(point.file)) {
            if (this.emitted === null)
                this.emitted = emittedScripts(this.config.root, this.config.argv[0]);
            for (const script of this.emitted) {
                const mapping = sourceMappings(this.config.root, script)
                    .find(item => item.file === point.file && item.originalLine === point.line - 1);
                if (!mapping) continue;
                const marker = await this.post('Debugger.setBreakpointByUrl', {
                    urlRegex: scriptPattern(script.file), lineNumber: mapping.line, columnNumber: mapping.column
                });
                this.breakpoints.set('mapped:' + script.file, marker.breakpointId);
            }
        }
        for (const [id, script] of this.scripts)
            await this.mapBreakpoint(point, id, script);
    }

    /* EN: Find the saved project location for frame in original or emitted sources.
     * RU: Находит позицию frame в рабочей копии исходников или результата компиляции. */
    location(frame) {
        const { scriptId, lineNumber, columnNumber } = frame.location;
        const script = this.scripts.get(scriptId);
        if (!script || !inProject(this.config.root, script.file)) return null;
        let found = null;
        for (const entry of this.maps(script)) {
            if (entry.line > lineNumber) break;
            if (entry.line === lineNumber && entry.column <= (columnNumber || 0))
                found = entry;
        }
        return found ? {file: found.file, line: found.originalLine + 1} : {file: script.file, line: lineNumber + 1};
    }

    /* EN: Print stack frames and properties of the chosen frame without evaluating expressions.
     * RU: Печатает стек и переменные выбранного кадра без вычисления выражений. */
    async inspect(frames, index) {
        for (const [n, frame] of frames.slice(0, 16).entries()) {
            const location = this.location(frame);
            if (location) {
                write(`#${n} ${location.file}:${location.line} · ${frame.functionName || '<module>'}`);
                sourceMarker(this.config.root, location);
            }
        }
        const selected = frames[index];
        if (!selected) return;
        for (const scope of selected.scopeChain.filter(scope => ['local', 'closure', 'block', 'catch'].includes(scope.type)).slice(0, 4)) {
            const objectId = scope.object.objectId;
            if (!objectId) continue;
            const properties = await this.post('Runtime.getProperties', {objectId, ownProperties: true});
            for (const property of (properties.result || []).slice(0, 20)) {
                if (!property.value) continue;
                const value = property.value.description ?? property.value.value ?? property.value.type;
                write(`${property.name} = ${String(value).slice(0, 200)}`);
            }
        }
    }

    /* EN: Advance the fixed observation plan from an inspector pause in params.
     * RU: Продолжает заданный план наблюдений из точки остановки params. */
    async paused(params) {
        if (this.done) return;
        const point = this.config.observations[this.index];
        const frames = params.callFrames || [];
        if (params.reason === 'instrumentation') {
            const id = params.data?.scriptId || frames[0]?.location.scriptId;
            const script = this.scripts.get(id);
            if (script) await this.mapBreakpoint(point, id, script);
            await this.post('Debugger.resume');
            return;
        }
        if (params.reason === 'Break on start' && !params.hitBreakpoints?.length) {
            for (const [id, script] of this.scripts)
                await this.mapBreakpoint(point, id, script);
            const first = frames[0] && this.location(frames[0]);
            if (!first || first.file !== point.file || first.line !== point.line) {
                await this.post('Debugger.resume');
                return;
            }
        }
        if (params.reason === 'exception' || params.reason === 'promiseRejection') {
            write(params.data?.description || 'Uncaught JavaScript exception');
            await this.inspect(frames, point.frame);
            this.finish(1);
            return;
        }
        if (!this.stepping && operations[point.step]) {
            this.stepping = true;
            if (point.step === 'continue' && this.index === this.config.observations.length - 1)
                this.continuing = true;
            if (point.step === 'continue' && this.index + 1 < this.config.observations.length &&
                this.config.observations[this.index + 1].file) {
                this.index++;
                this.stepping = false;
                await this.arm(this.config.observations[this.index]);
            }
            await this.post(operations[point.step]);
            if (this.continuing) this.socket.close();
            return;
        }
        if (this.stepping && !this.location(frames[0] || {location: {}})) {
            await this.post('Debugger.stepOut');
            return;
        }
        await this.inspect(frames, point.frame);
        this.stepping = false;
        while (++this.index < this.config.observations.length) {
            const next = this.config.observations[this.index];
            await this.arm(next);
            if (next.file) {
                await this.post('Debugger.resume');
                return;
            }
            if (operations[next.step]) {
                this.stepping = true;
                if (next.step === 'continue' && this.index === this.config.observations.length - 1)
                    this.continuing = true;
                await this.post(operations[next.step]);
                if (this.continuing) this.socket.close();
                return;
            }
            await this.inspect(frames, next.frame);
        }
        this.finish(0);
    }

    /* EN: Resolve status so the parent reaps its child, optionally printing message.
     * RU: Возвращает status, чтобы родитель завершил процесс, и печатает message при наличии. */
    finish(status, message) {
        if (this.done) return;
        this.done = true;
        if (message) write(message);
        this.complete(status);
    }
}

/* EN: Launch one Node child for config. Only the URL announced before the program runs is accepted.
 * RU: Запускает локальный процесс Node по config и принимает URL только до выполнения программы. */
async function run(config) {
    if (typeof WebSocket !== 'function')
        throw new Error('Node.js 22 or newer is required for JavaScript and TypeScript debugging.');
    const child = spawn(process.execPath, [...config.flags, '--inspect-brk=127.0.0.1:0', ...config.argv],
                        {stdio: ['ignore', 'pipe', 'pipe']});
    let inspector;
    let socket;
    let timer;
    let printed = 0;
    try {
        return await new Promise(resolve => {
            const output = chunk => {
                if (printed < 25000) {
                    process.stdout.write(chunk.subarray(0, 25000 - printed));
                    printed += chunk.length;
                }
            };
            child.stdout.on('data', output);
            child.once('error', error => {
                write(error.message);
                resolve(2);
            });
            child.once('exit', status => {
                if (inspector?.done) return;
                if (!status && !inspector?.continuing)
                    write('The script ended before the requested observation.');
                resolve(status || (inspector?.continuing ? 0 : 1));
            });
            let greeting = '';
            child.stderr.on('data', chunk => {
                if (socket) {
                    output(chunk);
                    if (chunk.includes('Waiting for the debugger to disconnect')) socket.close();
                    return;
                }
                greeting += chunk.toString();
                const match = greeting.match(/Debugger listening on (ws:\/\/127\.0\.0\.1:\d{1,5}\/[0-9a-f-]{36})/i);
                if (!match) {
                    if (greeting.length > 8000) {
                        write(greeting);
                        resolve(2);
                    }
                    return;
                }
                socket = new WebSocket(match[1]);
                inspector = new Inspector(config, socket, resolve);
                socket.addEventListener('open', () => inspector.start().catch(error => inspector.finish(2, error.message)));
                socket.addEventListener('error', () => inspector.finish(2, 'The local Node Inspector connection failed.'));
            });
            timer = setTimeout(() => {
                write('Node Inspector observation timed out.');
                resolve(124);
            }, config.timeout * 1000);
        });
    } finally {
        clearTimeout(timer);
        if (inspector) inspector.done = true;
        if (socket) socket.close();
        if (child.exitCode === null && child.signalCode === null) child.kill('SIGKILL');
    }
}

module.exports = {Inspector, inProject, localFile, operations, sourceMarker, write};

if (require.main === module) {
    run(JSON.parse(fs.readFileSync(process.argv[2], 'utf8'))).then(status => {
        process.exitCode = status;
    }, error => {
        write(error.message);
        process.exitCode = 2;
    });
}
