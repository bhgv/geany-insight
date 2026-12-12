/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Browse independent automatic runs and compare their measured time, memory and environments.
 * RU: Показывает независимые запуски автоматики и сравнивает время, память и окружения. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include <string.h>

enum { OPEN_REPORT = 1, COMPARE_REPORTS, SEARCH_BISECT };

typedef struct
{
	gchar *id, *label;
	GKeyFile *record;
	gint64 time;
} SavedRun;

typedef struct
{
	guint64 values[2][2];
} RunChart;

/* EN: Release data's saved run entry and keyfile.
 * RU: Освобождает запись запуска data и её настройки. */
static void free_run(gpointer data)
{
	SavedRun *run = data;
	g_free(run->id);
	g_free(run->label);
	g_key_file_unref(run->record);
	g_free(run);
}

/* EN: Order a and b by recorded time newest first.
 * RU: Сортирует a и b по времени записи, новые первыми. */
static gint newest(gconstpointer a, gconstpointer b)
{
	const SavedRun *left = *(SavedRun *const *)a, *right = *(SavedRun *const *)b;
	return (right->time > left->time) - (right->time < left->time);
}

/* EN: Return saved automatic reports in directory with local time and request labels.
 * RU: Возвращает отчёты автоматики из directory с местным временем и подписями запросов. */
static GPtrArray *list_runs(const gchar *directory)
{
	GPtrArray *ids = insight_experiment_records(directory, "automatic-runs");
	GPtrArray *runs = g_ptr_array_new_with_free_func(free_run);
	for (guint n = 0; n < ids->len; n++)
	{
		GKeyFile *record = insight_experiment_load(directory, "automatic-runs", ids->pdata[n]);
		if (!record)
			continue;
		SavedRun *run = g_new0(SavedRun, 1);
		run->id = g_strdup(ids->pdata[n]);
		run->record = record;
		run->time = g_key_file_get_int64(record, "run", "started", NULL);
		GDateTime *time = run->time > 0 ? g_date_time_new_from_unix_local(run->time / G_TIME_SPAN_SECOND) : NULL;
		gchar *date = time ? g_date_time_format(time, "%Y-%m-%d %H:%M") : g_strndup(run->id, 8);
		gchar *request = g_key_file_get_string(record, "run", "question", NULL);
		gchar *first = request ? g_utf8_substring(request, 0, MIN(90, g_utf8_strlen(request, -1))) : g_strdup("");
		run->label = g_strdup_printf("%s · %s%s", date, g_strdelimit(first, "\n\r\t", ' '),
			g_key_file_get_boolean(record, "run", "complete", NULL) ? "" : insight_tr(" · unfinished"));
		g_free(first);
		g_free(request);
		g_free(date);
		g_clear_pointer(&time, g_date_time_unref);
		g_ptr_array_add(runs, run);
	}
	g_ptr_array_unref(ids);
	g_ptr_array_sort(runs, newest);
	return runs;
}

/* EN: Get the chosen run's trial group, or its last recorded attempt when none passed.
 * RU: Возвращает группу выбранной попытки run либо последнюю записанную при отсутствии успешной. */
static gchar *final_group(const SavedRun *run)
{
	gint chosen = g_key_file_get_integer(run->record, "run", "selected", NULL);
	gint count = g_key_file_get_integer(run->record, "run", "count", NULL);
	return g_strdup_printf("trial-%d", MAX(0, chosen >= 0 ? chosen : count - 1));
}

/* EN: Draw two normalized bar pairs from chart in area. Each row has an independent scale.
 * RU: Рисует в area две пары полос chart. У каждой строки своя шкала. */
