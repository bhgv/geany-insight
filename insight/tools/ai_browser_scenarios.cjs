/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Record and replay bounded local form interactions through Chromium's private protocol.
 * RU: Записывает и повторяет ограниченные действия с формами через закрытый протокол Chromium. */
'use strict';
const fs = require('node:fs');
const {performance} = require('node:perf_hooks');
const {assertContracts, collectCoverage, validateContracts} = require('./ai_browser_contracts.cjs');

const MAX_ACTIONS = 60;
const WORLD = 'GeanyScenarioRecorder';
const BINDING = '__geanyScenarioAction';

/* EN: Validate a versioned plan parsed from user data before launching a page. Return its cases.
 * RU: Проверяет разобранный план пользователя перед запуском страницы. Возвращает сценарии. */
function casesOf(plan) {
    if (!plan || plan.version !== 1 || !Array.isArray(plan.cases) || plan.cases.length < 1 || plan.cases.length > 8)
        throw new Error('Expected a version 1 browser suite with one to eight cases.');
    const seen = new Set();
    for (const item of plan.cases) {
        if (!item || typeof item.name !== 'string' || !item.name.trim() || item.name.length > 100 ||
            /[\u0000-\u001f]/.test(item.name) || seen.has(item.name) ||
            !Array.isArray(item.steps) || !item.steps.length || item.steps.length > MAX_ACTIONS)
            throw new Error('Each browser case needs a unique name and one to sixty actions.');
        seen.add(item.name);
        if (item.repeat !== undefined && (!Number.isInteger(item.repeat) || item.repeat < 1 || item.repeat > 5))
            throw new Error('Browser case repeat must be between 1 and 5.');
        for (const step of item.steps) checkStep(step);
        validateContracts(item);
    }
    return plan.cases;
}

/* EN: Reject unsupported actions and cap selector and text values in step.
 * RU: Отклоняет неподдерживаемые действия и ограничивает селектор и текст из step. */
function checkStep(step) {
    if (!step || !['click', 'double-click', 'fill', 'press', 'double-press', 'text', 'select'].includes(step.action) ||
        typeof step.selector !== 'string' || !step.selector || step.selector.length > 700 ||
        (['fill', 'text', 'select'].includes(step.action) && (typeof step.value !== 'string' || step.value.length > 1000)))
        throw new Error('Invalid browser action, selector or value.');
}

/* EN: Install the recorder in the isolated page world at origin. Only top-frame trusted actions are captured.
 * RU: Включает запись в изолированном контексте origin. Учитывает доверенные события основной страницы. */
function recorder(origin) {
    if (location.origin !== origin || window !== top) return;
    const send = item => globalThis.__geanyScenarioAction(JSON.stringify(item));
    const inputTypes = new Set(['text', 'search', 'email', 'tel', 'number', 'url']);
    const sensitive = /password|one-time-code|credit-card|cc-|webauthn/i;
    const registered = new WeakMap();

    /* EN: Make a unique selector for element or use its structural position.
     * RU: Строит уникальный селектор element по атрибуту или положению. */
    function selector(element) {
        if (element.id && document.querySelectorAll('#' + CSS.escape(element.id)).length === 1)
            return '#' + CSS.escape(element.id);
        const test = element.getAttribute('data-testid');
        if (test) {
            const value = '[data-testid="' + CSS.escape(test) + '"]';
            if (document.querySelectorAll(value).length === 1) return value;
        }
        const parents = [];
        for (let node = element; node && parents.length < 25; node = node.parentElement) {
            let index = 1;
            for (let sibling = node.previousElementSibling; sibling; sibling = sibling.previousElementSibling)
                index++;
            parents.unshift(node.localName + ':nth-child(' + index + ')');
        }
        return parents.join(' > ');
    }

    /* EN: Record a supported user-edited field, excluding passwords and explicit secret controls.
     * RU: Записывает изменённое пользователем поле без паролей и помеченных секретных полей. */
    function captureField(element) {
        if (!element.matches('input, textarea, select') ||
            element.matches('[data-insight-private], input[type=password], input[type=hidden]') ||
            sensitive.test(element.getAttribute('autocomplete') || '')) return;
        if (element instanceof HTMLInputElement && !inputTypes.has(element.type)) return;
        if (registered.get(element) === element.value) return;
        registered.set(element, element.value);
        send({action: element instanceof HTMLSelectElement ? 'select' : 'fill',
              selector: selector(element), value: element.value.slice(0, 1000)});
    }

    window.addEventListener('change', event => {
        if (event.isTrusted && event.target instanceof Element) captureField(event.target);
    }, true);
    window.addEventListener('click', event => {
        if (!event.isTrusted || !(event.target instanceof Element)) return;
        const element = event.target.closest('button, a, [role=button], input[type=button], input[type=submit], input[type=checkbox], input[type=radio]');
        if (element) send({action: 'click', selector: selector(element)});
    }, true);
    window.addEventListener('keydown', event => {
        if (event.isTrusted && event.key === 'Enter' && event.target instanceof Element && event.target.matches('input')) {
            captureField(event.target);
            send({action: 'press', selector: selector(event.target)});
        }
    }, true);
    window.addEventListener('DOMContentLoaded', () => {
        const host = document.createElement('div');
        const panel = host.attachShadow({mode: 'closed'});
        const stop = document.createElement('button');
        stop.textContent = 'Geany · Finish recording';
        stop.style.cssText = 'position:fixed;bottom:10px;right:10px;z-index:2147483647;padding:12px;background:#225584;color:white';
        stop.addEventListener('click', event => {
            if (event.isTrusted) {
                if (document.activeElement && document.activeElement !== host) captureField(document.activeElement);
                send({finish: true});
            }
        });
        panel.append(stop);
        document.body.append(host);
    }, {once: true});
}

