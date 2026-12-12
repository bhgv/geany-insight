/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Save a standalone replay by deleting steps while preserving the same failed race invariant.
 * RU: Сохраняет отдельный сценарий, убирая шаги при сохранении нарушения того же инварианта гонки. */
'use strict';
const fs = require('node:fs');

/* EN: Return an event collector for invariant failures and actual pause/resume actions in item.
 * RU: Возвращает сборщик нарушений инварианта и подтверждённых пауз и возобновлений для item. */
function evidence(item) {
    const phase = item.delivery.race.invariant === 'after' ? 'after' : 'delivery:' + item.delivery.race.invariant;
    const expected = item.steps.filter(step => step.action === 'hold-worker' || step.action === 'resume-worker')
        .map(step => (step.action === 'hold-worker' ? 'held ' : 'resumed ') + step.worker);
    const state = {signature: new Set(), gates: new Set(), expected};
    const assertions = new Map();
    state.emit = (kind, _request, outcome, _source, _line, detail) => {
        if (kind === 'RACE' && (outcome === 'held' || outcome === 'resumed')) state.gates.add(outcome + ' ' + detail.split(' · ')[0]);
        if ((kind === 'API' || kind === 'DATABASE') && detail.startsWith(phase + ' ')) {
            const position = (assertions.get(kind) ?? 0) + 1;
            assertions.set(kind, position);
            if (outcome === 'fail') state.signature.add(kind + ' ' + position + ' ' + detail.split(' · ')[0]);
        }
    };
    return state;
}

/* EN: Use a stable textual key for the observed failure and synchronization boundaries in state.
 * RU: Возвращает стабильный ключ нарушения и подтверждённых границ синхронизации state. */
function signature(state) {
    return state.signature.size && state.expected.every(gate => state.gates.has(gate)) ?
        JSON.stringify([[...state.signature].sort(), [...state.gates].sort()]) : '';
}

/* EN: Protect scheduling actions and checkpoints; tab actions can be tested for deletion.
 * RU: Сохраняет планирование и контрольные проверки, разрешая проверять удаление действий вкладок. */
function optional(step) {
    const entries = step.parallel ?? [step];
    return entries.every(entry => entry.tab && entry.action !== 'reload');
}

/* EN: Reduce one failing case with bounded fresh replays and emit a portable plan with reduction disabled.
 * RU: Сокращает один сбойный сценарий ограниченным числом чистых повторов и сохраняет план без автосокращения. */
async function reduceRace(config, item, original, limit, deadline, replay) {
    let retained = [...item.steps];
    const target = signature(original);
    let tries = 0;
    let width = Math.max(1, Math.ceil(retained.filter(optional).length / 2));
    while (target && tries < limit && Date.now() + 1200 < deadline && width >= 1) {
        const candidates = retained.filter(optional);
        let removed = false;
        for (let offset = 0; offset < candidates.length && tries < limit && Date.now() + 1200 < deadline; offset += width) {
            const dropped = new Set(candidates.slice(offset, offset + width));
            const remaining = retained.filter(entry => !dropped.has(entry));
            const next = {...item, steps: remaining, repeat: 1};
            const observed = evidence(next);
            tries++;
            const status = await replay(next, observed.emit);
            if (status === 1 && signature(observed) === target) {
                retained = remaining;
                removed = true;
                break;
            }
        }
        if (!removed) {
            if (width === 1) break;
            width = Math.floor(width / 2);
        }
    }
    const {raceReduction: _enabled, ...experiment} = config.plan.experiment;
    const plan = JSON.stringify({version: 1, experiment, cases: [{...item, repeat: 1, steps: retained}]}, null, 2) + '\n';
    const bytes = Buffer.from(plan);
    if (bytes.length > 32768) throw new Error('Reduced race plan exceeds the scenario size limit.');
    if (config.reducedScenario) fs.writeFileSync(config.reducedScenario, bytes, {flag: 'wx', mode: 0o600});
    return {encoded: bytes.toString('base64'), tries, initial: item.steps.length, remaining: retained.length};
}

module.exports = {evidence, signature, reduceRace};