static gboolean draw_chart(GtkWidget *area, cairo_t *cr, gpointer data)
{
	RunChart *chart = data;
	const gchar *captions[] = {"Median time", "Peak heap"};
	gdouble width = MAX(80, gtk_widget_get_allocated_width(area) - 36);
	cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 13);
	for (guint row = 0; row < 2; row++)
	{
		cairo_set_source_rgb(cr, 0.26, 0.40, 0.58);
		cairo_move_to(cr, 12, 17 + 65 * row);
		cairo_show_text(cr, insight_tr(captions[row]));
		guint64 max = MAX(chart->values[row][0], chart->values[row][1]);
		for (guint side = 0; side < 2 && max; side++)
		{
			cairo_set_source_rgb(cr, side ? 0.22 : 0.30, side ? 0.59 : 0.44, side ? 0.42 : 0.73);
			cairo_rectangle(cr, 12, 24 + row * 65 + side * 16,
				width * (gdouble)chart->values[row][side] / max, 12);
			cairo_fill(cr);
		}
	}
	return FALSE;
}

/* EN: Return a concise statement of whether key was captured and matches between a and b.
 * RU: Сообщает, записан ли key в a и b и совпадают ли значения. */
static const gchar *comparison(GKeyFile *a, GKeyFile *b, const gchar *key)
{
	gchar *left = g_key_file_get_string(a, "run", key, NULL);
	gchar *right = g_key_file_get_string(b, "run", key, NULL);
	const gchar *text = left && right ? (!strcmp(left, right) ? "Match" : "Differ") : "Unavailable";
	g_free(left);
	g_free(right);
	return insight_tr(text);
}

/* EN: Show independent runs a and b under parent with labels, measured values and environment details.
 * RU: Показывает независимые запуски a и b в parent с подписями, замерами и окружениями. */
static void show_run_comparison(GtkWidget *parent, const SavedRun *a, const SavedRun *b)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Compare independent AI runs"),
		GTK_WINDOW(parent), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_widget_set_name(dialog, "insight-ai-independent-runs");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 900, 590);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gchar *groups[] = {final_group(a), final_group(b)};
	gchar *first_matrix = g_key_file_get_string(a->record, groups[0], "matrix-environment", NULL);
	gchar *second_matrix = g_key_file_get_string(b->record, groups[1], "matrix-environment", NULL);
	gboolean mixed = g_key_file_get_boolean(a->record, "run", "environment-changed", NULL) ||
		g_key_file_get_boolean(b->record, "run", "environment-changed", NULL) ||
		g_strcmp0(first_matrix, second_matrix);
	gchar *first_regression = g_key_file_get_string(a->record, "run", "regression-sha", NULL);
	gchar *second_regression = g_key_file_get_string(b->record, "run", "regression-sha", NULL);
	const gchar *inputs = g_strcmp0(first_regression, second_regression) ? insight_tr("Differ") :
		comparison(a->record, b->record, "recipe-sha");
	g_free(first_regression);
	g_free(second_regression);
	gchar *match = g_strdup_printf("%s · %s      %s · %s", insight_tr("Run inputs"),
		inputs, insight_tr("Recorded environment"),
		mixed ? insight_tr("Differ") : comparison(a->record, b->record, "environment-sha"));
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(match), FALSE, FALSE, 8);
	g_free(match);
	RunChart chart = {{{0}}};
	const SavedRun *runs[] = {a, b};
	GtkWidget *columns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
	gtk_box_pack_start(GTK_BOX(box), columns, TRUE, TRUE, 0);
	for (guint n = 0; n < 2; n++)
	{
		const gchar *group = groups[n];
		chart.values[0][n] = g_key_file_get_uint64(runs[n]->record, group, "median", NULL);
		chart.values[1][n] = g_key_file_get_uint64(runs[n]->record, group, "peak-heap", NULL);
		gchar *commit = g_key_file_get_string(runs[n]->record, group, "commit", NULL);
		gchar *environment = g_key_file_get_string(runs[n]->record, "run", "environment", NULL);
		gchar *time = chart.values[0][n] ? g_strdup_printf("%.2f ms", chart.values[0][n] / 1000.) : g_strdup("—");
		gchar *heap = chart.values[1][n] ? g_format_size(chart.values[1][n]) : g_strdup("—");
		gchar *content = g_strdup_printf("%s · %s\n%s · %.12s\n%s · %s\n%s · %s\n\n%s\n%s",
			insight_tr(n ? "Second revision" : "First revision"), runs[n]->label,
			insight_tr("Commit"), commit ? commit : "—", insight_tr("Median time"), time,
			insight_tr("Peak heap"), heap, environment ? environment : "",
			n ? (second_matrix ? second_matrix : "") : (first_matrix ? first_matrix : ""));
		GtkWidget *view = gtk_text_view_new();
		gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
		gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
		gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
		gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), content, -1);
		GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
		gtk_container_add(GTK_CONTAINER(scroll), view);
		gtk_box_pack_start(GTK_BOX(columns), scroll, TRUE, TRUE, 0);
		g_free(commit);
		g_free(environment);
		g_free(time);
		g_free(heap);
		g_free(content);
	}
	GtkWidget *plot = gtk_drawing_area_new();
	gtk_widget_set_size_request(plot, -1, 138);
	g_signal_connect(plot, "draw", G_CALLBACK(draw_chart), &chart);
	gtk_box_pack_start(GTK_BOX(box), plot, FALSE, TRUE, 4);
	gtk_widget_show_all(dialog);
	gtk_dialog_run(GTK_DIALOG(dialog));
	gtk_widget_destroy(dialog);
	g_free(groups[0]);
	g_free(groups[1]);
	g_free(first_matrix);
	g_free(second_matrix);
}

