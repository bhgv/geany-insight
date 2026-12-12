/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Runs native symbol and lexical relationship analysis on reviewed source snapshots.
 * RU: Анализирует символы и лексические связи в снимках просмотренных исходников. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "editor.h"
#include "filetypes.h"
#include "insight-ai-drafts.h"
#include "insight-ai-project.h"
#include "insight-ai-relation-links.h"
#include "insight-i18n.h"
#include "insight-index.h"
#include "insight-workbench.h"
#include "sciwrappers.h"
#include "project.h"
#include "ui_utils.h"
#include "../insight/desktop/call_scan.h"
#include <string.h>

enum { SOURCE_LIMIT = 256, TEXT_LIMIT = 2 * 1024 * 1024, TOTAL_LIMIT = 32 * 1024 * 1024 };

typedef struct
{
	gchar *path;
	gchar *text;
	TMParserType parser;
	GArray *checkpoints;
	InsightCodeDialect dialect;
	gboolean focus, calls, from_memory;
} RelationSource;

typedef struct
{
	GPtrArray *sources;
	GtkTextView *view;
	gchar *labels[7];
	gboolean truncated;
} RelationScan;

typedef struct
{
	GPtrArray *paths;
	gchar *project, *root;
	GtkTextView *view;
} ReportContext;

/* EN: Release the source scope and output held by report in data.
 * RU: Освобождает исходники и буфер отчёта report из data. */
static void report_free(gpointer data)
{
	ReportContext *report = data;
	g_ptr_array_unref(report->paths);
	g_free(report->project);
	g_free(report->root);
	g_object_unref(report->view);
	g_free(report);
}

/* EN: Free the captured source in data.
 * RU: Освобождает снимок исходника из data. */
