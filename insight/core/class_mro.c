/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Compute complete C3 orders, refusing cycles, repeated bases, contradictory precedence and excessive work.
 * RU: Вычисляет полные порядки C3, отвергая циклы, повторные базы, противоречивый порядок и чрезмерную работу. */
#include "class_mro.h"
#include <stdlib.h>
#include <string.h>
typedef struct {
    const InsightMroNode *nodes;
    size_t count, work;
    unsigned *orders, *lengths;
    unsigned char *state;
} MroWork;

/* EN: Resolve node into work's private cached order at depth; non-OK leaves no public partial result.
 * RU: Разрешает node в закрытый кэш порядка work на depth; ошибка не публикует частичный результат. */
static InsightMroStatus mro_visit(MroWork *work, unsigned node, unsigned depth)
{
    if (depth > 64)
        return INSIGHT_MRO_LIMIT;
    if (work->state[node] == 1)
        return INSIGHT_MRO_CYCLE;
    if (work->state[node] == 2)
        return INSIGHT_MRO_OK;
    work->state[node] = 1;
    const InsightMroNode *entry = &work->nodes[node];
    for (size_t n = 0; n < entry->count; n++)
    {
        InsightMroStatus status = mro_visit(work, entry->bases[n], depth + 1);
        if (status != INSIGHT_MRO_OK)
            return status;
    }
    const unsigned *sequences[65];
    size_t lengths[65], positions[65] = {0};
    for (size_t n = 0; n < entry->count; n++)
    {
        sequences[n] = work->orders + entry->bases[n] * work->count;
        lengths[n] = work->lengths[entry->bases[n]];
    }
    sequences[entry->count] = entry->bases;
    lengths[entry->count] = entry->count;
    unsigned *order = work->orders + node * work->count;
    size_t used = 1;
    order[0] = node;
    for (;;)
    {
        unsigned chosen = (unsigned)work->count;
        int pending = 0;
        for (size_t n = 0; n <= entry->count && chosen == work->count; n++)
        {
            if (positions[n] == lengths[n])
                continue;
            pending = 1;
            unsigned head = sequences[n][positions[n]];
            int tail = 0;
            for (size_t s = 0; s <= entry->count && !tail; s++)
                for (size_t at = positions[s] + 1; at < lengths[s]; at++)
                {
                    if (++work->work > 16000000)
                        return INSIGHT_MRO_LIMIT;
                    if (sequences[s][at] == head)
                    {
                        tail = 1;
                        break;
                    }
                }
            if (!tail)
                chosen = head;
        }
        if (!pending)
            break;
        if (chosen == work->count)
            return INSIGHT_MRO_INCONSISTENT;
        if (used >= work->count)
            return INSIGHT_MRO_LIMIT;
        order[used++] = chosen;
        for (size_t s = 0; s <= entry->count; s++)
            if (positions[s] < lengths[s] && sequences[s][positions[s]] == chosen)
                positions[s]++;
    }
    work->lengths[node] = (unsigned)used;
    work->state[node] = 2;
    return INSIGHT_MRO_OK;
}

/* EN: Linearize nodes/count from root into output/capacity and total; invalid graph, limits or allocation failure return a specific status.
 * RU: Линеаризует nodes/count от root в output/capacity и total; неверный граф, пределы или память возвращают отдельный статус. */
InsightMroStatus insight_class_mro(const InsightMroNode *nodes, size_t count, unsigned root,
    unsigned *output, size_t capacity, size_t *total)
{
    if (total)
        *total = 0;
    if (!nodes || !total || !count || root >= count || (capacity && !output))
        return INSIGHT_MRO_INVALID;
    if (count > 512)
        return INSIGHT_MRO_LIMIT;
    for (size_t n = 0; n < count; n++)
    {
        if (nodes[n].count > 64)
            return INSIGHT_MRO_LIMIT;
        if (nodes[n].count && !nodes[n].bases)
            return INSIGHT_MRO_INVALID;
        for (size_t b = 0; b < nodes[n].count; b++)
        {
            if (nodes[n].bases[b] >= count)
                return INSIGHT_MRO_INVALID;
            for (size_t earlier = 0; earlier < b; earlier++)
                if (nodes[n].bases[earlier] == nodes[n].bases[b])
                    return INSIGHT_MRO_DUPLICATE;
        }
    }
    MroWork work = {nodes, count, 0, NULL, NULL, NULL};
    work.orders = calloc(count * count, sizeof(unsigned));
    work.lengths = calloc(count, sizeof(unsigned));
    work.state = calloc(count, 1);
    InsightMroStatus status = INSIGHT_MRO_MEMORY;
    if (work.orders && work.lengths && work.state)
        status = mro_visit(&work, root, 0);
    if (status == INSIGHT_MRO_OK)
    {
        *total = work.lengths[root];
        if (capacity < *total)
        {
            *total = 0;
            status = INSIGHT_MRO_LIMIT;
        }
        else
            memcpy(output, work.orders + root * count, *total * sizeof(unsigned));
    }
    free(work.orders);
    free(work.lengths);
    free(work.state);
    return status;
}