/* EN: Open the saved-run catalog for project/root and route the selected actions from directory.
 * RU: Открывает каталог project/root и выполняет выбранные действия из directory. */
void insight_ai_automatic_catalog(GtkWidget *parent, const gchar *project, const gchar *root, const gchar *directory)
{
	GPtrArray *runs = list_runs(directory);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Saved AI runs…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE,
		insight_tr("Open report"), OPEN_REPORT, insight_tr("Compare runs"), COMPARE_REPORTS,
		insight_tr("Find the first bad commit…"), SEARCH_BISECT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-run-catalog");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 760, -1);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkWidget *choices[] = {gtk_combo_box_text_new(), gtk_combo_box_text_new()};
	for (guint n = 0; n < G_N_ELEMENTS(choices); n++)
	{
		gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr(n ? "Run to compare" : "Saved run")), FALSE, FALSE, 6);
		gtk_box_pack_start(GTK_BOX(box), choices[n], FALSE, FALSE, 6);
		for (guint k = 0; k < runs->len; k++)
		{
			SavedRun *run = runs->pdata[k];
			gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(choices[n]), run->label);
		}
		gtk_combo_box_set_active(GTK_COMBO_BOX(choices[n]), n);
	}
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), OPEN_REPORT, runs->len > 0);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), COMPARE_REPORTS, runs->len > 1);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), SEARCH_BISECT, runs->len > 0);
	gtk_widget_show_all(dialog);
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(dialog))) > 0)
	{
		gint first = gtk_combo_box_get_active(GTK_COMBO_BOX(choices[0]));
		gint second = gtk_combo_box_get_active(GTK_COMBO_BOX(choices[1]));
		if (first < 0)
			continue;
		SavedRun *run = runs->pdata[first];
		if (response == COMPARE_REPORTS && second >= 0 && second != first)
			show_run_comparison(dialog, run, runs->pdata[second]);
		else if (response == SEARCH_BISECT)
			insight_ai_automatic_bisect(dialog, project, root, directory, run->record, NULL);
		else if (response == OPEN_REPORT)
		{
			gtk_widget_destroy(dialog);
			insight_ai_automatic_report(parent, project, root, directory, run->id);
			g_ptr_array_unref(runs);
			return;
		}
	}
	gtk_widget_destroy(dialog);
	g_ptr_array_unref(runs);
}
