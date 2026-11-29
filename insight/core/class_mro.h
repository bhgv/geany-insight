/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Bounded C3 linearization over explicit class identities, independent of parsers and interpreter execution.
 * RU: Ограниченная C3-линеаризация явных идентичностей классов без зависимости от парсеров и исполнения интерпретатора. */
#ifndef INSIGHT_CLASS_MRO_H
#define INSIGHT_CLASS_MRO_H
#include <stddef.h>
typedef struct { const unsigned *bases; size_t count; } InsightMroNode;
typedef enum {
    INSIGHT_MRO_OK, INSIGHT_MRO_INVALID, INSIGHT_MRO_CYCLE,
    INSIGHT_MRO_DUPLICATE, INSIGHT_MRO_INCONSISTENT, INSIGHT_MRO_LIMIT, INSIGHT_MRO_MEMORY
} InsightMroStatus;
/* Copies a complete result only on success; total is reset on failure. Limits: 512 nodes, 64 bases/depth and 16M comparisons. */
InsightMroStatus insight_class_mro(const InsightMroNode *, size_t, unsigned, unsigned *, size_t, size_t *);
#endif
