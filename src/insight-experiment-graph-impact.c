/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Match relationship occurrences and trace changed symbols to callers and likely tests.
 * RU: Сопоставляет связи и ищет вызывающий код и вероятные тесты для изменённых символов. */
#include "geany.h"
#include "insight-experiment-graph-data.h"
#include <string.h>

/* EN: Free queue of matching sites from data; the edges remain in their snapshot.
 * RU: Освобождает очередь совпадений data. Связи принадлежат снимку. */
static void free_sites(gpointer data)
{
	g_queue_free(data);
}

/* EN: Return added/removed edge occurrences between before and after without treating a line shift as a new call.
 * The array borrows edges. Duplicate occurrences of the same stable relationship are counted separately.
 * RU: Возвращает добавленные и исчезнувшие связи before/after, игнорируя простой сдвиг строки.
 * Массив заимствует связи. Повторы одной связи учитываются отдельно. */
GArray *insight_graph_differences(InsightGraphSnapshot *before, InsightGraphSnapshot *after)
{
	GArray *output = g_array_new(FALSE, FALSE, sizeof(InsightGraphDifference));
	GHashTable *sites = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, free_sites);
	GHashTable *matched = g_hash_table_new(g_direct_hash, g_direct_equal);
	for (guint n = 0; n < after->edges->len; n++)
	{
		InsightGraphEdge *edge = after->edges->pdata[n];
		GQueue *queue = g_hash_table_lookup(sites, edge->key);
		if (!queue)
		{
			queue = g_queue_new();
			g_hash_table_insert(sites, edge->key, queue);
		}
		g_queue_push_tail(queue, edge);
	}
	for (guint n = 0; n < before->edges->len; n++)
	{
		InsightGraphEdge *edge = before->edges->pdata[n];
		GQueue *queue = g_hash_table_lookup(sites, edge->key);
		gpointer peer = queue ? g_queue_pop_head(queue) : NULL;
		if (peer)
			g_hash_table_add(matched, peer);
		else if (!g_hash_table_contains(after->available, edge->source->path) ||
			g_hash_table_contains(after->paths, edge->source->path))
		{
			InsightGraphDifference removed = {{edge, NULL}};
			g_array_append_val(output, removed);
		}
	}
	for (guint n = 0; n < after->edges->len; n++)
	{
		InsightGraphEdge *edge = after->edges->pdata[n];
		if (!g_hash_table_contains(matched, edge) && (!g_hash_table_contains(before->available, edge->source->path) ||
			g_hash_table_contains(before->paths, edge->source->path)))
		{
			InsightGraphDifference added = {{NULL, edge}};
			g_array_append_val(output, added);
		}
	}
	g_hash_table_unref(matched);
	g_hash_table_unref(sites);
	return output;
}

/* EN: Append kind for side's path/line with display label into rows.
 * RU: Добавляет в rows запись kind для path/line стороны side с подписью label. */
static void impact_row(GArray *rows, InsightGraphKind kind, guint side, const gchar *path,
	guint line, const gchar *label)
{
	InsightGraphImpact row = {kind, side, line, path, label};
	g_array_append_val(rows, row);
}

/* EN: Detect changed functions from snapshots and mark their identity in affected alongside changed files.
 * RU: Находит изменённые функции в snapshots и добавляет их идентификаторы в affected рядом с файлами. */
static void mark_changed(InsightGraphSnapshot *snapshots[2], GArray *rows, GHashTable *affected)
{
	for (gint side = 1; side >= 0; side--)
	{
		InsightGraphSnapshot *snapshot = snapshots[side];
		InsightGraphSnapshot *other = snapshots[1 - side];
		for (guint n = 0; n < snapshot->sources->len; n++)
		{
			const InsightGraphSource *source = snapshot->sources->pdata[n];
			if (!source->changed)
				continue;
			if (side || !g_hash_table_contains(other->paths, source->path))
				impact_row(rows, GRAPH_FILE, (guint)side, source->path, 1, source->path);
			for (guint f = 0; f < source->functions->len; f++)
			{
				const InsightGraphFunction *function = source->functions->pdata[f];
				const InsightGraphFunction *peer = g_hash_table_lookup(other->function_keys, function->key);
				if ((!peer || strcmp(peer->digest, function->digest)) &&
					g_hash_table_add(affected, function->key))
					impact_row(rows, GRAPH_FUNCTION, (guint)side, source->path, function->line, function->name);
			}
		}
	}
}

/* EN: Find callers and tests in snapshots that can reach affected definitions or explicitly include changed files.
 * Limit transitive caller propagation to eight passes; rows preserve snapshot locations.
 * RU: Ищет в snapshots вызовы affected и тесты с такими вызовами или явным импортом изменённых файлов.
 * Ограничивает распространение по вызовам восемью проходами. rows сохраняет координаты снимков. */
static void collect_affected(InsightGraphSnapshot *snapshots[2], GArray *rows, GHashTable *affected)
{
	GHashTable *tests = g_hash_table_new(g_str_hash, g_str_equal);
	for (guint depth = 0; depth < 8; depth++)
	{
		GPtrArray *next = g_ptr_array_new();
		for (gint side = 1; side >= 0; side--)
		{
			InsightGraphSnapshot *snapshot = snapshots[side];
			for (guint n = 0; n < snapshot->edges->len; n++)
			{
				const InsightGraphEdge *edge = snapshot->edges->pdata[n];
				gboolean call = edge->target_key && g_hash_table_contains(affected, edge->target_key);
				gboolean dependency = edge->kind == GRAPH_DEPENDENCY && edge->destination && edge->destination->changed;
				if (call && edge->function_key && !g_hash_table_contains(affected, edge->function_key))
				{
					g_ptr_array_add(next, edge->function_key);
					if (rows->len < 10000)
						impact_row(rows, GRAPH_CALLER, (guint)side, edge->source->path, edge->line, edge->origin);
				}
				if ((call || dependency) && edge->source->test && g_hash_table_add(tests, edge->source->path))
					impact_row(rows, GRAPH_TEST, (guint)side, edge->source->path, edge->line, edge->target);
			}
		}
		for (guint n = 0; n < next->len; n++)
			g_hash_table_add(affected, next->pdata[n]);
		gboolean done = !next->len;
		g_ptr_array_unref(next);
		if (done)
			break;
	}
	for (gint side = 1; side >= 0; side--)
	{
		InsightGraphSnapshot *snapshot = snapshots[side];
		for (guint n = 0; n < snapshot->sources->len; n++)
		{
			const InsightGraphSource *source = snapshot->sources->pdata[n];
			if (source->changed && source->test && g_hash_table_add(tests, source->path))
				impact_row(rows, GRAPH_TEST, (guint)side, source->path, 1, source->path);
		}
	}
	g_hash_table_unref(tests);
}

/* EN: Return owned impact rows borrowing paths and labels from before and after.
 * RU: Возвращает собственные строки влияния со ссылками на пути и подписи before и after. */
GArray *insight_graph_impact(InsightGraphSnapshot *before, InsightGraphSnapshot *after)
{
	InsightGraphSnapshot *snapshots[] = {before, after};
	GArray *rows = g_array_new(FALSE, FALSE, sizeof(InsightGraphImpact));
	GHashTable *affected = g_hash_table_new(g_str_hash, g_str_equal);
	mark_changed(snapshots, rows, affected);
	collect_affected(snapshots, rows, affected);
	g_hash_table_unref(affected);
	return rows;
}
