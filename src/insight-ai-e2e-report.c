/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Correlate browser, server, API and database events from local or CI report evidence.
 * RU: Сопоставляет события браузера, сервера, API и БД из локального отчёта или CI. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "editor.h"
#include "insight-ai-change-git.h"
#include "insight-ai-e2e-report.h"
#include "insight-ai.h"
#include "insight-ai-language-debug.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include "project.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <string.h>

enum { KIND, CASE, RUN, REQUEST, RESULT, SOURCE, LINE, DETAILS, ELAPSED, COLUMNS };
enum { FILTER_REQUEST = 1, SHOW_SOURCE = 2, CLEAR_FILTER = 3, SAVE_RACE = 4, INVESTIGATE_TRACE = 5, COMPARE_TRACE = 6 };

typedef struct
{
	GtkWidget *dialog, *table;
	GtkTreeModelFilter *filter;
	const gchar *root, *directory, *commit;
	gchar *request, *scope, *run;
} TraceView;

/* EN: Parse only bounded protocol rows and metadata from text, returning a GTK table with owned cells.
 * Embedded check logs may omit the header. Require it for portable files when portable is true.
 * RU: Читает ограниченные строки протокола и метаданные text. Таблица владеет ячейками.
 * Во встроенном журнале заголовок может отсутствовать. Для portable он обязателен. */
static GtkListStore *read_trace(const gchar *text, gboolean portable, gchar **header)
{
	GtkListStore *table = gtk_list_store_new(COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_UINT, G_TYPE_STRING, G_TYPE_STRING);
	gboolean version = FALSE, ended = FALSE;
	guint rows = 0;
	gchar **lines = g_strsplit(text ? text : "", "\n", -1);
	for (guint n = 0; lines[n] && rows < 650; n++)
	{
		g_strchomp(lines[n]);
		if (g_str_has_prefix(lines[n], "E2E-REPORT\t1\t"))
		{
			gchar **metadata = g_strsplit(lines[n], "\t", 4);
			if (g_strv_length(metadata) == 4)
			{
				g_free(*header);
				*header = g_strdup_printf("%s · %.64s    %s · %.64s", insight_tr("Revision"), metadata[2][0] ? metadata[2] : "—",
					insight_tr("Scenario fingerprint"), metadata[3]);
				version = TRUE;
			}
			g_strfreev(metadata);
		}
		else if (g_str_has_prefix(lines[n], "E2E-END\t"))
			ended = TRUE;
		else if (g_str_has_prefix(lines[n], "E2E\t") && strlen(lines[n]) <= 4500)
		{
			gchar **fields = g_strsplit(lines[n] + 4, "\t", 9);
			if (g_strv_length(fields) >= 8)
			{
				gchar *end = NULL;
				guint64 line = g_ascii_strtoull(fields[6], &end, 10);
				gboolean source = *fields[5] && insight_ai_language_relative(fields[5], FALSE) && end && !*end && line > 0 && line <= 2000000;
				GtkTreeIter iter;
				gtk_list_store_insert_with_values(table, &iter, -1, KIND, fields[0], CASE, fields[1], RUN, fields[2],
					REQUEST, fields[3], RESULT, fields[4], SOURCE, source ? fields[5] : "", LINE, source ? (guint)line : 0,
					DETAILS, fields[7], ELAPSED, fields[8] ? fields[8] : "—", -1);
				rows++;
			}
			g_strfreev(fields);
		}
	}
	g_strfreev(lines);
	if (!rows || (portable && (!version || !ended)))
		g_clear_object(&table);
	return table;
}

/* EN: Show all rows unless view data filters by request ID in the selected case and repetition.
 * RU: Возвращает все строки либо только совпадения ID запроса в сценарии и повторе из data. */
static gboolean visible_event(GtkTreeModel *model, GtkTreeIter *row, gpointer data)
{
	TraceView *view = data;
	if (!view->request)
		return TRUE;
	gchar *request, *scope, *run;
	gtk_tree_model_get(model, row, REQUEST, &request, CASE, &scope, RUN, &run, -1);
	gboolean match = !g_strcmp0(view->request, request) && !g_strcmp0(view->scope, scope) && !g_strcmp0(view->run, run);
	g_free(request);
	g_free(scope);
	g_free(run);
	return match;
}