static void source_free(gpointer data)
{
	RelationSource *source = data;
	g_free(source->text);
	g_free(source->path);
	g_clear_pointer(&source->checkpoints, g_array_unref);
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
	g_object_unref(scan->view);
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
			{
				source->text[bytes] = '\0';
				if (bytes >= 3 && !memcmp(source->text, "\xef\xbb\xbf", 3))
					memmove(source->text, source->text + 3, bytes - 2);
			}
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
static guint report_calls(InsightAiRelationReport *report, RelationSource *source, const InsightIndex *index,
	GHashTable *sources, GCancellable *cancel, gboolean *truncated)
{
	gsize size = strlen(source->text);
	gchar *mask = insight_source_code_mask(source->text, size, source->dialect, NULL);
	gboolean limited = FALSE;
	GArray *sites = mask ? insight_call_scan_mask(mask, size, source->dialect, 0, size,
		NULL, 4096, cancel, &limited, NULL) : NULL;
	guint found = 0;
	for (guint n = 0; sites && n < sites->len && report->text->len < 60000; n++)
	{
		const InsightOccurrence *hit = &g_array_index(sites, InsightOccurrence, n);
		gchar *name = g_strndup(source->text + hit->start, hit->end - hit->start);
		const InsightSymbol *target = call_target(index, sources, source->parser, name);
		if (target && strcmp(target->path, source->path))
		{
			RelationSource *definition = g_hash_table_lookup(sources, target->path);
			insight_ai_relation_append_location(report, source->path, source->text,
				&source->checkpoints, hit->line, hit->column);
			g_string_append(report->text, " → ");
			insight_ai_relation_append_location(report, target->path, definition->text,
				&definition->checkpoints, target->line, 0);
			g_string_append_printf(report->text, "  %s\n", name);
			found++;
		}
		g_free(name);
	}
	*truncated |= limited || report->text->len >= 60000;
	g_clear_pointer(&sites, g_array_unref);
	g_free(mask);
	return found;
}

/* EN: Append parser-recorded base names for changed sources in index to report.
 * RU: Добавляет к report имена базовых типов изменённых исходников, найденные парсером в index. */
static void report_bases(InsightAiRelationReport *report, const InsightIndex *index, GHashTable *sources,
	const gchar *label, GCancellable *cancel)
{
	gboolean started = FALSE;
	for (gsize n = 0; n < insight_index_count(index) && report->text->len < 60000 &&
		!g_cancellable_is_cancelled(cancel); n++)
	{
		const InsightSymbol *tag = insight_index_at(index, n);
		RelationSource *source = g_hash_table_lookup(sources, tag->path);
		if (!source || !source->focus || !*tag->inheritance)
			continue;
		if (!started)
		{
			g_string_append_printf(report->text, "\n%s\n\n", label);
			started = TRUE;
		}
		insight_ai_relation_append_location(report, tag->path, source->text,
			&source->checkpoints, tag->line, 0);
		g_string_append_printf(report->text, "  %s → %s\n", tag->name, tag->inheritance);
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
	InsightAiRelationReport *report = insight_ai_relation_report_new(scan->labels[0]);
	g_string_append(report->text, "\n\n");
	for (guint n = 0; n < scan->sources->len && !g_cancellable_is_cancelled(cancel) && report->text->len < 60000; n++)
	{
		RelationSource *source = g_ptr_array_index(scan->sources, n);
		if (source->focus && source->text && source->calls)
			found += report_calls(report, source, index, sources, cancel, &limited);
	}
	if (!found)
		g_string_append_printf(report->text, "%s\n", scan->labels[1]);
	report_bases(report, index, sources, scan->labels[6], cancel);
	limited |= report->text->len >= 60000;
	g_string_append_printf(report->text, "\n%s: %u · %s: %zu · %s: %u\n", scan->labels[2],
		g_hash_table_size(sources), scan->labels[3], insight_index_count(index), scan->labels[4], skipped);
	if (limited)
		g_string_append_printf(report->text, "%s\n", scan->labels[5]);
	g_hash_table_unref(sources);
	insight_index_free(index);
	g_task_return_pointer(task, report, (GDestroyNotify)insight_ai_relation_report_free);
}

/* EN: Publish result to the captured buffer, marking the dialog ready unless cancelled. data is unused.
 * RU: Переносит result в буфер, отмечая готовность окна. data не используется. */
static void scan_done(GObject *window, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	GTask *task = G_TASK(result);
	RelationScan *scan = g_task_get_task_data(task);
	InsightAiRelationReport *report = g_task_propagate_pointer(task, NULL);
	if (report)
	{
		insight_ai_relation_view_report(scan->view, report);
		g_object_set_data(window, "insight-ai-analysis-ready", GINT_TO_POINTER(TRUE));
		gtk_dialog_set_response_sensitive(GTK_DIALOG(window), GTK_RESPONSE_APPLY, TRUE);
		insight_ai_relation_report_free(report);
	}
}

/* EN: Start analysis in dialog, recapturing the paths and project scope in context.
 * RU: Запускает разбор в dialog, заново читая исходники проекта и пути из context. */
static void start_report(GtkDialog *dialog, const ReportContext *context)
{
	const GPtrArray *paths = context->paths;
	gboolean project = context->project != NULL;
	RelationScan *scan = g_new0(RelationScan, 1);
	scan->sources = g_ptr_array_new_with_free_func(source_free);
	const gchar *labels[] = {"Cross-file call candidates (lexical)", "No unique cross-file call candidates found.",
		"Parsed files", "Symbols", "Skipped files", "Analysis reached its work limit.", "Declared base types"};
	for (guint i = 0; i < G_N_ELEMENTS(labels); i++)
		scan->labels[i] = g_strdup(insight_tr(labels[i]));
	GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
	gsize remaining = TOTAL_LIMIT;
	for (guint n = 0; n < MIN(paths->len, SOURCE_LIMIT); n++)
	{
		const gchar *path = g_ptr_array_index(paths, n);
		if (g_hash_table_add(seen, (gpointer)path))
			g_ptr_array_add(scan->sources, capture_source(path, TRUE, &remaining));
	}
	scan->truncated = paths->len > SOURCE_LIMIT;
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
	scan->view = g_object_ref(context->view);
	insight_ai_relation_view_reset(scan->view, insight_tr("Analyzing source relationships…"));
	gtk_dialog_set_response_sensitive(dialog, GTK_RESPONSE_APPLY, FALSE);
	g_object_set_data(G_OBJECT(dialog), "insight-ai-analysis-ready", NULL);
	GCancellable *cancel = g_cancellable_new();
	g_signal_connect_object(dialog, "destroy", G_CALLBACK(g_cancellable_cancel), cancel, G_CONNECT_SWAPPED);
	GTask *task = g_task_new(dialog, cancel, scan_done, NULL);
	g_task_set_task_data(task, scan, scan_free);
	g_task_run_in_thread(task, scan_run);
	g_object_unref(task);
	g_object_unref(cancel);
}

/* EN: Close dialog or rerun analysis for its original scope in data with freshly captured buffers.
 * RU: Закрывает dialog или заново разбирает исходную область из data по актуальным буферам. */
static void report_response(GtkDialog *dialog, gint response, gpointer data)
{
	ReportContext *context = data;
	if (response != GTK_RESPONSE_APPLY)
	{
		gtk_widget_destroy(GTK_WIDGET(dialog));
		return;
	}
	if (!g_object_get_data(G_OBJECT(dialog), "insight-ai-analysis-ready"))
		return;
	if (context->project)
	{
		gchar *root = app->project ? project_get_base_path() : NULL;
		gboolean same = app->project && !g_strcmp0(context->project, app->project->file_name) &&
			!g_strcmp0(context->root, root);
		g_free(root);
		if (!same)
		{
			insight_ai_relation_view_reset(context->view,
				insight_tr("The project changed. Start a new source analysis."));
			gtk_dialog_set_response_sensitive(dialog, GTK_RESPONSE_APPLY, FALSE);
			return;
		}
	}
	start_report(dialog, context);
}

/* EN: Show a refreshable relationship report for paths and, when project is true, the active project.
 * RU: Показывает обновляемый разбор связей для paths и, при project, текущего проекта. */
void insight_ai_analyze_sources(const GPtrArray *paths, gboolean project)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Generated source relationships"),
		GTK_WINDOW(main_widgets.window), GTK_DIALOG_DESTROY_WITH_PARENT,
		insight_tr("Analyze again"), GTK_RESPONSE_APPLY, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_widget_set_name(dialog, "insight-ai-source-relations");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 760, 420);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *view = gtk_text_view_new();
	gtk_widget_set_name(view, "insight-ai-source-relations-text");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), scroll, TRUE, TRUE, 0);
	ReportContext *context = g_new0(ReportContext, 1);
	context->paths = g_ptr_array_new_with_free_func(g_free);
	for (guint n = 0; n < paths->len; n++)
		g_ptr_array_add(context->paths, g_strdup(g_ptr_array_index(paths, n)));
	if (project && app->project)
	{
		context->project = g_strdup(app->project->file_name);
		context->root = project_get_base_path();
	}
	GtkWidget *status = gtk_label_new(NULL);
	gtk_widget_set_name(status, "insight-ai-relation-navigation-status");
	gtk_label_set_xalign(GTK_LABEL(status), 0);
	gtk_label_set_line_wrap(GTK_LABEL(status), TRUE);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), status, FALSE, FALSE, 4);
	context->view = g_object_ref(GTK_TEXT_VIEW(view));
	insight_ai_relation_view_bind(context->view, GTK_LABEL(status), context->project, context->root);
	g_object_set_data_full(G_OBJECT(dialog), "insight-ai-report-context", context, report_free);
	g_signal_connect(dialog, "response", G_CALLBACK(report_response), context);
	gtk_widget_show_all(dialog);
	start_report(GTK_DIALOG(dialog), context);
}

