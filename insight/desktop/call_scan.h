/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Collect bounded lexical call sites consistently for live buffers, disk searches and persisted indexes.
 * RU: Единообразно собирает ограниченные лексические вызовы для живых буферов, поиска на диске и сохраняемых индексов. */
#ifndef INSIGHT_CALL_SCAN_H
#define INSIGHT_CALL_SCAN_H
#include <gio/gio.h>
#include "source_mask.h"
#include "../core/occurrences.h"
/* Owned array of InsightOccurrence, using original bytes, one-based lines and zero-based byte columns.
 * query is optional, limit bounds retained matches, limited reports an extra matching site. NULL/error on invalid/cancelled input. */
GArray *insight_call_scan_mask(const gchar *, gsize, InsightCodeDialect, gsize, gsize,
    const gchar *, guint, GCancellable *, gboolean *, GError **);
#endif