/* EN: Jump to the selected source in a saved Git snapshot or in the active project's current file.
 * RU: Открывает выбранный исходник из снимка Git или текущего файла открытого проекта. */
static void open_source(TraceView *view)
{
	GtkTreeModel *model;
	GtkTreeIter row;
	if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->table)), &model, &row))
		return;
	gchar *source = NULL;
	guint line;
	gtk_tree_model_get(model, &row, SOURCE, &source, LINE, &line, -1);
	if (line && source && *source && view->directory)
		insight_ai_debug_source_show(GTK_WINDOW(view->dialog), view->directory, view->commit, source, line);
	else if (line && source && *source && view->root)
	{
		gchar *path = insight_experiment_source_path(view->root, source, FALSE);
		gchar *native = path ? g_filename_from_utf8(path, -1, NULL, NULL, NULL) : NULL;
		GeanyDocument *doc = native ? document_open_file(native, FALSE, NULL, NULL) : NULL;
		if (DOC_VALID(doc))
		{
			gint number = MIN((gint)line, sci_get_line_count(doc->editor->sci));
			editor_goto_pos(doc->editor, sci_get_position_from_line(doc->editor->sci, number - 1), TRUE);
			gtk_widget_hide(view->dialog);
			gtk_window_present(GTK_WINDOW(main_widgets.window));
		}
		else
			ui_set_statusbar(TRUE, "%s", insight_tr("The current project source is unavailable."));
		g_free(native);
		g_free(path);
	}
	g_free(source);
}

/* EN: Open the clicked source from data's table; table, path and column already identify its selected row.
 * RU: Открывает исходник из таблицы data. table, path и column уже определяют выбранную строку. */
static void activate_source(G_GNUC_UNUSED GtkTreeView *table, G_GNUC_UNUSED GtkTreePath *path,
	G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer data)
{
	open_source(data);
}

/* EN: Set or clear view's request filter using its selected event, preserving the case and repetition boundary.
 * RU: Задаёт или сбрасывает фильтр запроса view, сохраняя границы сценария и повтора. */
static void filter_request(TraceView *view, gboolean enabled)
{
	g_clear_pointer(&view->request, g_free);
	g_clear_pointer(&view->scope, g_free);
	g_clear_pointer(&view->run, g_free);
	GtkTreeModel *model;
	GtkTreeIter row;
	if (enabled && gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->table)), &model, &row))
	{
		gtk_tree_model_get(model, &row, REQUEST, &view->request, CASE, &view->scope, RUN, &view->run, -1);
		if (view->request && !*view->request)
			g_clear_pointer(&view->request, g_free);
	}
	gtk_tree_model_filter_refilter(view->filter);
}

#include "insight-ai-e2e-timeline.inc"
#include "insight-ai-e2e-compare.inc"

/* EN: Extract the bounded UTF-8 plan with prefix from a portable report or embedded check log.
 * RU: Извлекает ограниченный сценарий UTF-8 по prefix из отчёта или журнала проверки. */
static gchar *replay_plan(const gchar *text, const gchar *prefix)
{
	const gchar *line = text;
	while (line && *line)
	{
		if (g_str_has_prefix(line, prefix))
		{
			line += strlen(prefix);
			gsize length = strcspn(line, "\r\n");
			if (!length || length > 43700)
				return NULL;
			gchar *encoded = g_strndup(line, length);
			gsize bytes = 0;
			guchar *decoded = g_base64_decode(encoded, &bytes);
			g_free(encoded);
			gchar *result = bytes && bytes <= 32768 && !memchr(decoded, 0, bytes) &&
				g_utf8_validate((const gchar *)decoded, bytes, NULL) ? g_strndup((const gchar *)decoded, bytes) : NULL;
			g_free(decoded);
			return result;
		}
		line = strchr(line, '\n');
		if (line)
			line++;
	}
	return NULL;
}

/* EN: Save plan to the chosen destination under parent, using race to select the filename.
 * RU: Сохраняет plan в выбранный файл из окна parent. race задаёт имя по умолчанию. */
