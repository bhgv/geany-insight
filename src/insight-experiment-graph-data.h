/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Immutable Git snapshot data and lexical relationship/impact rows.
 * RU: Неизменяемые снимки Git и строки лексических связей и влияния. */
#ifndef INSIGHT_EXPERIMENT_GRAPH_DATA_H
#define INSIGHT_EXPERIMENT_GRAPH_DATA_H
#include "insight-index.h"
#include "../insight/desktop/source_mask.h"
#include <gio/gio.h>

typedef enum
{
	GRAPH_CALL, GRAPH_DEPENDENCY, GRAPH_WRITE, GRAPH_FUNCTION, GRAPH_CALLER, GRAPH_TEST, GRAPH_FILE
} InsightGraphKind;

typedef struct
{
	gchar *name, *key, *digest;
	guint line;
	gsize first, body, last;
} InsightGraphFunction;

typedef struct
{
	gchar *path, *object, *text;
	gsize size;
	gboolean changed, test;
	TMParserType parser;
	InsightCodeDialect dialect;
	GArray *lines;
	GPtrArray *functions;
} InsightGraphSource;

typedef struct
{
	InsightGraphKind kind;
	gchar *key, *origin, *target, *function_key, *target_key;
	const InsightGraphSource *source, *destination;
	guint line, target_line;
} InsightGraphEdge;

typedef struct
{
	GPtrArray *sources, *edges;
	GHashTable *paths, *available, *function_keys;
	InsightIndex *index;
	gboolean limited;
} InsightGraphSnapshot;

typedef struct
{
	const InsightGraphEdge *edges[2];
} InsightGraphDifference;

typedef struct
{
	InsightGraphKind kind;
	guint side, line;
	const gchar *path, *label;
} InsightGraphImpact;

GHashTable *insight_graph_changed_paths(const gchar *directory, const gchar *left, const gchar *right,
	GCancellable *cancel);
InsightGraphSnapshot *insight_graph_snapshot_load(const gchar *directory, const gchar *commit,
	GHashTable *changed, GCancellable *cancel);
void insight_graph_snapshot_free(InsightGraphSnapshot *snapshot);
void insight_graph_collect(InsightGraphSnapshot *snapshot, GCancellable *cancel);
GArray *insight_graph_differences(InsightGraphSnapshot *before, InsightGraphSnapshot *after);
GArray *insight_graph_impact(InsightGraphSnapshot *before, InsightGraphSnapshot *after);
gchar *insight_graph_read_blob(const gchar *directory, const gchar *object, gsize limit, GCancellable *cancel);
#endif
