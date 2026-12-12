/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Typed browser assertions and bounded execution evidence for local experiment cases.
 * RU: Типизированные проверки браузера и ограниченные данные исполнения локальных сценариев. */
'use strict';
const path = require('node:path');

/* EN: Accept only exact same-origin absolute paths without URL escapes or query strings.
 * RU: Разрешает только точные абсолютные пути того же источника без экранирования и строки запроса. */
function localPath(value) {
    return typeof value === 'string' && /^\/(?!\/)[A-Za-z0-9._~/-]{0,299}$/.test(value) &&
        !value.split('/').some(part => part === '.' || part === '..');
}

/* EN: Validate item assertions, allowed error responses and network delay before starting Chromium.
 * RU: Проверяет условия item, допустимые ответы с ошибкой и задержку до запуска Chromium. */
function validateContracts(item) {
    if (item.latency !== undefined && (!Number.isInteger(item.latency) || item.latency < 0 || item.latency > 1500))
        throw new Error('Browser latency must be between 0 and 1500 milliseconds.');
    const allowed = item.allowHttp ?? [];
    if (!Array.isArray(allowed) || allowed.length > 10 || allowed.some(entry =>
        !entry || !localPath(entry.path) || !Number.isInteger(entry.status) || entry.status < 400 || entry.status > 599))
        throw new Error('Expected HTTP errors require exact local paths and status codes.');
    const checks = item.checks ?? [];
    if (!Array.isArray(checks) || checks.length > 20) throw new Error('Use up to twenty browser assertions.');
    for (const check of checks) {
        if (!check || !['element-count', 'field-value', 'request-count'].includes(check.kind))
            throw new Error('Unknown browser assertion.');
        if (check.kind === 'request-count') {
            if (!localPath(check.path) || !/^(?:GET|HEAD|POST|PUT|PATCH|DELETE|OPTIONS)$/.test(check.method))
                throw new Error('Request count requires an exact local path and HTTP method.');
        } else if (typeof check.selector !== 'string' || !check.selector || check.selector.length > 700) {
            throw new Error('Browser assertion needs a selector.');
        }
        if (check.kind === 'field-value' ? typeof check.value !== 'string' || check.value.length > 1000 :
            !Number.isInteger(check.count) || check.count < 0 || check.count > 1000)
            throw new Error('Invalid expected browser assertion value.');
    }
}

/* EN: Read a DOM assertion from the isolated case page without exposing field values in logs.
 * RU: Проверяет DOM в странице сценария и исключает значения полей из журнала. */
function pageAssertion(check, origin) {
    if (location.origin !== origin) return false;
    if (check.kind === 'element-count') return document.querySelectorAll(check.selector).length;
    const element = document.querySelector(check.selector);
    return !!element && element.matches('input, textarea, select') &&
        !element.matches('[data-insight-private], input[type=password], input[type=hidden]') &&
        element.value === check.value;
}

/* EN: Perform item's final assertions against browser and return the first failed condition, if any.
 * RU: Выполняет конечные условия item в browser и возвращает первую невыполненную проверку. */
async function assertContracts(browser, item) {
    for (const check of item.checks ?? []) {
        let actual;
        let expected = check.kind === 'field-value' ? true : check.count;
        if (check.kind === 'request-count') {
            actual = browser.caseRequests.get(check.method + ' ' + check.path) ?? 0;
        } else {
            const expression = '(' + pageAssertion.toString() + ')(' + JSON.stringify(check) + ',' +
                JSON.stringify(browser.origin) + ')';
            const result = await browser.post('Runtime.evaluate', {expression, returnByValue: true});
            actual = result.result?.value;
        }
        if (actual !== expected) {
            const target = check.path ? check.method + ' ' + check.path : check.selector;
            return check.kind + ' · ' + target + (typeof actual === 'number' ? ` · expected ${expected}, observed ${actual}` : '');
        }
    }
    return '';
}

/* EN: Observe a same-origin request with the exact method and pathname expected by the case.
 * RU: Учитывает запрос того же источника с точным методом и путём из сценария. */
function countRequest(browser, request) {
    const url = new URL(request.url);
    if (url.origin !== browser.origin) return;
    const key = request.method + ' ' + url.pathname;
    if (browser.caseRequests.has(key)) browser.caseRequests.set(key, browser.caseRequests.get(key) + 1);
}

/* EN: Return whether the case explicitly expects response at the same origin and exact path/status.
 * RU: Проверяет, ожидает ли сценарий response того же источника с точным путём и кодом. */
function expectedError(browser, response) {
    const url = new URL(response.url);
    return url.origin === browser.origin && (browser.config.case?.allowHttp ?? []).some(entry =>
        entry.path === url.pathname && entry.status === response.status);
}

/* EN: Map an executed function entry's UTF-16 offset in source to generated line and column.
 * RU: Переводит позицию UTF-16 исполняемой функции из source в строку и столбец. */
function offsetLocation(source, offset) {
    const lines = source.slice(0, offset).split(/\r\n|\r|\n/);
    return {lineNumber: lines.length - 1, columnNumber: lines[lines.length - 1].length};
}

/* EN: Collect bounded positive function-entry evidence from browser, using its source maps when available.
 * RU: Собирает ограниченные сведения о выполненных функциях browser с учётом карт исходников. */
async function collectCoverage(browser) {
    if (!browser.config.coverage) return;
    const {result} = await browser.post('Profiler.takePreciseCoverage');
    const budget = browser.config.coverageBudget;
    const label = browser.config.case?.name ?? 'Page load';
    for (const script of result) {
        if (budget.remaining <= 0) break;
        if (!browser.scripts.has(script.scriptId)) continue;
        const functions = script.functions.filter(fun => fun.functionName && fun.ranges[0]?.count > 0);
        if (!functions.length) continue;
        const {scriptSource} = await browser.post('Debugger.getScriptSource', {scriptId: script.scriptId});
        if (!scriptSource || scriptSource.length > 2 * 1024 * 1024) continue;
        for (const fun of functions) {
            if (budget.remaining <= 0) break;
            const point = offsetLocation(scriptSource, fun.ranges[0].startOffset);
            const location = browser.location({location: {scriptId: script.scriptId, ...point}});
            if (!location) continue;
            const relative = path.relative(browser.config.root, location.file).split(path.sep).join('/');
            if (!relative || /[\t\r\n]/.test(relative)) continue;
            const name = fun.functionName.replace(/[\t\r\n]/g, ' ').slice(0, 100);
            process.stdout.write(`BROWSER-COVERAGE\t${label}\t${relative}\t${location.line}\t${name}\n`);
            budget.remaining--;
        }
    }
}

module.exports = {assertContracts, collectCoverage, countRequest, expectedError, validateContracts};
