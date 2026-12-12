/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Load bounded text sources from Git objects without preparing a working copy.
 * RU: Загружает ограниченные текстовые исходники из Git без создания рабочей копии. */
#include "geany.h"
#include "insight-ai-change-git.h"
#include "insight-ai-drafts.h"
#include "insight-experiment-graph-data.h"
#include <string.h>

enum { SNAPSHOT_FILES = 256, SNAPSHOT_BYTES = 32 * 1024 * 1024, SNAPSHOT_FILE_BYTES = 1024 * 1024 };

/* EN: Return bounded UTF-8 data for object in directory. cancel stops the read; NULL denotes failure.
 * RU: Возвращает ограниченные данные UTF-8 object из directory. cancel останавливает чтение, NULL означает сбой. */
gchar *insight_graph_read_blob(const gchar *directory, const gchar *object, gsize limit, GCancellable *cancel)
{
	const gchar *args[] = {"cat-file", "blob", object, NULL};
	GSubprocess *child = insight_private_git_spawn(directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	if (!child)
		return NULL;
	gchar *text = g_malloc(limit + 2);
	gsize length = 0;
	gboolean ok = g_input_stream_read_all(g_subprocess_get_stdout_pipe(child), text, limit + 1,
		&length, cancel, NULL) && length <= limit;
	if (!ok)
		g_subprocess_force_exit(child);
	ok = g_subprocess_wait_check(child, NULL, NULL) && ok &&
		!memchr(text, 0, length) && g_utf8_validate(text, length, NULL);
	g_object_unref(child);
	if (ok)
		text[length] = '\0';
	else
		g_clear_pointer(&text, g_free);
	return text;
}

/* EN: Read raw NUL-delimited output of args in directory. cancel terminates the child.
 * RU: Читает разделённый NUL вывод args в directory. cancel останавливает процесс. */
static GBytes *snapshot_git(const gchar *directory, const gchar *const *args, GCancellable *cancel)
{
	GSubprocess *child = insight_private_git_spawn(directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	GBytes *output = NULL;
	if (child && (!g_subprocess_communicate(child, NULL, cancel, &output, NULL, NULL) ||
		!g_subprocess_get_successful(child)))
	{
		g_subprocess_force_exit(child);
		g_clear_pointer(&output, g_bytes_unref);
	}
	g_clear_object(&child);
	return output;
}

/* EN: Return the allocated path set changed from left to right in directory. cancel stops Git.
 * RU: Возвращает набор путей от left до right в directory. cancel останавливает Git. */
GHashTable *insight_graph_changed_paths(const gchar *directory, const gchar *left, const gchar *right,
	GCancellable *cancel)
{
	const gchar *args[] = {"diff", "--no-renames", "--name-only", "-z", left, right, "--", "files", NULL};
	GBytes *output = snapshot_git(directory, args, cancel);
	if (!output)
		return NULL;
	GHashTable *paths = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	gsize size;
	const gchar *bytes = g_bytes_get_data(output, &size);
	for (gsize n = 0; n < size;)
	{
		const gchar *end = memchr(bytes + n, 0, size - n);
		if (!end)
			break;
		if (g_str_has_prefix(bytes + n, "files/") && g_utf8_validate(bytes + n, end - bytes - n, NULL))
			g_hash_table_add(paths, g_strdup(bytes + n + 6));
		n = end - bytes + 1;
	}
	g_bytes_unref(output);
	return paths;
}

/* EN: Release function data, including the text digest that identifies modified bodies.
 * RU: Освобождает функцию data и хеш её текста для определения изменений. */
static void free_function(gpointer data)
{
	InsightGraphFunction *function = data;
	g_free(function->name);
	g_free(function->key);
	g_free(function->digest);
	g_free(function);
}

/* EN: Release source metadata, text and optional parser results from data.
 * RU: Освобождает сведения, текст и результаты парсера из data. */
static void free_source(gpointer data)
{
	InsightGraphSource *source = data;
	g_free(source->path);
	g_free(source->object);
	g_free(source->text);
	g_clear_pointer(&source->lines, g_array_unref);
	g_clear_pointer(&source->functions, g_ptr_array_unref);
	g_free(source);
}

/* EN: Free relationship data; source and destination belong to the snapshot.
 * RU: Освобождает связь data. Исходники принадлежат снимку. */
static void free_edge(gpointer data)
{
	InsightGraphEdge *edge = data;
	g_free(edge->key);
	g_free(edge->origin);
	g_free(edge->target);
	g_free(edge->function_key);
	g_free(edge->target_key);
	g_free(edge);
}

/* EN: Release snapshot and all of its indexes and source data. Accept NULL.
 * RU: Освобождает snapshot с индексами и исходниками. Допускает NULL. */
void insight_graph_snapshot_free(InsightGraphSnapshot *snapshot)
{
	if (!snapshot)
		return;
	g_ptr_array_unref(snapshot->edges);
	g_hash_table_unref(snapshot->paths);
	g_hash_table_unref(snapshot->available);
	g_hash_table_unref(snapshot->function_keys);
	g_ptr_array_unref(snapshot->sources);
	insight_index_free(snapshot->index);
	g_free(snapshot);
}

/* EN: Select built-in lexer/parser settings for source's extension, independent of editor settings.
 * RU: Выбирает встроенную лексику и парсер по расширению source независимо от настроек редактора. */
static gboolean source_language(InsightGraphSource *source)
{
	static const struct
	{
		const gchar *extensions;
		TMParserType parser;
		InsightCodeDialect dialect;
	} languages[] = {
		{"|c|", TM_PARSER_C, INSIGHT_CODE_C},
		{"|h|cc|cpp|cxx|hh|hpp|hxx|ipp|", TM_PARSER_CPP, INSIGHT_CODE_C},
		{"|java|", TM_PARSER_JAVA, INSIGHT_CODE_C},
		{"|cs|", TM_PARSER_CSHARP, INSIGHT_CODE_C},
		{"|swift|", TM_PARSER_SWIFT, INSIGHT_CODE_C},
		{"|py|pyw|", TM_PARSER_PYTHON, INSIGHT_CODE_PYTHON},
		{"|lua|", TM_PARSER_LUA, INSIGHT_CODE_LUA},
		{"|js|jsx|mjs|cjs|", TM_PARSER_JAVASCRIPT, INSIGHT_CODE_JS},
		{"|ts|tsx|", TM_PARSER_TYPESCRIPT, INSIGHT_CODE_JS},
		{"|sh|bash|ash|", TM_PARSER_SH, INSIGHT_CODE_SHELL},
		{"|v|vh|", TM_PARSER_VERILOG, INSIGHT_CODE_VERILOG},
		{"|sv|svh|", TM_PARSER_SYSVERILOG, INSIGHT_CODE_VERILOG}
	};
	const gchar *ext = strrchr(source->path, '.');
	gchar *lower = ext && !strchr(ext, '/') ? g_ascii_strdown(ext + 1, -1) : g_strdup("");
	gchar *key = g_strdup_printf("|%s|", lower);
	gboolean found = FALSE;
	for (guint n = 0; n < G_N_ELEMENTS(languages); n++)
		if (strstr(languages[n].extensions, key))
		{
			source->parser = languages[n].parser;
			source->dialect = languages[n].dialect;
			found = TRUE;
			break;
		}
	g_free(lower);
	g_free(key);
	return found;
}

/* EN: Identify test-like names and folders in relative path. These are candidates, not an execution list.
 * RU: Узнаёт тестовые имена и папки в относительном path. Это кандидаты на проверку. */
static gboolean test_path(const gchar *path)
{
	gchar *lower = g_utf8_strdown(path, -1);
	gchar *name = g_path_get_basename(lower);
	gchar *dot = strrchr(name, '.');
	if (dot)
		*dot = '\0';
	gboolean test = g_str_has_prefix(lower, "tests/") || g_str_has_prefix(lower, "test/") ||
		strstr(lower, "/tests/") || strstr(lower, "/test/") || g_str_has_prefix(name, "test_") ||
		g_str_has_suffix(name, "_test") || g_str_has_suffix(name, "_tests") ||
		g_str_has_suffix(name, ".test") || g_str_has_suffix(name, ".spec") ||
		(g_str_has_suffix(lower, ".java") && g_str_has_suffix(name, "test"));
	g_free(name);
	g_free(lower);
	return test;
}

/* EN: Decode ls-tree entry with exact object size and path. changed marks changed paths.
 * RU: Разбирает entry из ls-tree с размером объекта и путём. changed отмечает изменившиеся файлы. */
static InsightGraphSource *source_entry(const gchar *entry, GHashTable *changed)
{
	const gchar *tab = strchr(entry, '\t');
	if (!tab || !g_str_has_prefix(tab + 1, "files/") || !g_utf8_validate(tab + 7, -1, NULL) ||
		(!g_str_has_prefix(entry, "100644 blob ") && !g_str_has_prefix(entry, "100755 blob ")))
		return NULL;
	const gchar *object = entry + 12;
	const gchar *end = strchr(object, ' ');
	if (!end || end >= tab)
		return NULL;
	gchar *sha = g_strndup(object, end - object);
	guint64 size = g_ascii_strtoull(end + 1, NULL, 10);
	if (!insight_private_git_object_id(sha) || size > G_MAXSIZE)
	{
		g_free(sha);
		return NULL;
	}
	InsightGraphSource *source = g_new0(InsightGraphSource, 1);
	source->object = sha;
	source->path = g_strdup(tab + 7);
	source->changed = g_hash_table_contains(changed, source->path);
	source->test = test_path(source->path);
	source->size = (gsize)size;
	source->parser = TM_PARSER_NONE;
	if (!source_language(source) && !source->changed)
		g_clear_pointer(&source, free_source);
	return source;
}

/* EN: Sort source pointers a/b, preferring changed files then likely tests, with stable path order.
 * RU: Сортирует указатели a/b. Сначала изменённые файлы, затем кандидаты в тесты, потом по пути. */
static gint source_priority(gconstpointer a, gconstpointer b)
{
	const InsightGraphSource *one = *(InsightGraphSource *const *)a;
	const InsightGraphSource *two = *(InsightGraphSource *const *)b;
	if (one->changed != two->changed)
		return one->changed ? -1 : 1;
	if (one->test != two->test)
		return one->test ? -1 : 1;
	return strcmp(one->path, two->path);
}

/* EN: Load the supported sources from commit in directory, prioritizing changed paths.
 * cancel stops loading. Return an owned snapshot with a limit flag or NULL.
 * RU: Загружает поддерживаемые исходники commit из directory, приоритет у changed.
 * cancel прекращает загрузку. Возвращает снимок с признаком ограничения либо NULL. */
InsightGraphSnapshot *insight_graph_snapshot_load(const gchar *directory, const gchar *commit,
	GHashTable *changed, GCancellable *cancel)
{
	const gchar *args[] = {"ls-tree", "-r", "-z", "--long", commit, "--", "files", NULL};
	GBytes *output = snapshot_git(directory, args, cancel);
	if (!output)
		return NULL;
	GPtrArray *available = g_ptr_array_new_with_free_func(free_source);
	gsize size;
	const gchar *bytes = g_bytes_get_data(output, &size);
	for (gsize n = 0; n < size;)
	{
		const gchar *end = memchr(bytes + n, 0, size - n);
		if (!end)
			break;
		InsightGraphSource *source = source_entry(bytes + n, changed);
		if (source)
			g_ptr_array_add(available, source);
		n = end - bytes + 1;
	}
	g_bytes_unref(output);
	g_ptr_array_sort(available, source_priority);
	InsightGraphSnapshot *snapshot = g_new0(InsightGraphSnapshot, 1);
	snapshot->sources = g_ptr_array_new_with_free_func(free_source);
	snapshot->edges = g_ptr_array_new_with_free_func(free_edge);
	snapshot->paths = g_hash_table_new(g_str_hash, g_str_equal);
	snapshot->available = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	for (guint n = 0; n < available->len; n++)
	{
		const InsightGraphSource *source = available->pdata[n];
		g_hash_table_add(snapshot->available, g_strdup(source->path));
	}
	snapshot->function_keys = g_hash_table_new(g_str_hash, g_str_equal);
	snapshot->index = insight_index_new();
	gsize remaining = SNAPSHOT_BYTES;
	for (guint n = 0; n < available->len && !g_cancellable_is_cancelled(cancel); n++)
	{
		InsightGraphSource *source = available->pdata[n];
		if (snapshot->sources->len == SNAPSHOT_FILES)
		{
			snapshot->limited = TRUE;
			break;
		}
		if (source->size <= MIN(remaining, SNAPSHOT_FILE_BYTES))
			source->text = insight_graph_read_blob(directory, source->object, source->size, cancel);
		if (!source->text)
		{
			snapshot->limited = TRUE;
			continue;
		}
		remaining -= source->size;
		source->functions = g_ptr_array_new_with_free_func(free_function);
		g_ptr_array_add(snapshot->sources, source);
		g_hash_table_insert(snapshot->paths, source->path, source);
		available->pdata[n] = NULL;
		if (source->parser != TM_PARSER_NONE &&
			!insight_ai_index_text(snapshot->index, source->path, source->parser, source->text))
			snapshot->limited = TRUE;
	}
	/* Entries transferred above are owned by the snapshot. */
	g_ptr_array_set_free_func(available, NULL);
	for (guint n = 0; n < available->len; n++)
		if (available->pdata[n])
			free_source(available->pdata[n]);
	g_ptr_array_unref(available);
	return snapshot;
}
