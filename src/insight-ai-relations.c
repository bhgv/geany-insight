/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Runs native symbol and lexical relationship analysis on reviewed source snapshots.
 * RU: Анализирует символы и лексические связи в снимках просмотренных исходников. */
#include "geany.h"
#include "document.h"
#include "editor.h"
#include "filetypes.h"
#include "insight-ai-drafts.h"
#include "insight-ai-project.h"
#include "insight-i18n.h"
#include "insight-index.h"
#include "insight-workbench.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "../insight/desktop/call_scan.h"
#include <string.h>

enum { SOURCE_LIMIT = 256, TEXT_LIMIT = 2 * 1024 * 1024, TOTAL_LIMIT = 32 * 1024 * 1024 };

typedef struct
{
	gchar *path;
	gchar *text;
	TMParserType parser;
	InsightCodeDialect dialect;
	gboolean focus, calls, from_memory;
} RelationSource;

typedef struct
{
	GPtrArray *sources;
	GtkTextBuffer *output;
	gchar *labels[7];
	gboolean truncated;
} RelationScan;

/* EN: Free the captured source in data.
 * RU: Освобождает снимок исходника из data. */
static void source_free(gpointer data)
{
	RelationSource *source = data;
	g_free(source->text);
	g_free(source->path);
	g_free(source);
}

/* EN: Release the job in data and its owned result buffer and sources.
 * RU: Освобождает задачу из data, её буфер результата и исходники. */
static void scan_free(gpointer data)
{
	RelationScan *scan = data;
	g_ptr_array_unref(scan->sources);
	for (guint i = 0; i < G_N_ELEMENTS(scan->labels); i++)
		g_free(scan->labels[i]);
	g_object_unref(scan->output);
	g_free(scan);
}

/* EN: Capture path and parser settings within remaining bytes. focus marks changed sources.
 * RU: Сохраняет path и параметры парсера в пределах remaining байтов. focus отмечает изменённые исходники. */
static RelationSource *capture_source(const gchar *path, gboolean focus, gsize *remaining)
{
	RelationSource *source = g_new0(RelationSource, 1);
	GeanyDocument *doc = document_find_by_filename(path);
	source->path = g_strdup(path);
	source->focus = focus;
	source->from_memory = DOC_VALID(doc);
	if (source->from_memory)
	{
		gint size = sci_get_length(doc->editor->sci);
		if (size >= 0 && (gsize)size <= MIN(*remaining, TEXT_LIMIT))
		{
			source->text = sci_get_contents(doc->editor->sci, size + 1);
			if (!g_utf8_validate(source->text, size, NULL))
				g_clear_pointer(&source->text, g_free);
		}
	}
	if (!source->from_memory)
	{
		source->text = insight_ai_drafts_text(path);
		source->from_memory = source->text != NULL;
	}
	if (source->text && strlen(source->text) > *remaining)
		g_clear_pointer(&source->text, g_free);
	if (source->text)
		*remaining -= strlen(source->text);
	GeanyFiletype *type = DOC_VALID(doc) ? doc->file_type : filetypes_detect_from_extension(path);
	if (type)
		filetypes_load_config(type->id, FALSE);
	source->parser = type ? type->lang : TM_PARSER_NONE;
	source->calls = insight_workbench_source_dialect(type, &source->dialect);
	return source;
}

/* EN: Load the UTF-8 snapshot for source if needed and within remaining bytes. cancel stops disk reads.
 * RU: При необходимости читает UTF-8 для source в пределах remaining байтов. cancel прекращает чтение. */
static gboolean read_source(RelationSource *source, gsize remaining, GCancellable *cancel)
{
	if (!source->from_memory)
	{
		gchar *native = g_filename_from_utf8(source->path, -1, NULL, NULL, NULL);
		GFile *file = native ? g_file_new_for_path(native) : NULL;
		GFileInfo *info = file ? g_file_query_info(file,
			G_FILE_ATTRIBUTE_STANDARD_TYPE "," G_FILE_ATTRIBUTE_STANDARD_SIZE,
			G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, cancel, NULL) : NULL;
		goffset size = info ? g_file_info_get_size(info) : -1;
		GFileInputStream *stream = info && g_file_info_get_file_type(info) == G_FILE_TYPE_REGULAR &&
			size >= 0 && (gsize)size <= MIN(remaining, TEXT_LIMIT) ? g_file_read(file, cancel, NULL) : NULL;
		if (stream)
		{
			source->text = g_malloc((gsize)size + 2);
			gsize bytes = 0;
			if (g_input_stream_read_all(G_INPUT_STREAM(stream), source->text, size + 1, &bytes, cancel, NULL)
				&& bytes == (gsize)size && g_utf8_validate(source->text, bytes, NULL))
				source->text[bytes] = '\0';
			else
				g_clear_pointer(&source->text, g_free);
		}
		g_clear_object(&stream);
		g_clear_object(&info);
		g_clear_object(&file);
		g_free(native);
	}
	return source->text && strlen(source->text) <= remaining && g_utf8_validate(source->text, -1, NULL);
}

