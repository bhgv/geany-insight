/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify C3 precedence, shared diamonds, contradictions, invalid identities, cycles and bounded complete-result publication.
 * RU: Проверяет порядок C3, общие ромбы, противоречия, неверные идентичности, циклы и публикацию только полного результата. */
#include "../core/class_mro.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

/* EN: Assert nodes/count/root produce the exact expected order of length, with no partial output on insufficient capacity.
 * RU: Проверяет точный expected-порядок length для nodes/count/root и отсутствие частичного результата при недостаточной ёмкости. */
static void expect(const InsightMroNode *nodes, size_t count, unsigned root, const unsigned *expected, size_t length)
{
    unsigned order[512];
    size_t total = 0;
    assert(insight_class_mro(nodes, count, root, order, 512, &total) == INSIGHT_MRO_OK);
    assert(total == length);
    assert(!memcmp(order, expected, length * sizeof(unsigned)));
    order[0] = 999;
    assert(insight_class_mro(nodes, count, root, order, length - 1, &total) == INSIGHT_MRO_LIMIT);
    assert(total == 0 && order[0] == 999);
}

/* EN: Run valid and refused graph cases; zero means every exact C3/error invariant passed.
 * RU: Выполняет допустимые и запрещённые графы; ноль означает успех всех инвариантов C3/ошибок. */
int main(void)
{
    unsigned object[] = {0}, a[] = {1}, bc[] = {2, 3};
    InsightMroNode diamond[] = {{NULL, 0}, {object, 1}, {a, 1}, {a, 1}, {bc, 2}};
    unsigned wanted[] = {4, 2, 3, 1, 0};
    expect(diamond, 5, 4, wanted, 5);
    unsigned ab[] = {1, 2}, ba[] = {2, 1}, xy[] = {3, 4};
    InsightMroNode conflict[] = {{NULL, 0}, {object, 1}, {object, 1}, {ab, 2}, {ba, 2}, {xy, 2}};
    unsigned result[512];
    size_t total = 123;
    assert(insight_class_mro(conflict, 6, 5, result, 512, &total) == INSIGHT_MRO_INCONSISTENT && !total);
    unsigned repeated[] = {0, 0};
    InsightMroNode duplicate[] = {{NULL, 0}, {repeated, 2}};
    assert(insight_class_mro(duplicate, 2, 1, result, 512, &total) == INSIGHT_MRO_DUPLICATE);
    unsigned one[] = {1}, zero[] = {0};
    InsightMroNode cycle[] = {{one, 1}, {zero, 1}};
    assert(insight_class_mro(cycle, 2, 0, result, 512, &total) == INSIGHT_MRO_CYCLE);
    unsigned missing[] = {2};
    InsightMroNode invalid[] = {{missing, 1}};
    assert(insight_class_mro(invalid, 1, 0, result, 512, &total) == INSIGHT_MRO_INVALID);
    assert(insight_class_mro(NULL, 1, 0, result, 512, &total) == INSIGHT_MRO_INVALID);
    unsigned chain[70];
    InsightMroNode deep[70];
    deep[0] = (InsightMroNode){NULL, 0};
    for (unsigned n = 1; n < 70; n++)
    {
        chain[n] = n - 1;
        deep[n] = (InsightMroNode){&chain[n], 1};
    }
    assert(insight_class_mro(deep, 70, 69, result, 512, &total) == INSIGHT_MRO_LIMIT);
    puts("Class C3: exact diamond order, precedence conflict, duplicate bases, cycles, invalid identities, depth/capacity and no partial output passed");
    return 0;
}
