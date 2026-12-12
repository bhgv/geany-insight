/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Drive several real tabs in one isolated Chromium context and capture request correlation IDs.
 * RU: Управляет вкладками в одном изолированном контексте Chromium и собирает идентификаторы запросов. */
'use strict';
const {performance} = require('node:perf_hooks');
const {randomUUID} = require('node:crypto');
const {pageStep} = require('./ai_browser_scenarios.cjs');
const {setTimeout: pause} = require('node:timers/promises');

/* EN: Probe one selector before a one-shot interaction. origin prevents evaluating a foreign page.
 * RU: Проверяет селектор перед однократным действием и исключает работу со страницей вне origin. */
function readyForAction(selector, origin) {
    if (location.origin !== origin || document.readyState === 'loading') return false;
    const element = document.querySelector(selector);
    return !!element && !element.disabled;
}

/* EN: Return a bounded, safe correlation identifier used by the local service, or an empty string.
 * RU: Возвращает допустимый идентификатор запроса локального сервиса либо пустую строку. */
function requestId(value) {
    return typeof value === 'string' && /^[A-Za-z0-9._:-]{1,100}$/.test(value) ? value : '';
}

/* EN: Read a case-insensitive request or response correlation header and validate it.
 * RU: Читает заголовок запроса или ответа без учёта регистра и проверяет его значение. */
function correlation(headers, name) {
    for (const [key, value] of Object.entries(headers ?? {})) {
        if (key.toLowerCase() === name) return requestId(value);
    }
    return '';
}

class Journey {
    /* EN: Prepare browser's session map and this run's report context, local URL and HTTP observations.
     * RU: Готовит карту сеансов browser, контекст отчёта, локальный URL и наблюдения HTTP. */
    constructor(browser, context) {
        this.browser = browser;
        this.context = context;
        this.sessions = new Map();
        this.tabs = new Map();
        this.requests = new Map();
        this.issued = new Map();
        this.count = 0;
        this.error = '';
    }

    /* EN: Send a CDP method to tab, or to the browser target when tab is omitted.
     * RU: Посылает method CDP во вкладку tab либо самому браузеру, если tab отсутствует. */
    post(method, values, tab) {
        return this.browser.post(method, values, tab?.session);
    }

    /* EN: Observe same-origin HTTP events for a tab, retaining at most 60 requests per case.
     * RU: Собирает события HTTP того же источника для tab, до 60 запросов на сценарий. */
    network(method, params, tab) {
        const key = tab.name + ':' + params.requestId;
        const request = this.requests.get(key);
        if (method === 'Network.requestWillBeSent' && this.requests.size < 60) {
            const url = new URL(params.request.url);
            if (url.origin !== this.browser.origin || !this.context.paths.has(url.pathname)) return;
            const request = {tab: tab.name, action: tab.action, method: params.request.method, route: url.pathname,
                id: this.issued.get(key) || correlation(params.request.headers, this.context.header), status: 'pending', at: Date.now()};
            this.requests.set(key, request);
        } else if (method === 'Network.responseReceived') {
            const response = params.response;
            const url = new URL(response.url);
            if (url.origin !== this.browser.origin) return;
            if (request && request.route === url.pathname) {
                request.id = correlation(response.headers, this.context.header) || request.id;
                request.status = response.status;
            }
            const allowed = this.context.item.allowHttp ?? [];
            if (response.status >= 400 && ['Document', 'Script', 'Stylesheet', 'Fetch', 'XHR'].includes(params.type) &&
                !allowed.some(item => item.path === url.pathname && item.status === response.status))
                this.error ||= `${tab.name} · HTTP ${response.status} · ${url.pathname}`;
        } else if (method === 'Network.loadingFailed' && request && request.status === 'pending') {
            request.status = params.canceled ? 'cancelled' : 'failed';
        }
    }

    /* EN: Assign same-origin traced requests an ID even if the tab reloads before a response arrives.
     * RU: Назначает ID отслеживаемому локальному запросу, даже если вкладка перезагрузится до ответа. */
    async stamp(params, tab) {
        const address = new URL(params.request.url);
        const values = {requestId: params.requestId};
        if (address.origin === this.browser.origin && this.context.paths.has(address.pathname)) {
            const previous = correlation(params.request.headers, this.context.header);
            const id = previous || randomUUID();
            if (params.networkId && this.issued.size < 60) {
                const key = tab.name + ':' + params.networkId;
                this.issued.set(key, id);
                const request = this.requests.get(key);
                if (request) request.id = id;
            }
            const fault = this.context.service?.stamp(address.pathname, params.request.method, id);
            if (!previous || fault) {
                const replaced = new Set([this.context.header, ...(fault ? [fault.name] : [])]);
                values.headers = Object.entries(params.request.headers ?? {})
                    .filter(([name]) => !replaced.has(name.toLowerCase()))
                    .map(([name, value]) => ({name, value: String(value)}));
                values.headers.push({name: this.context.header, value: id});
                if (fault) values.headers.push(fault);
            }
        }
        await this.post('Fetch.continueRequest', values, tab);
    }

    /* EN: Route page events by session, with first-error evidence and origin checks on network logs.
     * RU: Разводит события по сеансам, запоминает первую ошибку и проверяет источник событий сети. */
    event(method, params, session) {
        const tab = this.sessions.get(session);
        if (!tab) return;
        if (method === 'Page.loadEventFired') tab.loaded++;
        else if (method === 'Fetch.requestPaused')
            this.stamp(params, tab).catch(error => this.browser.finish(2, error.message));
        else if (method.startsWith('Network.')) this.network(method, params, tab);
        else if (method === 'Runtime.exceptionThrown') {
            const message = (params.exceptionDetails.exception?.description || params.exceptionDetails.text).split('\n', 1)[0];
            this.error ||= `${tab.name} · ${message.slice(0, 300)}`;
        }
    }

