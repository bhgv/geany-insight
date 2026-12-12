/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Start a user-configured development server for one disposable project checkout.
 * RU: Запускает заданный пользователем сервер разработки для одноразовой копии проекта. */
'use strict';
const http = require('node:http');
const net = require('node:net');
const {execFileSync, spawn} = require('node:child_process');

/* EN: Get a number from an ephemeral loopback listener without binding a public address.
 * RU: Получает номер временного порта, открывая только loopback. */
async function loopbackPort() {
    const listener = http.createServer();
    await new Promise((resolve, reject) => {
        listener.once('error', reject);
        listener.listen(0, '127.0.0.1', resolve);
    });
    const port = listener.address().port;
    await new Promise(resolve => listener.close(resolve));
    return port;
}

/* EN: Wait for a loopback connection at port until deadline or child exits.
 * RU: Ждёт подключения к loopback-порту port до deadline или выхода child. */
async function ready(port, child, deadline) {
    while (Date.now() < deadline && child.exitCode === null && child.signalCode === null) {
        const replied = await new Promise(resolve => {
            const socket = net.createConnection({host: '127.0.0.1', port});
            socket.setTimeout(300);
            socket.once('connect', () => { socket.destroy(); resolve(true); });
            socket.once('timeout', () => { socket.destroy(); resolve(false); });
            socket.once('error', () => resolve(false));
        });
        if (replied) return;
        await new Promise(resolve => setTimeout(resolve, 80));
    }
    throw new Error('The development server did not answer on its assigned loopback port.');
}

/* EN: Start argv in cwd at assignedPort or a new loopback port. Apply environment and return the owned handle. ownSignals enables standalone process cleanup.
 * RU: Запускает argv в cwd на assignedPort либо новом loopback-порту. Применяет environment и возвращает управление процессом. ownSignals включает самостоятельную очистку. */
async function start(argv, cwd, timeout, environment = {}, assignedPort, ownSignals = true) {
    const port = assignedPort ?? await loopbackPort();
    const origin = 'http://127.0.0.1:' + port;
    const [program, ...args] = argv.map(value => value.replaceAll('{port}', String(port)));
    const windowsNpm = process.platform === 'win32' && /^(npm|npx)(\.cmd)?$/i.test(program);
    const child = spawn(program, args, {cwd, shell: windowsNpm,
        env: {...process.env, ...environment, HOST: '127.0.0.1', PORT: String(port), GEANY_INSIGHT_WEB_PORT: String(port)},
        stdio: ['ignore', 'pipe', 'pipe']});
    let size = 0;
    let spawnError;
    child.on('error', error => { spawnError = error; child.exitCode = 1; });
    const log = chunk => {
        if (size >= 23000) return;
        const output = chunk.subarray(0, 23000 - size);
        size += output.length;
        process.stdout.write(output);
    };
    child.stdout.on('data', log);
    child.stderr.on('data', log);

    const alive = () => child.pid && child.exitCode === null && child.signalCode === null;
    let closing;

    /* EN: Terminate the owned server and its process group, waiting briefly for a clean exit.
     * RU: Останавливает сервер и его группу процессов, недолго ожидая штатного выхода. */
    async function terminate() {
        process.removeListener('SIGTERM', onAbort);
        process.removeListener('SIGINT', onAbort);
        if (!alive()) return;
        if (process.platform === 'win32') {
            await new Promise(resolve => {
                const killer = spawn('taskkill', ['/pid', String(child.pid), '/t', '/f'], {stdio: 'ignore'});
                killer.once('error', () => { child.kill(); resolve(); });
                killer.once('exit', resolve);
            });
        } else {
            const descendants = new Set([child.pid]);
            try {
                const rows = execFileSync('ps', ['-e', '-o', 'pid=,ppid='], {encoding: 'utf8', timeout: 500})
                    .trim().split('\n').map(line => line.trim().split(/\s+/).map(Number));
                for (let count = 0; count <= rows.length;) {
                    count = descendants.size;
                    for (const [pid, parent] of rows)
                        if (descendants.has(parent)) descendants.add(pid);
                    if (count === descendants.size) break;
                }
            } catch {
                // The editor's own process group still covers all children during cancellation.
            }
            for (const pid of [...descendants].reverse()) {
                try { process.kill(pid, 'SIGKILL'); } catch { /* Already exited. */ }
            }

        }
        if (alive()) await new Promise(resolve => {
            const timer = setTimeout(finished, 2000);
            child.once('exit', finished);

            /* EN: Unsubscribe when the child exits or the bounded stop wait expires.
             * RU: Удаляет обработчик после выхода процесса или окончания ожидания. */
            function finished() {
                clearTimeout(timer);
                child.off('exit', finished);
                resolve();
            }
        });
        if (alive()) throw new Error('The owned development server did not stop.');
    }

    /* EN: Make simultaneous explicit or cancellation cleanup share one termination.
     * RU: Объединяет явное завершение и отмену в одну остановку процесса. */
    function close() {
        closing ??= terminate();
        return closing;
    }

    /* EN: Clean up a detached server on cancellation. RU: Завершает отдельный сервер при отмене. */
    function onAbort() {
        close().then(() => process.exit(130), () => process.exit(130));
    }

    if (ownSignals) {
        process.once('SIGTERM', onAbort);
        process.once('SIGINT', onAbort);
    }
    try {
        await ready(port, child, Date.now() + timeout * 1000);
        return {origin, port, alive, close};
    } catch (error) {
        await close();
        throw spawnError || error;
    }
}

module.exports = {start, loopbackPort};
