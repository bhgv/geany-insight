/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Index calls, literal dependencies and writes in exact committed sources.
 * RU: Индексирует вызовы, буквальные зависимости и записи в точных снимках коммитов. */
#include "../insight/desktop/glib_compat.h"
#include "geany.h"
#include "insight-experiment-graph-data.h"
#include "../insight/core/structure_select.h"
#include "../insight/desktop/call_scan.h"
#include <string.h>

enum { EDGE_LIMIT = 50000, FILE_SITE_LIMIT = 4096 };

/* EN: Return one-based line for offset using source's original CR/LF boundaries.
 * RU: Возвращает номер строки offset от единицы по границам CR/LF из source. */
static guint graph_line(const InsightGraphSource *source, gsize offset)
{
	guint left = 0, right = source->lines->len;
	while (left + 1 < right)
	{
		guint middle = (left + right) / 2;
		if (g_array_index(source->lines, gsize, middle) <= offset)
			left = middle;
		else
			right = middle;
	}
	return left + 1;
}

/* EN: Record all line start offsets in source.
 * RU: Записывает смещения начала строк source. */
static void graph_lines(InsightGraphSource *source)
{
	source->lines = g_array_new(FALSE, FALSE, sizeof(gsize));
	gsize first = 0;
	g_array_append_val(source->lines, first);
	for (gsize n = 0; n < source->size; n++)
		if (source->text[n] == '\n' || (source->text[n] == '\r' && source->text[n + 1] != '\n'))
		{
			gsize next = n + 1;
			g_array_append_val(source->lines, next);
		}
}

/* EN: Return the function extent syntax for dialect.
 * RU: Возвращает синтаксис границ функций для dialect. */
static InsightFunctionStyle graph_style(InsightCodeDialect dialect)
{
	switch (dialect)
	{
		case INSIGHT_CODE_PYTHON: return INSIGHT_FUNCTION_PYTHON;
		case INSIGHT_CODE_LUA: return INSIGHT_FUNCTION_LUA;
		case INSIGHT_CODE_VERILOG: return INSIGHT_FUNCTION_VERILOG;
		default: return INSIGHT_FUNCTION_BRACES;
	}
}

/* EN: Recognize callable definition tags in symbol, using source to identify HDL tasks and methods.
 * RU: Узнаёт в symbol определения функций, с учётом source для задач HDL и методов. */
static gboolean callable(const InsightSymbol *symbol, const InsightGraphSource *source)
{
	return !strcmp(symbol->kind, "f") || (source->dialect == INSIGHT_CODE_VERILOG && !strcmp(symbol->kind, "t")) ||
		(!strcmp(symbol->kind, "m") && *symbol->signature);
}

/* EN: Compare function pointers a/b by definition start, with a deterministic tie breaker.
 * RU: Сравнивает указатели a/b по началу определения и имени при равенстве. */
static gint function_order(gconstpointer a, gconstpointer b)
{
	const InsightGraphFunction *one = *(InsightGraphFunction *const *)a;
	const InsightGraphFunction *two = *(InsightGraphFunction *const *)b;
	return one->first == two->first ? strcmp(one->key, two->key) : one->first < two->first ? -1 : 1;
}

/* EN: Add a verified lexical extent for symbol from mask to source and snapshot.
 * RU: Добавляет лексически проверенный диапазон symbol из mask в source и snapshot. */
static void add_function(InsightGraphSnapshot *snapshot, InsightGraphSource *source,
	const InsightSymbol *symbol, const gchar *mask)
{
	if (!callable(symbol, source) || !symbol->line || symbol->line > source->lines->len ||
		source->functions->len >= FILE_SITE_LIMIT)
		return;
	gsize first = g_array_index(source->lines, gsize, symbol->line - 1), body = 0, last = 0;
	if (insight_function_range(source->text, mask, source->size, first, graph_style(source->dialect), &body, &last) != 1)
		return;
	if (!g_strstr_len(mask + first, body - first + 1, symbol->name))
		return;
	InsightGraphFunction *function = g_new0(InsightGraphFunction, 1);
	function->line = symbol->line;
	function->name = *symbol->scope ? g_strconcat(symbol->scope, "::", symbol->name, NULL) : g_strdup(symbol->name);
	function->key = g_strdup_printf("%s\x1f%s\x1f%s", source->path, function->name, symbol->signature);
	if (g_hash_table_contains(snapshot->function_keys, function->key))
	{
		g_free(function->name);
		g_free(function->key);
		g_free(function);
		return;
	}
	function->first = first;
	function->body = body;
	function->last = last;
	function->digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256,
		(const guchar *)source->text + first, last - first);
	g_hash_table_insert(snapshot->function_keys, function->key, function);
	g_ptr_array_add(source->functions, function);
}

