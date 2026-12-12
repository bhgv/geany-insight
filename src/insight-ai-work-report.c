/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Summarizes the project's private Git history as a daily table and chart.
 * RU: Сводит закрытую Git-историю проекта в таблицу и диаграмму по дням. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "project.h"
#include "insight-ai-actions.h"
#include "insight-experiment-run.h"
#include "insight-experiment-git.h"
#include "insight-ai-changes.h"
#include "insight-ai-change-git.h"
#include "insight-diff.h"
#include "insight-source-variants.h"
#include "insight-i18n.h"
#include "insight-ai-search.h"
#include "ui_utils.h"
#include "../insight/desktop/project_db.h"
#include <stdlib.h>
#include <string.h>

enum { SAVED, ADDED, REMOVED, AI_BATCHES, SERIES_COUNT, COMMIT_LIMIT = 500, FILE_DETAIL_LIMIT = 50000 };
static const gchar *series_names[] = {"Files changed", "Files added", "Files removed", "AI batches applied"};
static const double colors[][3] = {
	{0.12, 0.39, 0.64}, {0.17, 0.53, 0.35}, {0.66, 0.27, 0.20}, {0.41, 0.29, 0.60}
};

typedef struct
{
	guint counts[AI_BATCHES];
	const gchar *before, *after, *last_before;
} ReportFileActivity;

typedef struct
{
	gchar *date;
	GHashTable *files;
	guint counts[SERIES_COUNT];
} ReportDay;

typedef struct
{
	const gchar *path;
	guint operation, ai_file_index;
} ReportEventFile;

typedef struct
{
	ReportDay *day;
	const gchar *commit, *parent;
	gint64 timestamp;
	guint order, counts[AI_BATCHES];
	GArray *files;
	gboolean ai, limited;
} ReportEvent;

typedef struct
{
	gchar *directory, *since, *until, *project, *root, *range;
	GHashTable *days, *files;
	GStringChunk *revisions;
	const ReportDay *file_day;
	guint file_details, event_details;
	gint64 first_time, last_time;
	gboolean limited_details;
	gboolean truncated, project_truncated, diff_busy;
	gboolean closed;
	GtkWidget *status, *chart, *notebook, *file_scope, *file_status;
	GtkListStore *table, *file_table, *journal_table, *journal_file_table;
	GtkWidget *window, *file_list, *compare_period, *compare_latest;
	GCancellable *cancel;
	GPtrArray *rows, *events;
	GtkWidget *journal_list, *journal_files, *journal_ai, *journal_status, *journal_hint, *journal_filter, *journal_search;
	GtkWidget *journal_compare, *export;
} WorkReport;

/* EN: Parse text as an ISO date or a relative day in now's local time zone.
 * Return an owned local midnight, or NULL for an invalid day.
 * RU: Разбирает text как дату ISO или день относительно now в местном времени.
 * Возвращает начало дня либо NULL при некорректной дате. */
static GDateTime *report_date(const gchar *text, GDateTime *now)
{
	gint year = g_date_time_get_year(now), month = g_date_time_get_month(now), day = g_date_time_get_day_of_month(now);
	if (g_strcmp0(text, "today") && g_strcmp0(text, "yesterday"))
	{
		if (!text || strlen(text) != 10 || text[4] != '-' || text[7] != '-')
			return NULL;
		for (guint n = 0; n < 10; n++)
			if (n != 4 && n != 7 && !g_ascii_isdigit(text[n]))
				return NULL;
		year = atoi(text);
		month = atoi(text + 5);
		day = atoi(text + 8);
	}
	if (!g_date_valid_dmy(day, month, year))
		return NULL;
	GDateTime *start = g_date_time_new_local(year, month, day, 0, 0, 0);
	if (start && !g_strcmp0(text, "yesterday"))
	{
		GDateTime *previous = g_date_time_add_days(start, -1);
		g_date_time_unref(start);
		start = previous;
	}
	return start;
}

#include "insight-ai-work-report-history.inc"
#include "insight-ai-work-report-diff.inc"
#include "insight-ai-work-report-files.inc"
#include "insight-ai-work-report-journal.inc"
#include "insight-ai-work-report-export.inc"

/* EN: Compare pointers left and right by date for g_ptr_array_sort.
 * RU: Сравнивает указатели left и right по дате для g_ptr_array_sort. */