/* EN: Test whether doc is a named buffer in the current project or among its session drafts.
 * RU: Проверяет, принадлежит ли именованный буфер doc текущему проекту или его черновикам. */
static gboolean project_document(const GeanyDocument *doc)
{
	return DOC_VALID(doc) && doc->file_name && (insight_workbench_path_in_project(doc->file_name) ||
		insight_ai_drafts_project_has(doc->file_name));
}

/* EN: Analyze the active buffer's scope, starting with currently open named sources.
 * RU: Разбирает область активного буфера, начиная с открытых именованных исходников. */
void insight_ai_analyze_open_sources(void)
{
	GeanyDocument *current = document_get_current();
	gboolean project = project_document(current);
	GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
	if (DOC_VALID(current) && current->file_name)
		g_ptr_array_add(paths, g_strdup(current->file_name));
	guint index;
	foreach_document(index)
	{
		GeanyDocument *doc = documents[index];
		if (doc != current && doc->file_name && project_document(doc) == project)
			g_ptr_array_add(paths, g_strdup(doc->file_name));
	}
	if (paths->len)
		insight_ai_analyze_sources(paths, project);
	else
		ui_set_statusbar(TRUE, "%s", insight_tr("Open a named source file to analyze relationships."));
	g_ptr_array_unref(paths);
}