static void save_replay(GtkWidget *parent, const gchar *plan, gboolean race)
{
	GtkWidget *dialog = gtk_file_chooser_dialog_new(insight_tr(race ? "Save race replay…" : "Save failing scenario…"), GTK_WINDOW(parent),
		GTK_FILE_CHOOSER_ACTION_SAVE, insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Save"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), race ? "race-replay.json" : "failing-scenario.json");
	gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		gchar *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
		GError *error = NULL;
		if (path && !g_file_set_contents(path, plan, -1, &error))
			ui_set_statusbar(TRUE, "%s", error->message);
		g_clear_error(&error);
		g_free(path);
	}
	gtk_widget_destroy(dialog);
}

/* EN: Display text as an end-to-end trace under parent. root gives current sources; directory/commit give saved snapshots.
 * RU: Показывает text в parent. root задаёт живые исходники, directory и commit — сохранённый снимок. */
void insight_ai_e2e_report(GtkWidget *parent, const gchar *root, const gchar *directory,
	const gchar *commit, const gchar *text)
{
	gchar *header = NULL;
	GtkListStore *rows = read_trace(text, !directory, &header);
	if (!rows)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("No valid end-to-end report was found."));
		g_free(header);
		return;
	}
	TraceView view = {0};
	view.root = root;
	view.commit = commit;
	view.directory = directory;
	view.dialog = gtk_dialog_new_with_buttons(insight_tr("End-to-end trace"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE,
		insight_tr("Follow request"), FILTER_REQUEST, insight_tr("Show all events"), CLEAR_FILTER,
		insight_tr(directory ? "Open recorded source" : "Open current project source"), SHOW_SOURCE, NULL);
	gtk_widget_set_name(view.dialog, "insight-ai-e2e-report");
	GtkWidget *compare = gtk_dialog_add_button(GTK_DIALOG(view.dialog), insight_tr("Compare with another trace…"), COMPARE_TRACE);
	gtk_widget_set_name(compare, "insight-ai-e2e-compare");
	gchar *plan = replay_plan(text, "E2E-RACE-PLAN\t1\t");
	gboolean race = plan != NULL;
	if (!plan)
		plan = replay_plan(text, "E2E-FAIL-PLAN\t1\t");
	if (root && app->project)
		gtk_dialog_add_button(GTK_DIALOG(view.dialog), insight_tr("Investigate trace with AI…"), INVESTIGATE_TRACE);
	if (plan)
	{
		GtkWidget *button = gtk_dialog_add_button(GTK_DIALOG(view.dialog), insight_tr(race ? "Save race replay…" : "Save failing scenario…"), SAVE_RACE);
		gtk_widget_set_name(button, "insight-ai-e2e-save-race");
	}
	gtk_window_set_default_size(GTK_WINDOW(view.dialog), 1120, 570);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(view.dialog));
	if (header)
		gtk_box_pack_start(GTK_BOX(box), gtk_label_new(header), FALSE, FALSE, 8);
	view.filter = GTK_TREE_MODEL_FILTER(gtk_tree_model_filter_new(GTK_TREE_MODEL(rows), NULL));
	gtk_tree_model_filter_set_visible_func(view.filter, visible_event, &view, NULL);
	view.table = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view.filter));
	gtk_widget_set_name(view.table, "insight-ai-e2e-events");
	const gchar *titles[] = {"Event", "Case", "Repetition", "Request ID", "Result", "Source", "Line", "Details", "Elapsed (ms)"};
	for (guint n = 0; n < G_N_ELEMENTS(titles); n++)
	{
		guint column = n == 0 ? ELAPSED : n - 1;
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view.table), -1, insight_tr(titles[column]),
			gtk_cell_renderer_text_new(), "text", column, NULL);
	}
	g_signal_connect(view.table, "row-activated", G_CALLBACK(activate_source), &view);
	GtkWidget *timeline = gtk_drawing_area_new();
	gtk_widget_set_name(timeline, "insight-ai-e2e-timeline");
	gtk_widget_set_size_request(timeline, -1, 180);
	gtk_widget_set_tooltip_text(timeline, insight_tr("Select a case below. Click an event on its timeline to select the trace row."));
	gtk_widget_add_events(timeline, GDK_BUTTON_PRESS_MASK);
	g_signal_connect(timeline, "draw", G_CALLBACK(timeline_draw), &view);
	g_signal_connect(timeline, "button-press-event", G_CALLBACK(timeline_click), &view);
	g_signal_connect_swapped(gtk_tree_view_get_selection(GTK_TREE_VIEW(view.table)), "changed", G_CALLBACK(gtk_widget_queue_draw), timeline);
	gtk_box_pack_start(GTK_BOX(box), timeline, FALSE, TRUE, 0);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), view.table);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	gtk_widget_show_all(view.dialog);
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(view.dialog))) > 0)
	{
		if (response == SHOW_SOURCE)
			open_source(&view);
		else if (response == SAVE_RACE && plan)
			save_replay(view.dialog, plan, race);
		else if (response == COMPARE_TRACE)
			compare_trace(view.dialog, GTK_TREE_MODEL(rows));
		else if (response == INVESTIGATE_TRACE)
		{
			GString *context = g_string_new(NULL);
			GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(view.table));
			GtkTreeIter row;
			for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have && context->len < 10000;
				have = gtk_tree_model_iter_next(model, &row))
			{
				gchar *name, *kind, *result, *source, *details;
				guint line;
				gtk_tree_model_get(model, &row, CASE, &name, KIND, &kind, RESULT, &result, SOURCE, &source,
					LINE, &line, DETAILS, &details, -1);
				g_string_append_printf(context, "%s · %s · %s · %s:%u · %s\n", name, kind, result, source, line, details);
				g_free(name);
				g_free(kind);
				g_free(result);
				g_free(source);
				g_free(details);
			}
			gtk_widget_hide(view.dialog);
			insight_ai_open_trace_experiment(context->str);
			g_string_free(context, TRUE);
		}
		else
			filter_request(&view, response == FILTER_REQUEST);
		gtk_widget_queue_draw(timeline);
		if (!gtk_widget_get_visible(view.dialog))
			break;
	}
	gtk_widget_destroy(view.dialog);
	g_object_unref(view.filter);
	g_object_unref(rows);
	g_free(view.request);
	g_free(view.scope);
	g_free(view.run);
	g_free(header);
	g_free(plan);
}