static gint compare_days(gconstpointer left, gconstpointer right)
{
	const ReportDay *a = *(ReportDay *const *)left;
	const ReportDay *b = *(ReportDay *const *)right;
	return strcmp(a->date, b->date);
}

/* EN: Draw text at x/y in widget on cr using the GTK font.
 * RU: Рисует text в точке x/y в widget на cr шрифтом GTK. */
static void chart_text(GtkWidget *widget, cairo_t *cr, gint x, gint y, const gchar *text)
{
	PangoLayout *layout = gtk_widget_create_pango_layout(widget, text);
	cairo_move_to(cr, x, y);
	pango_cairo_show_layout(cr, layout);
	g_object_unref(layout);
}

/* EN: Draw the per-day stacked file counts and independent AI bars in widget/cr for data.
 * RU: Рисует в widget/cr накопленные операции с файлами и отдельные столбцы ИИ по дням из data. */
static gboolean draw_chart(GtkWidget *widget, cairo_t *cr, gpointer data)
{
	WorkReport *view = data;
	cairo_set_source_rgb(cr, 0.96, 0.97, 0.99);
	cairo_paint(cr);
	if (!view->rows || !view->rows->len)
		return FALSE;
	guint maximum = 1;
	for (guint n = 0; n < view->rows->len; n++)
	{
		ReportDay *day = view->rows->pdata[n];
		guint total = day->counts[SAVED] + day->counts[ADDED] + day->counts[REMOVED];
		maximum = MAX(maximum, MAX(total, day->counts[AI_BATCHES]));
	}
	gint width = gtk_widget_get_allocated_width(widget);
	for (guint s = 0; s < SERIES_COUNT; s++)
	{
		gint x = 20 + (s % 2) * (width - 30) / 2;
		gint y = 12 + (s / 2) * 22;
		cairo_set_source_rgb(cr, colors[s][0], colors[s][1], colors[s][2]);
		cairo_rectangle(cr, x, y + 3, 10, 10);
		cairo_fill(cr);
		chart_text(widget, cr, x + 17, y, insight_tr(series_names[s]));
	}
	for (guint n = 0; n < view->rows->len; n++)
	{
		ReportDay *day = view->rows->pdata[n];
		gint y = 65 + n * 34;
		gint x = 116;
		cairo_set_source_rgb(cr, 0.12, 0.21, 0.33);
		chart_text(widget, cr, 20, y, day->date);
		for (guint s = 0; s < SERIES_COUNT; s++)
		{
			double span = (width - 150.0) * day->counts[s] / maximum;
			cairo_set_source_rgb(cr, colors[s][0], colors[s][1], colors[s][2]);
			cairo_rectangle(cr, s == AI_BATCHES ? 116 : x, y + (s == AI_BATCHES ? 14 : 2), span, 8);
			cairo_fill(cr);
			x += span;
		}
	}
	return FALSE;
}

/* EN: Fill the table and chart from result in object's report window. data is unused.
 * RU: Заполняет таблицу и диаграмму окна object из result. data не используется. */
static void report_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	WorkReport *view = g_object_get_data(object, "work-report");
	gboolean ok = g_task_propagate_boolean(G_TASK(result), NULL);
	if (view->closed)
		return;
	if (!ok)
	{
		gtk_label_set_text(GTK_LABEL(view->status), insight_tr("The local project Git history is unavailable."));
		return;
	}
	view->rows = g_ptr_array_new();
	GHashTableIter iter;
	gpointer row;
	g_hash_table_iter_init(&iter, view->days);
	while (g_hash_table_iter_next(&iter, NULL, &row))
		g_ptr_array_add(view->rows, row);
	g_ptr_array_sort(view->rows, compare_days);
	for (guint n = 0; n < view->rows->len; n++)
	{
		ReportDay *day = view->rows->pdata[n];
		GtkTreeIter item;
		gtk_list_store_insert_with_values(view->table, &item, -1, 0, day->date, 1, day->counts[SAVED],
			2, day->counts[ADDED], 3, day->counts[REMOVED], 4, day->counts[AI_BATCHES], -1);
	}
	const gchar *message = "Local project history. AI batches are counted separately from file operations.";
	if (view->truncated)
		message = "The report shows the latest 500 records per history branch in this period.";
	else if (!view->rows->len)
		message = "No local project activity was recorded for these dates.";
	gtk_label_set_text(GTK_LABEL(view->status), insight_tr(message));
	show_report_files(view, NULL);
	g_ptr_array_sort(view->events, compare_events);
	show_report_journal(view);
	gtk_widget_set_sensitive(view->export, TRUE);
	gtk_widget_set_size_request(view->chart, 480, MAX(120, 69 + (gint)view->rows->len * 34));
	gtk_widget_queue_draw(view->chart);
}