/* EN: Find source's innermost known function at offset, or NULL for file scope.
 * RU: Возвращает ближайшую вложенную функцию source для offset либо NULL вне функций. */
static const InsightGraphFunction *owning_function(const InsightGraphSource *source, gsize offset)
{
	guint left = 0, right = source->functions->len;
	while (left < right)
	{
		guint mid = left + (right - left) / 2;
		InsightGraphFunction *fn = source->functions->pdata[mid];
		if (fn->body > offset)
			right = mid;
		else
			left = mid + 1;
	}
	for (guint n = left; n > 0 && left - n < 128; n--)
	{
		InsightGraphFunction *fn = source->functions->pdata[n - 1];
		if (offset >= fn->body && offset < fn->last)
			return fn;
	}
	return NULL;
}

/* EN: Add a relationship of kind from source/offset to target with optional destination/line and key.
 * Return FALSE when the result reaches its site limit.
 * RU: Добавляет связь kind от source/offset к target, возможно с destination/line и target_key.
 * Возвращает FALSE при достижении лимита. */
static gboolean record_edge(InsightGraphSnapshot *snapshot, InsightGraphKind kind, InsightGraphSource *source,
	gsize offset, const gchar *target, const InsightGraphSource *destination, guint line, const gchar *target_key)
{
	if (snapshot->edges->len == EDGE_LIMIT)
	{
		snapshot->limited = TRUE;
		return FALSE;
	}
	const InsightGraphFunction *function = owning_function(source, offset);
	InsightGraphEdge *edge = g_new0(InsightGraphEdge, 1);
	edge->kind = kind;
	edge->source = source;
	edge->destination = destination;
	edge->line = graph_line(source, offset);
	edge->target_line = line;
	edge->origin = g_strdup(function ? function->name : source->path);
	edge->function_key = function ? g_strdup(function->key) : NULL;
	edge->target_key = g_strdup(target_key);
	edge->target = g_strdup(target);
	edge->key = g_strdup_printf("%d\x1e%s\x1e%s", kind, function ? function->key : source->path,
		target_key ? target_key : destination ? destination->path : target);
	g_ptr_array_add(snapshot->edges, edge);
	return TRUE;
}

/* EN: Return a unique compatible definition of name from source's snapshot, or NULL if unresolved.
 * RU: Возвращает единственное совместимое определение name из снимка source либо NULL, если не разрешено. */
static const InsightSymbol *unique_definition(InsightGraphSnapshot *snapshot, InsightGraphSource *source,
	const gchar *name)
{
	const InsightSymbol *hits[64], *unique = NULL;
	gsize count = insight_index_find(snapshot->index, name, TRUE, hits, G_N_ELEMENTS(hits));
	if (count > G_N_ELEMENTS(hits))
		return NULL;
	for (gsize n = 0; n < count; n++)
	{
		const InsightSymbol *candidate = hits[n];
		const InsightGraphSource *peer = g_hash_table_lookup(snapshot->paths, candidate->path);
		if (!peer || !callable(candidate, peer) || !insight_native_language_compatible(source->parser, peer->parser))
			continue;
		if (unique)
			return NULL;
		unique = candidate;
	}
	return unique;
}

/* EN: Collect call sites for source using mask and snapshot definitions. cancel stops scanning.
 * RU: Собирает вызовы source по mask и определениям snapshot. cancel отменяет поиск. */