/* EN: Register the recorder and return a handler for its private binding events.
 * RU: Регистрирует запись и возвращает обработчик событий её закрытого канала. */
async function installRecorder(browser, destination) {
    const actions = [];
    await browser.post('Runtime.addBinding', {name: BINDING, executionContextName: WORLD});
    await browser.post('Page.addScriptToEvaluateOnNewDocument', {
        worldName: WORLD, source: '(' + recorder.toString() + ')(' + JSON.stringify(browser.origin) + ')'
    });
    return params => {
        if (params.name !== BINDING) return;
        const item = JSON.parse(params.payload);
        if (item.finish) {
            if (!actions.length) {
                browser.finish(1, 'No browser actions were recorded.');
                return;
            }
            const result = JSON.stringify({version: 1, cases: [{name: 'Recorded form', steps: actions}]}, null, 2);
            if (Buffer.byteLength(result) > 32768) {
                browser.finish(2, 'The recording exceeds 32 KiB. Record a shorter case.');
                return;
            }
            const temp = destination + '.' + process.pid + '.tmp';
            try {
                fs.writeFileSync(temp, result + '\n', {mode: 0o600, flag: 'wx'});
                fs.renameSync(temp, destination);
            } finally {
                fs.rmSync(temp, {force: true});
            }
            browser.finish(0, 'Browser scenario recorded.');
            return;
        }
        if (actions.length >= MAX_ACTIONS) {
            browser.finish(2, 'Recording reached the limit of sixty actions.');
            return;
        }
        checkStep(item);
        actions.push(item);
    };
}

/* EN: Perform step on the current document at origin or report retryable unavailability.
 * RU: Выполняет step в текущем документе origin или сообщает о временной недоступности. */
function pageStep(step, origin) {
    if (location.origin !== origin || document.readyState === 'loading') return false;
    const element = document.querySelector(step.selector);
    if (!element || element.disabled) return false;
    if (step.action === 'text') return element.textContent.includes(step.value);
    if (step.action === 'click' || step.action === 'double-click') {
        element.click();
        if (step.action === 'double-click') element.click();
    } else if (step.action === 'press' || step.action === 'double-press') {
        if (!element.form || !element.form.requestSubmit) return false;
        element.form.requestSubmit();
        if (step.action === 'double-press') element.form.requestSubmit();
    } else {
        const prototype = step.action === 'select' ? HTMLSelectElement.prototype :
            element instanceof HTMLTextAreaElement ? HTMLTextAreaElement.prototype : HTMLInputElement.prototype;
        if (!prototype.isPrototypeOf(element) || element.matches('[data-insight-private], input[type=password]'))
            return false;
        Object.getOwnPropertyDescriptor(prototype, 'value').set.call(element, step.value);
        element.dispatchEvent(new Event('input', {bubbles: true}));
        element.dispatchEvent(new Event('change', {bubbles: true}));
    }
    return true;
}

/* EN: Play one case in browser in order, waiting for dynamic selectors and measuring only the action phase.
 * RU: Выполняет сценарий browser по шагам и измеряет время действий без запуска браузера. */
async function replay(browser, item) {
    const start = performance.now();
    const pause = ms => new Promise(resolve => setTimeout(resolve, ms));
    for (const [index, step] of item.steps.entries()) {
        browser.writeAction(index + 1, step);
        const expression = '(' + pageStep.toString() + ')(' + JSON.stringify(step) + ',' +
            JSON.stringify(browser.origin) + ')';
        const deadline = performance.now() + 3000;
        let done = false;
        while (!browser.done && !browser.errorSeen && performance.now() < deadline) {
            try {
                const result = await browser.post('Runtime.evaluate', {expression, returnByValue: true});
                if (result.result?.value === true) {
                    done = true;
                    break;
                }
            } catch {
                // A form can navigate while Chromium is briefly replacing the execution context.
            }
            await pause(40);
        }
        if (!done || browser.done || browser.errorSeen) {
            const failure = browser.scenarioError || JSON.stringify([step.action, step.selector]);
            if (!browser.done) await collectCoverage(browser);
            browser.caseResult(1, performance.now() - start, 'Browser action failed at step ' + (index + 1) + '.', failure);
            return;
        }
    }
    const elapsed = Math.max(1, performance.now() - start);
    await pause(browser.config.settle);
    if (browser.done) return;
    const assertion = browser.errorSeen ? '' : await assertContracts(browser, item);
    await collectCoverage(browser);
    const failure = browser.scenarioError || assertion || (browser.waiting ? 'Pending observation' : '');
    browser.caseResult(failure ? 1 : 0, elapsed, assertion || undefined, failure);
}

module.exports = {casesOf, checkStep, installRecorder, pageStep, replay};
