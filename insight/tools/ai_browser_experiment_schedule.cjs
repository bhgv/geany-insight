/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Enumerate bounded delivery schedules from ordered groups and explicit dependencies.
 * RU: Перебирает ограниченное число сценариев доставки из групп и явных зависимостей. */
'use strict';

const NAME = /^[a-z][a-z0-9-]{0,23}$/;

/* EN: Return up to budget deterministic linear orders of spec.groups; reject invalid or cyclic dependencies.
 * RU: Возвращает до budget порядков групп spec.groups. Отклоняет неверные и циклические зависимости. */
function generatedOrders(spec) {
    const {groups, budget = 6} = spec ?? {};
    if (!Array.isArray(groups) || groups.length < 2 || groups.length > 10 ||
        !Number.isInteger(budget) || budget < 1 || budget > 6)
        throw new Error('Declare two to ten race groups and a schedule budget of one to six.');
    const ids = new Set();
    for (const group of groups) {
        if (!group || typeof group.id !== 'string' || !NAME.test(group.id) || ids.has(group.id) ||
            !Array.isArray(group.steps) || !group.steps.length || group.steps.some(step => !step || step.action === 'race-slot'))
            throw new Error('Use distinct race group identifiers and nonempty steps.');
        ids.add(group.id);
    }
    const graph = groups.map(group => ({...group, after: group.after ?? []}));
    if (graph.some(group => !Array.isArray(group.after) ||
        group.after.some(id => !ids.has(id) || id === group.id)))
        throw new Error('Race group dependencies must reference other declared groups.');

    const orders = [];
    const sequence = [];
    const used = new Set();

    /* EN: Enumerate ready groups depth-first, using offset as a tie breaker.
     * RU: Перебирает готовые группы в глубину, начиная с позиции offset. */
    function visit(offset) {
        if (sequence.length === graph.length) {
            const key = sequence.map(group => group.id).join(' ');
            if (!orders.some(order => order.key === key))
                orders.push({key, steps: sequence.flatMap(group => group.steps)});
            return;
        }
        for (let i = 0; i < graph.length && orders.length < budget; i++) {
            const group = graph[(i + offset) % graph.length];
            if (used.has(group.id) || !group.after.every(id => used.has(id))) continue;
            sequence.push(group);
            used.add(group.id);
            visit(offset);
            used.delete(group.id);
            sequence.pop();
        }
    }

    visit(0);
    if (!orders.length) throw new Error('Race group dependencies contain a cycle.');
    return orders.map((order, index) => ({name: 'schedule ' + (index + 1), steps: order.steps, description: order.key}));
}

module.exports = {generatedOrders};