static void collect_calls(InsightGraphSnapshot *snapshot, InsightGraphSource *source, const gchar *mask,
	GCancellable *cancel)
{
	gboolean limited = FALSE;
	GArray *calls = insight_call_scan_mask(mask, source->size, source->dialect, 0, source->size,
		NULL, FILE_SITE_LIMIT, cancel, &limited, NULL);
	snapshot->limited |= limited;
	for (guint n = 0; calls && n < calls->len && !g_cancellable_is_cancelled(cancel); n++)
	{
		const InsightOccurrence *site = &g_array_index(calls, InsightOccurrence, n);
		if (!owning_function(source, site->start) || site->end - site->start > 160)
			continue;
		gchar *name = g_strndup(mask + site->start, site->end - site->start);
		const InsightSymbol *target = unique_definition(snapshot, source, name);
		InsightGraphSource *destination = target ? g_hash_table_lookup(snapshot->paths, target->path) : NULL;
		gchar *qualified = target && *target->scope ? g_strconcat(target->scope, "::", name, NULL) : g_strdup(name);
		gchar *key = target ? g_strdup_printf("%s\x1f%s\x1f%s", target->path, qualified, target->signature) : NULL;
		gboolean ok = record_edge(snapshot, GRAPH_CALL, source, site->start, qualified, destination,
			target ? target->line : 0, key);
		g_free(name);
		g_free(qualified);
		g_free(key);
		if (!ok)
			break;
	}
	g_clear_pointer(&calls, g_array_unref);
}

/* EN: Resolve a direct literal dependency spelling from source in snapshot, when it identifies a local file.
 * RU: Разрешает буквальную зависимость spelling из source в snapshot, когда она указывает локальный файл. */
static InsightGraphSource *dependency_file(InsightGraphSnapshot *snapshot, InsightGraphSource *source,
	const gchar *spelling)
{
	if (g_path_is_absolute(spelling) || strchr(spelling, '\\'))
		return NULL;
	gchar *absolute = g_strconcat("/project/", source->path, NULL);
	gchar *folder = g_path_get_dirname(absolute);
	gchar *near = insight_canonicalize_filename(spelling, folder);
	InsightGraphSource *target = g_str_has_prefix(near, "/project/") ?
		g_hash_table_lookup(snapshot->paths, near + strlen("/project/")) : NULL;
	if (!target)
		target = g_hash_table_lookup(snapshot->paths, spelling);
	if (!target && source->dialect == INSIGHT_CODE_PYTHON)
	{
		gchar *module = g_strdup(spelling);
		g_strdelimit(module, ".", '/');
		gchar *path = g_strconcat(module, ".py", NULL);
		target = g_hash_table_lookup(snapshot->paths, path);
		if (!target)
		{
			g_free(path);
			path = g_strconcat(module, "/__init__.py", NULL);
			target = g_hash_table_lookup(snapshot->paths, path);
		}
		g_free(path);
		g_free(module);
	}
	g_free(near);
	g_free(folder);
	g_free(absolute);
	return target;
}

/* EN: Scan literal dependencies in source, using mask to reject directives inside comments/strings.
 * quoted and named are precompiled line patterns; cancel interrupts the scan.
 * RU: Ищет буквальные зависимости source. mask исключает комментарии и строки.
 * quoted и named — подготовленные шаблоны, cancel прерывает поиск. */
static void collect_dependencies(InsightGraphSnapshot *snapshot, InsightGraphSource *source, const gchar *mask,
	GRegex *quoted, GRegex *named, GCancellable *cancel)
{
	for (guint n = 0; n < source->lines->len && !g_cancellable_is_cancelled(cancel); n++)
	{
		gsize start = g_array_index(source->lines, gsize, n);
		gsize stop = n + 1 < source->lines->len ? g_array_index(source->lines, gsize, n + 1) : source->size;
		if (stop - start > 2048 || stop == start)
			continue;
		GMatchInfo *match = NULL;
		gboolean found = g_regex_match_full(quoted, source->text + start, stop - start, 0, 0, &match, NULL);
		if (!found)
		{
			g_match_info_free(match);
			match = NULL;
			found = g_regex_match_full(named, source->text + start, stop - start, 0, 0, &match, NULL);
		}
		if (found)
		{
			gint prefix = 0;
			g_match_info_fetch_pos(match, 1, &prefix, NULL);
			gchar *spelling = g_match_info_fetch(match, 2);
			if (prefix >= 0 && !g_ascii_isspace(mask[start + prefix]) && spelling && *spelling)
			{
				InsightGraphSource *target = dependency_file(snapshot, source, spelling);
				record_edge(snapshot, GRAPH_DEPENDENCY, source, start + prefix, spelling, target, target ? 1 : 0, NULL);
			}
			g_free(spelling);
		}
		g_match_info_free(match);
		if (snapshot->edges->len >= EDGE_LIMIT)
			break;
	}
}

/* EN: Collect assignment and increment tokens of source using write against code mask. cancel stops iteration.
 * RU: Собирает лексические записи и инкременты source по write и маске кода mask. cancel останавливает поиск. */