/* EN: Return the unique compatible definition in index for the called name; sources links paths to parsers.
 * RU: Возвращает единственное совместимое определение name в index; sources связывает пути с парсерами. */
static const InsightSymbol *call_target(const InsightIndex *index, GHashTable *sources,
	TMParserType parser, const gchar *name)
{
	const InsightSymbol *hits[64], *match = NULL;
	gsize count = insight_index_find(index, name, TRUE, hits, G_N_ELEMENTS(hits));
	if (count > G_N_ELEMENTS(hits))
		return NULL;
	for (gsize i = 0; i < count; i++)
	{
		const InsightSymbol *hit = hits[i];
		const RelationSource *source = g_hash_table_lookup(sources, hit->path);
		if (!source || !insight_native_language_compatible(parser, source->parser) ||
			(strcmp(hit->kind, "f") && strcmp(hit->kind, "function") && strcmp(hit->kind, "method")
			 && (strcmp(hit->kind, "m") || !*hit->signature)))
			continue;
		if (match)
			return NULL;
		match = hit;
	}
	return match;
}

/* EN: Append cross-file call candidates in source to report, using index and sources; cancel stops work.
 * RU: Добавляет межфайловые кандидаты вызовов source в report по index и sources. cancel отменяет работу. */
static guint report_calls(GString *report, const RelationSource *source, const InsightIndex *index,
	GHashTable *sources, GCancellable *cancel, gboolean *truncated)
{
	gsize size = strlen(source->text);
	gchar *mask = insight_source_code_mask(source->text, size, source->dialect, NULL);
	gboolean limited = FALSE;
	GArray *sites = mask ? insight_call_scan_mask(mask, size, source->dialect, 0, size,
		NULL, 4096, cancel, &limited, NULL) : NULL;
	guint found = 0;
	for (guint n = 0; sites && n < sites->len && report->len < 60000; n++)
	{
		const InsightOccurrence *hit = &g_array_index(sites, InsightOccurrence, n);
		gchar *name = g_strndup(source->text + hit->start, hit->end - hit->start);
		const InsightSymbol *target = call_target(index, sources, source->parser, name);
		if (target && strcmp(target->path, source->path))
		{
			g_string_append_printf(report, "%s:%lu → %s:%lu  %s\n", source->path, hit->line,
				target->path, target->line, name);
			found++;
		}
		g_free(name);
	}
	*truncated |= limited || report->len >= 60000;
	g_clear_pointer(&sites, g_array_unref);
	g_free(mask);
	return found;
}

/* EN: Append parser-recorded base names for changed sources in index to report.
 * RU: Добавляет к report имена базовых типов изменённых исходников, найденные парсером в index. */
static void report_bases(GString *report, const InsightIndex *index, GHashTable *sources,
	const gchar *label, GCancellable *cancel)
{
	gboolean started = FALSE;
	for (gsize n = 0; n < insight_index_count(index) && report->len < 60000 &&
		!g_cancellable_is_cancelled(cancel); n++)
	{
		const InsightSymbol *tag = insight_index_at(index, n);
		const RelationSource *source = g_hash_table_lookup(sources, tag->path);
		if (!source || !source->focus || !*tag->inheritance)
			continue;
		if (!started)
		{
			g_string_append_printf(report, "\n%s\n\n", label);
			started = TRUE;
		}
		g_string_append_printf(report, "%s:%lu  %s → %s\n", tag->path, tag->line,
			tag->name, tag->inheritance);
	}
}

/* EN: Parse captured files for task and return a bounded report. object is unused; cancel stops work.
 * RU: Разбирает исходники для task и возвращает отчёт. object не используется, cancel отменяет работу. */