/* EN: Read a user-chosen portable file up to 2 MiB, returning valid UTF-8 only.
 * RU: Читает выбранный переносимый файл до 2 МиБ и возвращает только корректный UTF-8. */
static gchar *load_report(const gchar *filename)
{
	GFile *file = g_file_new_for_path(filename);
	GFileInputStream *stream = g_file_read(file, NULL, NULL);
	const gsize limit = 2 * 1024 * 1024;
	gchar *text = stream ? g_malloc(limit + 1) : NULL;
	gsize length = 0;
	if (stream && g_input_stream_read_all(G_INPUT_STREAM(stream), text, limit, &length, NULL, NULL) &&
		length < limit && !memchr(text, 0, length) && g_utf8_validate(text, length, NULL))
		text[length] = '\0';
	else
		g_clear_pointer(&text, g_free);
	g_clear_object(&stream);
	g_object_unref(file);
	return text;
}

/* EN: Choose a CI report and open it with optional links to files in the active project.
 * RU: Выбирает отчёт CI и открывает его со ссылками на файлы открытого проекта. */
void insight_ai_e2e_open(void)
{
	GtkWidget *dialog = gtk_file_chooser_dialog_new(insight_tr("Open end-to-end report…"), GTK_WINDOW(main_widgets.window),
		GTK_FILE_CHOOSER_ACTION_OPEN, insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Open"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-e2e-file");
	gchar *path = NULL;
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
		path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
	gtk_widget_destroy(dialog);
	if (path)
	{
		gchar *text = load_report(path);
		gchar *root = app->project ? project_get_base_path() : NULL;
		insight_ai_e2e_report(main_widgets.window, root, NULL, NULL, text);
		g_free(root);
		g_free(text);
	}
	g_free(path);
}