static void collect_writes(InsightGraphSnapshot *snapshot, InsightGraphSource *source, const gchar *mask,
	GRegex *write, GCancellable *cancel)
{
	GMatchInfo *match = NULL;
	g_regex_match_full(write, mask, source->size, 0, 0, &match, NULL);
	guint n = 0;
	while (g_match_info_matches(match) && n < FILE_SITE_LIMIT && !g_cancellable_is_cancelled(cancel))
	{
		gint first = -1;
		g_match_info_fetch_pos(match, 1, &first, NULL);
		guint group = first >= 0 ? 1 : 2;
		g_match_info_fetch_pos(match, group, &first, NULL);
		gchar *variable = g_match_info_fetch(match, group);
		if (first >= 0 && !record_edge(snapshot, GRAPH_WRITE, source, (gsize)first, variable, NULL, 0, NULL))
		{
			g_free(variable);
			break;
		}
		g_free(variable);
		g_match_info_next(match, NULL);
		n++;
	}
	snapshot->limited |= n == FILE_SITE_LIMIT && g_match_info_matches(match);
	g_match_info_free(match);
}

/* EN: Build function extents and edge indexes for snapshot using its parsed symbols and exact bytes.
 * cancel stops work. Mark snapshots partial if lexical queries reach their bounds.
 * RU: Строит диапазоны функций и связи snapshot по тегам и точным байтам.
 * cancel прекращает работу. Отмечает частичный результат при достижении лимита. */
void insight_graph_collect(InsightGraphSnapshot *snapshot, GCancellable *cancel)
{
	GHashTable *tags = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, (GDestroyNotify)g_ptr_array_unref);
	for (gsize n = 0; n < insight_index_count(snapshot->index); n++)
	{
		const InsightSymbol *symbol = insight_index_at(snapshot->index, n);
		const InsightGraphSource *source = g_hash_table_lookup(snapshot->paths, symbol->path);
		if (!source || !callable(symbol, source))
			continue;
		GPtrArray *items = g_hash_table_lookup(tags, symbol->path);
		if (!items)
		{
			items = g_ptr_array_new();
			g_hash_table_insert(tags, (gpointer)symbol->path, items);
		}
		g_ptr_array_add(items, (gpointer)symbol);
	}
	GRegex *quoted = g_regex_new("^\\h*(#\\h*include|\x60include|import|require|source|\\.)\\h*\\(?\\h*[\"'<]([^\"'>\\r\\n]+)[\"'>]",
		G_REGEX_OPTIMIZE, 0, NULL);
	GRegex *named = g_regex_new("^\\h*(from|import|source)\\h+([.a-zA-Z0-9_/][.a-zA-Z0-9_/*-]*)",
		G_REGEX_OPTIMIZE, 0, NULL);
	GRegex *write = g_regex_new("(?<![a-zA-Z0-9_])([a-zA-Z_][a-zA-Z0-9_]{0,159})\\h*"
		"(?:\\+\\+|--|(?:[+*/%&|^-]|<<|>>)?=(?!=|>))|(?:\\+\\+|--)\\h*([a-zA-Z_][a-zA-Z0-9_]{0,159})",
		G_REGEX_OPTIMIZE, 0, NULL);
	for (guint n = 0; n < snapshot->sources->len && !g_cancellable_is_cancelled(cancel); n++)
	{
		InsightGraphSource *source = snapshot->sources->pdata[n];
		if (source->parser == TM_PARSER_NONE)
			continue;
		graph_lines(source);
		gchar *mask = insight_source_code_mask(source->text, source->size, source->dialect, NULL);
		if (!mask)
		{
			snapshot->limited = TRUE;
			continue;
		}
		GPtrArray *functions = g_hash_table_lookup(tags, source->path);
		for (guint k = 0; functions && k < MIN(functions->len, FILE_SITE_LIMIT); k++)
			add_function(snapshot, source, functions->pdata[k], mask);
		snapshot->limited |= functions && functions->len > FILE_SITE_LIMIT;
		g_ptr_array_sort(source->functions, function_order);
		collect_calls(snapshot, source, mask, cancel);
		collect_dependencies(snapshot, source, mask, quoted, named, cancel);
		collect_writes(snapshot, source, mask, write, cancel);
		g_free(mask);
	}
	g_regex_unref(write);
	g_regex_unref(named);
	g_regex_unref(quoted);
	g_hash_table_unref(tags);
}