/* EN: Prevent callbacks from using the children of a destroyed window. data is its report.
 * RU: Защищает дочерние элементы закрытого window от фонового callback. data — его отчёт. */
static void report_closed(G_GNUC_UNUSED GtkWidget *window, gpointer data)
{
	WorkReport *view = data;
	view->closed = TRUE;
	g_cancellable_cancel(view->cancel);
}

/* EN: Open the report window for project, with inclusive start and end in local calendar dates.
 * RU: Открывает отчёт проекта project за местные календарные даты от start до end включительно. */
void insight_ai_work_report(const gchar *project, const gchar *start, const gchar *end)
{
	GDateTime *now = g_date_time_new_now_local();
	GDateTime *first = report_date(start, now), *last = report_date(end, now);
	GDateTime *following = last ? g_date_time_add_days(last, 1) : NULL;
	g_date_time_unref(now);
	if (!first || !last || !following || g_date_time_compare(first, last) > 0)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Enter a valid date range using YYYY-MM-DD."));
		g_clear_pointer(&first, g_date_time_unref);
		g_clear_pointer(&last, g_date_time_unref);
		g_clear_pointer(&following, g_date_time_unref);
		return;
	}
	WorkReport *view = g_new0(WorkReport, 1);
	view->directory = insight_project_db_history_path(app->configdir, project);
	view->project = g_strdup(project);
	view->root = project_get_base_path();
	view->cancel = g_cancellable_new();
	gint64 first_time = g_date_time_to_unix(first);
	gint64 last_time = g_date_time_to_unix(following) - 1;
	view->first_time = first_time;
	view->last_time = last_time;
	view->since = g_strdup_printf("--since=@%" G_GINT64_FORMAT, first_time);
	view->until = g_strdup_printf("--until=@%" G_GINT64_FORMAT, last_time);
	gchar *from = g_date_time_format(first, "%Y-%m-%d"), *to = g_date_time_format(last, "%Y-%m-%d");
	view->range = g_strdup_printf("%s — %s", from, to);
	g_free(from);
	g_free(to);
	g_date_time_unref(first);
	g_date_time_unref(last);
	g_date_time_unref(following);
	view->revisions = g_string_chunk_new(4096);
	view->events = g_ptr_array_new_with_free_func(event_free);
	view->days = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, day_free);
	view->files = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);

	GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	view->window = window;
	gtk_widget_set_name(window, "insight-ai-work-report");
	gtk_window_set_title(GTK_WINDOW(window), insight_tr("Project work report"));
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(main_widgets.window));
	gtk_window_set_destroy_with_parent(GTK_WINDOW(window), TRUE);
	gtk_window_set_default_size(GTK_WINDOW(window), 770, 580);
	g_object_set_data_full(G_OBJECT(window), "work-report", view, report_free);
	g_signal_connect(window, "destroy", G_CALLBACK(report_closed), view);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_add(GTK_CONTAINER(window), box);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(view->range), FALSE, FALSE, 6);
	view->status = gtk_label_new(insight_tr("Reading local project history…"));
	gtk_widget_set_name(view->status, "insight-ai-work-report-status");
	gtk_label_set_line_wrap(GTK_LABEL(view->status), TRUE);
	gtk_box_pack_start(GTK_BOX(box), view->status, FALSE, FALSE, 0);
	view->export = gtk_button_new_with_label(insight_tr("Export work report…"));
	gtk_widget_set_name(view->export, "insight-work-report-export");
	gtk_widget_set_sensitive(view->export, FALSE);
	g_signal_connect(view->export, "clicked", G_CALLBACK(save_report), view);
	gtk_box_pack_start(GTK_BOX(box), view->export, FALSE, FALSE, 0);
	view->notebook = gtk_notebook_new();
	gtk_box_pack_start(GTK_BOX(box), view->notebook, TRUE, TRUE, 0);
	GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
	gtk_notebook_append_page(GTK_NOTEBOOK(view->notebook), paned, gtk_label_new(insight_tr("Daily overview")));
	view->table = gtk_list_store_new(5, G_TYPE_STRING, G_TYPE_UINT, G_TYPE_UINT, G_TYPE_UINT, G_TYPE_UINT);
	GtkWidget *table = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view->table));
	gtk_widget_set_name(table, "insight-ai-work-report-table");
	gtk_widget_set_tooltip_text(table, insight_tr("Double-click a date to view its files"));
	g_signal_connect(table, "row-activated", G_CALLBACK(report_day_activated), view);
	for (guint n = 0; n <= SERIES_COUNT; n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(table), -1,
			insight_tr(n ? series_names[n - 1] : "Date"), gtk_cell_renderer_text_new(), "text", n, NULL);
	GtkWidget *table_scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(table_scroll), table);
	gtk_widget_set_size_request(table_scroll, -1, 180);
	gtk_paned_pack1(GTK_PANED(paned), table_scroll, FALSE, FALSE);
	view->chart = gtk_drawing_area_new();
	gtk_widget_set_name(view->chart, "insight-ai-work-report-chart");
	g_signal_connect(view->chart, "draw", G_CALLBACK(draw_chart), view);
	GtkWidget *chart_scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(chart_scroll), view->chart);
	gtk_paned_pack2(GTK_PANED(paned), chart_scroll, TRUE, FALSE);
	gtk_notebook_append_page(GTK_NOTEBOOK(view->notebook), report_file_page(view),
		gtk_label_new(insight_tr("Files in period")));
	gtk_notebook_append_page(GTK_NOTEBOOK(view->notebook), report_journal_page(view),
		gtk_label_new(insight_tr("Activity journal")));
	gtk_notebook_append_page(GTK_NOTEBOOK(view->notebook),
		insight_experiment_runs_page(view->directory, first_time, last_time, NULL),
		gtk_label_new(insight_tr("Experiment checks")));
	gtk_widget_show_all(window);
	GTask *task = g_task_new(window, view->cancel, report_ready, NULL);
	g_task_set_task_data(task, view, NULL);
	g_task_run_in_thread(task, report_worker);
	g_object_unref(task);
}

