/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Drive trusted events through a real Chromium session and verify its recorded plan.
 * RU: Подаёт доверенные события настоящему Chromium и проверяет записанный план. */
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {spawn} = require('node:child_process');
const {Browser, listen} = require('../tools/ai_browser_observe.cjs');

/* EN: Click viewport coordinates x/y using native debugger input events in browser.
 * RU: Нажимает координаты x/y доверенными событиями ввода в browser. */
async function click(browser, x, y) {
    await browser.post('Input.dispatchMouseEvent', {type: 'mousePressed', x, y, button: 'left', clickCount: 1});
    await browser.post('Input.dispatchMouseEvent', {type: 'mouseReleased', x, y, button: 'left', clickCount: 1});
}

/* EN: Obtain an element center from selector in browser's document, failing for a missing element.
 * RU: Возвращает центр элемента selector в документе browser. Отсутствие элемента считается ошибкой. */
async function center(browser, selector) {
    const query = JSON.stringify(selector);
    const expression = `(() => {
        const rect = document.querySelector(${query}).getBoundingClientRect();
        return [rect.x + rect.width / 2, rect.y + rect.height / 2];
    })()`;
    const result = await browser.post('Runtime.evaluate', {expression, returnByValue: true});
    return result.result.value;
}

/* EN: Set up a real page under an owned ephemeral browser and assert recorded order and secret filtering.
 * RU: Запускает страницу во временном браузере и проверяет порядок и пропуск секретного поля. */
async function main() {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'geany-recorder-fixture-'));
    const output = path.join(root, 'scenario.json');
    const entry = path.join(root, 'index.html');
    fs.writeFileSync(entry, '<!doctype html><title>Fixture</title><form onsubmit="event.preventDefault()">' +
        '<input id="name"><input id="secret" type="password"><button id="submit">Submit</button></form>');
    const server = await listen(root);
    const origin = 'http://127.0.0.1:' + server.address().port;
    const mode = process.env.GEANY_BROWSER_RECORD_HEADFUL ? '--no-startup-window' : '--headless';
    const child = spawn(process.env.GEANY_INSIGHT_CHROMIUM, [mode, '--disable-gpu', '--remote-debugging-pipe',
        '--user-data-dir=' + path.join(root, 'profile')], {stdio: ['ignore', 'ignore', 'inherit', 'pipe', 'pipe']});
    const config = {root, entry, record: output, observations: [], logBudget: {remaining: 15000}};
    const state = {};
    const completed = new Promise(resolve => {
        state.browser = new Browser(config, child, origin, root, resolve);
    });
    try {
        const browser = state.browser;
        await browser.start();
        const ready = await browser.post('Runtime.evaluate', {
            expression: 'new Promise(resolve => document.readyState === "loading" ? ' +
                'window.addEventListener("DOMContentLoaded", () => resolve(true), {once:true}) : resolve(true))',
            awaitPromise: true
        });
        assert.ok(ready);
        await click(browser, ...await center(browser, '#name'));
        await browser.post('Input.insertText', {text: 'Ada'});
        await click(browser, ...await center(browser, '#secret'));
        await browser.post('Input.insertText', {text: 'excluded value'});
        await click(browser, ...await center(browser, '#submit'));
        const bounds = await browser.post('Runtime.evaluate', {
            expression: '[innerWidth, innerHeight]', returnByValue: true
        });
        await click(browser, bounds.result.value[0] - 100, bounds.result.value[1] - 29);
        assert.equal(await completed, 0);
        const plan = JSON.parse(fs.readFileSync(output, 'utf8'));
        assert.deepEqual(plan.cases[0].steps, [
            {action: 'fill', selector: '#name', value: 'Ada'},
            {action: 'click', selector: '#submit'}
        ]);
    } finally {
        child.kill('SIGKILL');
        await new Promise(resolve => child.once('close', resolve));
        server.closeAllConnections();
        server.close();
        fs.rmSync(root, {force: true, recursive: true});
    }
}

main().catch(error => {
    process.stderr.write(error.stack + '\n');
    process.exitCode = 1;
});
