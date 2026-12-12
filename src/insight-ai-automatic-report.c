/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Show durable automatic AI reports and launch the existing experiment diff review.
 * RU: Показывает отчёты автоматического ИИ и открывает дифф эксперимента. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include "insight-ai-experiment.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include "ui_utils.h"

enum { TRIAL_NAME, TRIAL_COMMIT, TRIAL_BUILD, TRIAL_GDB, TRIAL_TEST, TRIAL_TIME, TRIAL_CHOSEN,
	TRIAL_INDEX, TRIAL_COLUMNS };

typedef struct
{
	gchar *project, *root, *directory;
	GKeyFile *record;
	GtkWidget *window, *details, *review;
} Report;

/* EN: Free the project identity and journal stored in data.
 * RU: Освобождает данные проекта и журнал из data. */
static void free_report(gpointer data)
{
	Report *report = data;
	g_free(report->project);
	g_free(report->root);
	g_free(report->directory);
	g_key_file_unref(report->record);
	g_free(report);
}

/* EN: Resolve id to its complete run in directory, returning the owned journal or NULL.
 * RU: Находит полный запуск id из directory и возвращает журнал либо NULL. */
static GKeyFile *load_report(const gchar *directory, const gchar *id)
{
	GKeyFile *record = insight_experiment_load(directory, "automatic-runs", id);
	if (!record)
	{
		GKeyFile *link = insight_experiment_load(directory, "automatic-links", id);
		if (link)
		{
			gchar *run = g_key_file_get_string(link, "run", "id", NULL);
			record = insight_experiment_load(directory, "automatic-runs", run);
			g_free(run);
			g_key_file_unref(link);
		}
	}
	return record;
}

/* EN: Read the selected trial group's name from selection, returning NULL with no selection.
 * RU: Читает группу выбранной попытки из selection либо возвращает NULL. */
static gchar *selected_trial(GtkTreeSelection *selection)
{
	GtkTreeModel *model;
	GtkTreeIter row;
	if (!gtk_tree_selection_get_selected(selection, &model, &row))
		return NULL;
	guint index;
	gtk_tree_model_get(model, &row, TRIAL_INDEX, &index, -1);
	return g_strdup_printf("trial-%u", index);
}

/* EN: Show details of selection in data, including all measured samples and process output.
 * RU: Показывает в data подробности selection, включая отдельные замеры и вывод процессов. */
static void select_trial(GtkTreeSelection *selection, gpointer data)
{
	Report *report = data;
	gchar *group = selected_trial(selection);
	if (!group)
		return;
	GString *text = g_string_new(NULL);
	const gchar *fields[] = {"question", "cwd", "build", "test", "executable", "arguments", "benchmark"};
	const gchar *labels[] = {"Request", "Working directory", "Build", "Test", "Executable", "Program arguments", "Benchmark"};
	for (guint n = 0; n < G_N_ELEMENTS(fields); n++)
	{
		gchar *value = g_key_file_get_string(report->record, "run", fields[n], NULL);
		if (value && *value)
			g_string_append_printf(text, "%s · %s\n", insight_tr(labels[n]), value);
		g_free(value);
	}
	gchar *commit = g_key_file_get_string(report->record, group, "commit", NULL);
	g_string_append_printf(text, "%s · %s\n", insight_tr("Commit"), commit ? commit : "");
	g_free(commit);
	for (guint n = 0; n < INSIGHT_AI_BENCHMARK_SAMPLES; n++)
	{
		gchar *sample = g_strdup_printf("sample-%u", n);
		gint64 time = g_key_file_get_int64(report->record, group, sample, NULL);
		g_free(sample);
		if (time > 0)
			g_string_append_printf(text, "%s %u · %.1f ms\n", insight_tr("Sample"), n + 1, time / 1000.0);
	}
	gchar *log = g_key_file_get_string(report->record, group, "log", NULL);
	if (log && *log)
		g_string_append_printf(text, "\n%s", log);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(report->details)), text->str, -1);
	gtk_widget_set_sensitive(report->review, g_key_file_get_boolean(report->record, group, "review", NULL));
	g_string_free(text, TRUE);
	g_free(log);
	g_free(group);
}

/* EN: Open the AI review of data's trial selected by button. It compares with the initial snapshot.
 * RU: Открывает правки ИИ выбранной через button попытки из data. Сравнение идёт с исходным снимком. */
static void review_trial(GtkButton *button, gpointer data)
{
	Report *report = data;
	GtkTreeSelection *selection = g_object_get_data(G_OBJECT(button), "trial-selection");
	gchar *group = selected_trial(selection);
	if (!group)
		return;
	gchar *id = g_key_file_get_string(report->record, group, "id", NULL);
	if (id)
		insight_ai_experiment_show(report->window, report->project, report->root, report->directory, id, FALSE);
	g_free(id);
	g_free(group);
}

/* EN: Return a translated outcome for key in one trial group of record.
 * RU: Возвращает переведённый результат key для группы попытки group из record. */
static const gchar *stage_result(GKeyFile *record, const gchar *group, const gchar *key)
{
	switch (g_key_file_get_integer(record, group, key, NULL))
	{
		case -3: return insight_tr("Timed out");
		case -2: return insight_tr("Not run");
		case -1: return insight_tr("Stopped");
		case 0: return insight_tr("Passed");
		default: return insight_tr("Failed");
	}
}