    /* EN: Wait for an observable predicate until the tab action's bounded deadline.
     * RU: Ждёт наблюдаемого predicate до заданного предельного времени действия. */
    async until(predicate, timeout) {
        const deadline = performance.now() + timeout;
        while (!this.browser.done && performance.now() < deadline) {
            if (await predicate()) return true;
            await pause(30);
        }
        return false;
    }

    /* EN: Open named tab in the default browser context and wait for its initial local route.
     * RU: Открывает вкладку name в общем контексте браузера и ждёт локальную страницу. */
    async open(name) {
        const {targetId} = await this.post('Target.createTarget', {url: 'about:blank'});
        const {sessionId} = await this.post('Target.attachToTarget', {targetId, flatten: true});
        const tab = {name, session: sessionId, loaded: 0, action: 'open'};
        this.tabs.set(name, tab);
        this.sessions.set(sessionId, tab);
        await this.post('Network.enable', {}, tab);
        if (this.context.paths.size) {
            const patterns = [...this.context.paths].map(route =>
                ({urlPattern: this.browser.origin + route + '*', requestStage: 'Request'}));
            await this.post('Fetch.enable', {patterns}, tab);
        }
        await this.post('Runtime.enable', {}, tab);
        await this.post('Page.enable', {}, tab);
        const previous = tab.loaded;
        const result = await this.post('Page.navigate', {url: this.browser.origin + this.browser.config.route}, tab);
        if (result.errorText || !await this.until(() => tab.loaded > previous, 5000))
            throw new Error('Could not open tab ' + name);
    }

    /* EN: Evaluate a fixed local function with typed args on tab. Return its primitive result.
     * RU: Выполняет фиксированную локальную функцию с типизированными args во вкладке tab. */
    async evaluate(tab, fn, args) {
        const expression = '(' + fn.toString() + ')(...' + JSON.stringify(args) + ')';
        const result = await this.post('Runtime.evaluate', {expression, returnByValue: true}, tab);
        if (result.exceptionDetails) throw new Error('A browser selector or action failed in tab ' + tab.name);
        return result.result?.value;
    }

    /* EN: Execute entry once on its tab after probing readiness. Text and reload can wait for completion.
     * RU: Выполняет entry один раз после проверки готовности вкладки. Для текста и перезагрузки ждёт результат. */
    async step(entry, position) {
        const tab = this.tabs.get(entry.tab);
        const timeout = entry.timeoutMs ?? 3000;
        tab.action = `${position} ${entry.action}`;
        const started = Date.now();
        let ok;
        if (entry.action === 'pause') {
            await pause(entry.milliseconds);
            ok = !this.browser.done;
        } else if (entry.action === 'reload') {
            const previous = tab.loaded;
            await this.post('Page.reload', {}, tab);
            ok = await this.until(() => tab.loaded > previous, timeout);
        } else if (entry.action === 'text') {
            ok = await this.until(() => this.evaluate(tab, pageStep, [entry, this.browser.origin]), timeout);
        } else {
            const ready = await this.until(() => this.evaluate(tab, readyForAction, [entry.selector, this.browser.origin]), timeout);
            ok = ready && await this.evaluate(tab, pageStep, [entry, this.browser.origin]);
        }
        this.context.emit('ACTION', '', ok ? 'pass' : 'fail', '', 0, `${tab.name} · ${tab.action}`, started);
        return ok;
    }

    /* EN: Flush browser request events into the run report with resolved server correlation IDs.
     * RU: Записывает сетевые события браузера с найденными серверными идентификаторами в отчёт. */
    finishRequests() {
        for (const entry of this.requests.values()) {
            this.context.emit('BROWSER', entry.id, entry.status === 'pending' ? 'no response' : entry.status, '', 0,
                `${entry.tab} · ${entry.action} · ${entry.method} ${entry.route}`, entry.at);
        }
    }

    /* EN: In one browser context, replay steps and dispatch distinct-tab groups together.
     * RU: Выполняет действия в одном контексте и одновременно запускает группы разных вкладок. */
    async run() {
        const start = performance.now();
        let failed = false;
        for (const name of this.context.item.tabs) await this.open(name);
        for (const entry of this.context.item.steps) {
            if (this.browser.done || this.error) break;
            const position = ++this.count;
            if (this.context.isDeliveryAction?.(entry.action)) {
                if (!await this.context.deliveryStep(entry)) {
                    failed = true;
                    break;
                }
                continue;
            }
            if (entry.action === 'restart-at-fault') {
                const stopped = await this.context.service.interrupt(entry.timeoutMs ?? 5000);
                if (!stopped || !await this.context.recovered()) {
                    failed = true;
                    break;
                }
                continue;
            }
            const list = entry.parallel ?? [entry];
            const outcomes = await Promise.all(list.map(step => this.step(step, position)));
            if (outcomes.some(ok => !ok)) {
                failed = true;
                break;
            }
        }
        if (!this.browser.done) await pause(this.browser.config.settle);
        if (!this.browser.done) {
            this.browser.caseTime = Math.max(1, Math.round(performance.now() - start));
            if (this.error) this.context.emit('BROWSER', '', 'fail', '', 0, this.error);
            this.browser.finish(failed || this.error ? 1 : 0);
        }
    }
}

module.exports = {Journey, requestId};