/* EN: Ask for report dates for the active project, defaulting both to today in local time.
 * RU: Запрашивает даты отчёта по текущему проекту, подставляя сегодняшнюю местную дату. */
void insight_ai_work_report_choose(void)
{
	if (!app->project)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Open a project to view its work report."));
		return;
	}
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Project work report"),
		GTK_WINDOW(main_widgets.window), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Show report"), GTK_RESPONSE_ACCEPT, NULL);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkWidget *grid = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
	gtk_container_set_border_width(GTK_CONTAINER(grid), 12);
	gtk_container_add(GTK_CONTAINER(box), grid);
	GDateTime *now = g_date_time_new_now_local();
	gchar *today = g_date_time_format(now, "%Y-%m-%d");
	g_date_time_unref(now);
	const gchar *labels[] = {"First day (YYYY-MM-DD)", "Last day (YYYY-MM-DD)"};
	GtkWidget *entries[2];
	for (guint n = 0; n < G_N_ELEMENTS(entries); n++)
	{
		entries[n] = gtk_entry_new();
		gtk_entry_set_text(GTK_ENTRY(entries[n]), today);
		gtk_entry_set_activates_default(GTK_ENTRY(entries[n]), TRUE);
		gtk_grid_attach(GTK_GRID(grid), gtk_label_new(insight_tr(labels[n])), 0, n, 1, 1);
		gtk_grid_attach(GTK_GRID(grid), entries[n], 1, n, 1, 1);
	}
	g_free(today);
	gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	gtk_widget_show_all(dialog);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT && app->project)
		insight_ai_work_report(app->project->file_name, gtk_entry_get_text(GTK_ENTRY(entries[0])),
			gtk_entry_get_text(GTK_ENTRY(entries[1])));
	gtk_widget_destroy(dialog);
}