/* EN: Populate table with saved outcomes from record. count and chosen refer to its trial rows.
 * RU: Наполняет table сохранёнными результатами record. count и chosen относятся к строкам попыток. */
static void fill_trials(GtkListStore *table, GKeyFile *record, guint count, gint chosen)
{
	for (guint n = 0; n < count; n++)
	{
		gchar *group = g_strdup_printf("trial-%u", n);
		gchar *commit = g_key_file_get_string(record, group, "commit", NULL);
		gchar *short_commit = g_strndup(commit ? commit : "", 12);
		gint64 median = g_key_file_get_int64(record, group, "median", NULL);
		gchar *elapsed = median > 0 ? g_strdup_printf("%.1f ms", median / 1000.0) : g_strdup("—");
		gchar *name = n ? g_strdup_printf(insight_tr("Attempt %u"), n) : g_strdup(insight_tr("Baseline revision"));
		gtk_list_store_insert_with_values(table, NULL, -1, TRIAL_NAME, name, TRIAL_COMMIT, short_commit,
			TRIAL_BUILD, stage_result(record, group, "build"), TRIAL_GDB, stage_result(record, group, "gdb"),
			TRIAL_TEST, stage_result(record, group, "test"), TRIAL_TIME, elapsed, TRIAL_CHOSEN,
			chosen == (gint)n ? insight_tr("Selected") : "", TRIAL_INDEX, n, -1);
		g_free(name);
		g_free(elapsed);
		g_free(short_commit);
		g_free(commit);
		g_free(group);
	}
}

/* EN: Display the saved automation run for id from directory under parent. project/root identify the review target.
 * RU: Показывает сохранённый автоматический сеанс id из directory в окне parent. project/root задают проект. */
void insight_ai_automatic_report(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, const gchar *id)
{
	GKeyFile *record = load_report(directory, id);
	if (!record)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("This experiment has no automatic AI report."));
		return;
	}
	guint count = (guint)CLAMP(g_key_file_get_integer(record, "run", "count", NULL), 1, 4);
	gint chosen = CLAMP(g_key_file_get_integer(record, "run", "selected", NULL), -1, (gint)count - 1);
	Report *report = g_new0(Report, 1);
	report->project = g_strdup(project);
	report->root = g_strdup(root);
	report->directory = g_strdup(directory);
	report->record = record;
	GtkWidget *window = report->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(window, "insight-ai-automatic-report");
	gtk_window_set_title(GTK_WINDOW(window), insight_tr("Automatic AI report"));
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
	gtk_window_set_default_size(GTK_WINDOW(window), 970, 580);
	g_object_set_data_full(G_OBJECT(window), "automatic-report", report, free_report);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	gtk_container_add(GTK_CONTAINER(window), box);
	gboolean cancelled = g_key_file_get_boolean(record, "run", "cancelled", NULL);
	const gchar *summary = cancelled ? "Automatic experiment cancelled. Completed trials are saved." :
		chosen > 0 ? "A verified candidate is ready for review." :
		chosen == 0 ? "The baseline remains selected." : "No candidate passed the configured checks.";
	GtkWidget *status = gtk_label_new(insight_tr(summary));
	gtk_widget_set_name(status, "insight-ai-automatic-result");
	gtk_box_pack_start(GTK_BOX(box), status, FALSE, FALSE, 4);
	gchar *message = g_key_file_get_string(record, "run", "message", NULL);
	if (message && *message)
	{
		GtkWidget *notice = gtk_label_new(message);
		gtk_label_set_line_wrap(GTK_LABEL(notice), TRUE);
		gtk_label_set_max_width_chars(GTK_LABEL(notice), 100);
		gtk_box_pack_start(GTK_BOX(box), notice, FALSE, FALSE, 0);
	}
	g_free(message);
	GtkListStore *model = gtk_list_store_new(TRIAL_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_UINT);
	fill_trials(model, record, count, chosen);
	GtkWidget *table = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
	gtk_widget_set_name(table, "insight-ai-automatic-trials");
	g_object_unref(model);
	const gchar *headers[] = {"Revision", "Commit", "Build", "GDB", "Test", "Median time", "Outcome"};
	for (guint n = 0; n < G_N_ELEMENTS(headers); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(table), -1, insight_tr(headers[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_size_request(scroll, -1, 138);
	gtk_container_add(GTK_CONTAINER(scroll), table);
	gtk_box_pack_start(GTK_BOX(box), scroll, FALSE, TRUE, 0);
	report->details = gtk_text_view_new();
	gtk_widget_set_name(report->details, "insight-ai-automatic-output");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(report->details), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(report->details), TRUE);
	scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), report->details);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(table));
	report->review = gtk_button_new_with_label(insight_tr("Review AI changes"));
	gtk_widget_set_name(report->review, "insight-ai-automatic-review");
	gtk_box_pack_start(GTK_BOX(box), report->review, FALSE, FALSE, 0);
	g_object_set_data(G_OBJECT(report->review), "trial-selection", selection);
	g_signal_connect(report->review, "clicked", G_CALLBACK(review_trial), report);
	g_signal_connect(selection, "changed", G_CALLBACK(select_trial), report);
	GtkTreePath *path = gtk_tree_path_new_from_indices(MAX(0, chosen), -1);
	gtk_tree_selection_select_path(selection, path);
	gtk_tree_path_free(path);
	gtk_widget_show_all(window);
}