static void scan_run(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	RelationScan *scan = data;
	InsightIndex *index = insight_index_new();
	GHashTable *sources = g_hash_table_new(g_str_hash, g_str_equal);
	gsize remaining = TOTAL_LIMIT;
	guint skipped = 0, found = 0;
	gboolean limited = scan->truncated;
	for (guint n = 0; n < scan->sources->len && !g_cancellable_is_cancelled(cancel); n++)
	{
		RelationSource *source = g_ptr_array_index(scan->sources, n);
		if (source->parser < 0 || !read_source(source, remaining, cancel) ||
			!insight_ai_index_text(index, source->path, source->parser, source->text))
		{
			skipped++;
			g_clear_pointer(&source->text, g_free);
			continue;
		}
		remaining -= strlen(source->text);
		g_hash_table_insert(sources, source->path, source);
	}
	GString *report = g_string_new(scan->labels[0]);
	g_string_append(report, "\n\n");
	for (guint n = 0; n < scan->sources->len && !g_cancellable_is_cancelled(cancel) && report->len < 60000; n++)
	{
		RelationSource *source = g_ptr_array_index(scan->sources, n);
		if (source->focus && source->text && source->calls)
			found += report_calls(report, source, index, sources, cancel, &limited);
	}
	if (!found)
		g_string_append_printf(report, "%s\n", scan->labels[1]);
	report_bases(report, index, sources, scan->labels[6], cancel);
	limited |= report->len >= 60000;
	g_string_append_printf(report, "\n%s: %u · %s: %zu · %s: %u\n", scan->labels[2],
		g_hash_table_size(sources), scan->labels[3], insight_index_count(index), scan->labels[4], skipped);
	if (limited)
		g_string_append_printf(report, "%s\n", scan->labels[5]);
	g_hash_table_unref(sources);
	insight_index_free(index);
	g_task_return_pointer(task, g_string_free(report, FALSE), g_free);
}

/* EN: Publish result to the captured buffer, marking the dialog ready unless cancelled. data is unused.
 * RU: Переносит result в буфер, отмечая готовность окна. data не используется. */
static void scan_done(GObject *window, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	GTask *task = G_TASK(result);
	RelationScan *scan = g_task_get_task_data(task);
	gchar *text = g_task_propagate_pointer(task, NULL);
	if (text)
	{
		gtk_text_buffer_set_text(scan->output, text, -1);
		g_object_set_data(window, "insight-ai-analysis-ready", GINT_TO_POINTER(TRUE));
	}
	g_free(text);
}

/* EN: Start a native relationship report for paths and, when project is true, the active project scope.
 * RU: Запускает нативный отчёт о связях из paths и, при project, с исходниками текущего проекта. */
void insight_ai_analyze_sources(const GPtrArray *paths, gboolean project)
{
	RelationScan *scan = g_new0(RelationScan, 1);
	scan->sources = g_ptr_array_new_with_free_func(source_free);
	const gchar *labels[] = {"Cross-file call candidates (lexical)", "No unique cross-file call candidates found.",
		"Parsed files", "Symbols", "Skipped files", "Analysis reached its work limit.", "Declared base types"};
	for (guint i = 0; i < G_N_ELEMENTS(labels); i++)
		scan->labels[i] = g_strdup(insight_tr(labels[i]));
	GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
	gsize remaining = TOTAL_LIMIT;
	for (guint n = 0; n < paths->len; n++)
	{
		const gchar *path = g_ptr_array_index(paths, n);
		if (g_hash_table_add(seen, (gpointer)path))
			g_ptr_array_add(scan->sources, capture_source(path, TRUE, &remaining));
	}
	GPtrArray *members = project ? insight_workbench_source_paths(NULL, SOURCE_LIMIT + 1) : NULL;
	for (guint n = 0; members && n < members->len; n++)
	{
		const gchar *path = g_ptr_array_index(members, n);
		if (!g_hash_table_add(seen, (gpointer)path))
			continue;
		if (scan->sources->len >= SOURCE_LIMIT)
		{
			scan->truncated = TRUE;
			break;
		}
		g_ptr_array_add(scan->sources, capture_source(path, FALSE, &remaining));
	}
	g_hash_table_unref(seen);
	g_clear_pointer(&members, g_ptr_array_unref);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Generated source relationships"),
		GTK_WINDOW(main_widgets.window), GTK_DIALOG_DESTROY_WITH_PARENT,
		insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_widget_set_name(dialog, "insight-ai-source-relations");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 760, 420);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *view = gtk_text_view_new();
	gtk_widget_set_name(view, "insight-ai-source-relations-text");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), scroll, TRUE, TRUE, 0);
	scan->output = g_object_ref(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)));
	gtk_text_buffer_set_text(scan->output, insight_tr("Analyzing source relationships…"), -1);
	GCancellable *cancel = g_cancellable_new();
	g_signal_connect_object(dialog, "destroy", G_CALLBACK(g_cancellable_cancel), cancel, G_CONNECT_SWAPPED);
	g_signal_connect_swapped(dialog, "response", G_CALLBACK(gtk_widget_destroy), dialog);
	GTask *task = g_task_new(dialog, cancel, scan_done, NULL);
	g_task_set_task_data(task, scan, scan_free);
	gtk_widget_show_all(dialog);
	g_task_run_in_thread(task, scan_run);
	g_object_unref(task);
	g_object_unref(cancel);
}
