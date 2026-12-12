/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Show durable automatic AI reports and launch the existing experiment diff review.
 * RU: Показывает отчёты автоматического ИИ и открывает дифф эксперимента. */
#include "geany.h"
#include "app.h"
#include "../insight/core/diff.h"
#include "insight-ai-automatic.h"
#include "insight-ai-investigation.h"
#include "insight-ai-assurance.h"
#include "insight-ai-experiment.h"
#include "insight-ai-language-debug.h"
#include "insight-ai-change-git.h"
#include "insight-diff.h"
#include "../insight/desktop/ai_source_plan.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include "ui_utils.h"
#include <string.h>

enum { TRIAL_NAME, TRIAL_COMMIT, TRIAL_BUILD, TRIAL_GDB, TRIAL_TEST, TRIAL_TIME, TRIAL_CHOSEN,
	TRIAL_REGRESSION, TRIAL_INDEX, TRIAL_COLUMNS };

typedef struct
{
	gchar *project, *root, *directory, *id;
	GKeyFile *record;
	GtkWidget *window, *details, *review, *profile_info, *sources;
	GtkListStore *profile;
	gchar *commit;
} Report;

/* EN: Free the project identity and journal stored in data.
 * RU: Освобождает данные проекта и журнал из data. */
static void free_report(gpointer data)
{
	Report *report = data;
	g_free(report->project);
	g_free(report->root);
	g_free(report->directory);
	g_free(report->id);
	g_free(report->commit);
	g_clear_object(&report->profile);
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

enum { HOT_KIND, HOT_METRIC, HOT_SYMBOL, HOT_LOCATION, HOT_PATH, HOT_LINE, HOT_COLUMNS };

/* EN: Set the text view to value, allowing empty content.
 * RU: Устанавливает value для текстового поля, в том числе пустое. */
static void report_text(GtkWidget *view, const gchar *value)
{
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), value ? value : "", -1);
}

/* EN: Display the bounded profile for group in report, keeping status lines next to the hotspot table.
 * RU: Показывает профиль group в report, оставляя сообщения рядом с таблицей горячих мест. */
static void fill_profile(Report *report, const gchar *group)
{
	gtk_list_store_clear(report->profile);
	gchar *profile = g_key_file_get_string(report->record, group, "profile", NULL);
	gchar **rows = g_strsplit(profile ? profile : "", "\n", -1);
	GString *messages = g_string_new(NULL);
	for (guint n = 0, count = 0; rows[n] && count < 40; n++)
	{
		gchar **cells = g_strsplit(rows[n], "\t", 6);
		if (g_strv_length(cells) == 6 && !strcmp(cells[0], "HOT"))
		{
			guint line = MIN(g_ascii_strtoull(cells[5], NULL, 10), 2000000);
			gchar *location = *cells[4] && line ? g_strdup_printf("%s:%u", cells[4], line) : g_strdup("—");
			gtk_list_store_insert_with_values(report->profile, NULL, -1, HOT_KIND, insight_tr(cells[1]),
				HOT_METRIC, cells[2], HOT_SYMBOL, cells[3], HOT_LOCATION, location,
				HOT_PATH, cells[4], HOT_LINE, line, -1);
			g_free(location);
			count++;
		}
		else if (*rows[n] && messages->len < 1000)
			g_string_append_printf(messages, "%s\n", rows[n]);
		g_strfreev(cells);
	}
	gtk_label_set_text(GTK_LABEL(report->profile_info), messages->len ? messages->str :
		insight_tr(profile ? "Double-click a hotspot with a source location to open the saved code." :
		"No profile was recorded for this revision."));
	g_string_free(messages, TRUE);
	g_strfreev(rows);
	g_free(profile);
}

/* EN: Open immutable source from data's selected commit at the hotspot row path in table.
 * column is unused. Display a read-only text window with the line in view.
 * RU: Открывает неизменный исходник выбранного коммита data по строке path таблицы table.
 * column не используется. Показывает строку в окне только для чтения. */
static void open_hotspot(GtkTreeView *table, GtkTreePath *path, G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer data)
{
	Report *report = data;
	GtkTreeModel *model = gtk_tree_view_get_model(table);
	GtkTreeIter row;
	if (!gtk_tree_model_get_iter(model, &row, path) || !insight_private_git_object_id(report->commit))
		return;
	gchar *relative;
	guint line;
	gtk_tree_model_get(model, &row, HOT_PATH, &relative, HOT_LINE, &line, -1);
	gchar **parts = g_strsplit(relative, "/", -1);
	gboolean valid = line > 0;
	for (guint n = 0; valid && parts[n]; n++)
		valid = insight_ai_source_component_valid(parts[n]);
	g_strfreev(parts);
	gchar *entry = valid ? g_strconcat("files/", relative, NULL) : NULL;
	gchar *source = entry ? insight_ai_change_git_show(report->directory, report->commit, entry) : NULL;
	if (source)
	{
		GtkWidget *dialog = gtk_dialog_new_with_buttons(relative, GTK_WINDOW(report->window),
			GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
		gtk_window_set_default_size(GTK_WINDOW(dialog), 840, 500);
		gtk_widget_set_name(dialog, "insight-ai-automatic-hotspot-source");
		GtkWidget *view = gtk_text_view_new();
		gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
		gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
		report_text(view, source);
		GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
		gtk_container_add(GTK_CONTAINER(scroll), view);
		gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), scroll, TRUE, TRUE, 0);
		g_signal_connect_swapped(dialog, "response", G_CALLBACK(gtk_widget_destroy), dialog);
		gtk_widget_show_all(dialog);
		GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
		GtkTextIter where;
		gtk_text_buffer_get_iter_at_line(buffer, &where, MIN((gint)line, gtk_text_buffer_get_line_count(buffer)) - 1);
		gtk_text_buffer_place_cursor(buffer, &where);
		gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(view), gtk_text_buffer_get_insert(buffer), 0.1, TRUE, 0, 0.35);
	}
	g_free(source);
	g_free(entry);
	g_free(relative);
}

/* EN: Add a read-only tab to tabs under label. Return its text view initialized with value.
 * RU: Добавляет вкладку tabs с подписью label. Возвращает поле только для чтения с value. */
static GtkWidget *report_tab(GtkNotebook *tabs, const gchar *label, const gchar *value)
{
	GtkWidget *view = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
	report_text(view, value);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_notebook_append_page(tabs, scroll, gtk_label_new(insight_tr(label)));
	return view;
}

/* EN: Format sample series for key in group of record into text with its measured min and max.
 * RU: Добавляет в text серию key из group записи record с измеренными минимумом и максимумом. */
static void show_samples(GString *text, GKeyFile *record, const gchar *group, const gchar *key)
{
	gint64 min = G_MAXINT64, max = 0;
	GString *values = g_string_new(NULL);
	for (guint n = 0; n < INSIGHT_AI_BENCHMARK_SAMPLES; n++)
	{
		gchar *name = g_strdup_printf("%s-%u", key, n);
		gint64 time = g_key_file_get_int64(record, group, name, NULL);
		g_free(name);
		if (time <= 0)
			continue;
		min = MIN(min, time);
		max = MAX(max, time);
		g_string_append_printf(values, "%s%.1f", values->len ? ", " : "", time / 1000.0);
	}
	if (values->len)
		g_string_append_printf(text, "%s · %s ms · %s %.1f–%.1f ms\n",
			insight_tr(!strcmp(key, "sample") ? "Measured runs" : "Paired reference runs"),
			values->str, insight_tr("Range"), min / 1000.0, max / 1000.0);
	g_string_free(values, TRUE);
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
	g_free(report->commit);
	report->commit = g_key_file_get_string(report->record, group, "commit", NULL);
	g_string_append_printf(text, "%s · %s\n", insight_tr("Commit"), report->commit ? report->commit : "");
	show_samples(text, report->record, group, "sample");
	show_samples(text, report->record, group, "reference");
	gint64 median = g_key_file_get_int64(report->record, group, "median", NULL);
	gint64 reference = g_key_file_get_int64(report->record, group, "reference-median", NULL);
	if (reference > 0 && median > 0)
		g_string_append_printf(text, "%s · %.1f ms → %.1f ms (%+.1f%%)\n", insight_tr("Paired median"),
			reference / 1000.0, median / 1000.0, (median - reference) * 100.0 / reference);
	fill_profile(report, group);
	gchar *log = g_key_file_get_string(report->record, group, "log", NULL);
	gchar *locations = g_key_file_get_string(report->record, group, "locations", NULL);
	insight_ai_debug_sources_update(report->sources, report->commit, locations);
	g_free(locations);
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

/* EN: Investigate data's selected commit against the original snapshot. button is unused.
 * RU: Исследует выбранный коммит data относительно исходного снимка. button не используется. */
static void investigate_trial(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	Report *report = data;
	gchar *base = g_key_file_get_string(report->record, "run", "base", NULL);
	insight_ai_investigation_show(report->window, report->project, report->root, report->directory,
		report->record, base, report->commit, -1);
	g_free(base);
}

/* EN: Open the checks and trade-offs for data's selected commit. button is unused.
 * RU: Открывает проверки и компромиссы для выбранного коммита data. button не используется. */
static void assurance_trial(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	Report *report = data;
	insight_ai_assurance_show(report->window, report->root, report->directory, report->record, report->commit);
}

/* EN: Start a new assistant from data's selected saved commit. button is unused.
 * RU: Запускает нового помощника на выбранном коммите data. button не используется. */
static void resume_trial(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	Report *report = data;
	gchar *question = g_key_file_get_string(report->record, "run", "question", NULL);
	insight_ai_automatic_resume(report->window, report->project, report->root, report->commit, question);
	g_free(question);
}

/* EN: Resume data's unfinished run with its saved attempt queue. button is unused.
 * RU: Продолжает незавершённый запуск data с сохранённой очередью. button не используется. */
static void resume_saved(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	Report *report = data;
	insight_ai_automatic_resume_checkpoint(report->project, report->root, report->directory,
		report->id, report->record);
}

/* EN: Start a regression search from data's saved recipe. button is unused.
 * RU: Запускает поиск регрессии по сохранённой схеме data. button не используется. */
static void bisect_report(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	Report *report = data;
	insight_ai_automatic_bisect(report->window, report->project, report->root, report->directory,
		report->record, report->commit);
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
			chosen == (gint)n ? insight_tr("Selected") : "", TRIAL_REGRESSION,
			!g_key_file_has_key(record, group, "regression", NULL) ? insight_tr("Not run") :
			g_key_file_get_integer(record, group, "regression", NULL) == 3 && n == 0 ? insight_tr("Reproduced") :
			stage_result(record, group, "regression"), TRIAL_INDEX, n, -1);
		g_free(name);
		g_free(elapsed);
		g_free(short_commit);
		g_free(commit);
		g_free(group);
	}
}

#include "insight-ai-automatic-cases.inc"
#include "insight-ai-automatic-compare.inc"
#include "insight-ai-automatic-compose.inc"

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
	guint count = (guint)CLAMP(g_key_file_get_integer(record, "run", "count", NULL), 0, 4);
	gint chosen = CLAMP(g_key_file_get_integer(record, "run", "selected", NULL), -1, (gint)count - 1);
	Report *report = g_new0(Report, 1);
	report->project = g_strdup(project);
	report->root = g_strdup(root);
	report->directory = g_strdup(directory);
	report->id = g_key_file_get_string(record, "run", "id", NULL);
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
	gboolean incomplete = g_key_file_has_key(record, "run", "complete", NULL) &&
		!g_key_file_get_boolean(record, "run", "complete", NULL);
	const gchar *summary = cancelled ? "Automatic experiment cancelled. Completed trials are saved." :
		incomplete ? "Saved checkpoint of an unfinished run." :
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
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_UINT);
	fill_trials(model, record, count, chosen);
	GtkWidget *table = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
	gtk_widget_set_name(table, "insight-ai-automatic-trials");
	g_object_unref(model);
	const gchar *headers[] = {"Revision", "Commit", "Build", "Debugger", "Test", "Median time", "Outcome", "Regression"};
	for (guint n = 0; n < G_N_ELEMENTS(headers); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(table), -1, insight_tr(headers[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_size_request(scroll, -1, 138);
	gtk_container_add(GTK_CONTAINER(scroll), table);
	gtk_box_pack_start(GTK_BOX(box), scroll, FALSE, TRUE, 0);
	GtkWidget *tabs = gtk_notebook_new();
	gtk_box_pack_start(GTK_BOX(box), tabs, TRUE, TRUE, 0);
	report->details = report_tab(GTK_NOTEBOOK(tabs), "Trial output", NULL);
	report->sources = insight_ai_debug_sources(GTK_WINDOW(window), directory);
	gtk_box_pack_start(GTK_BOX(box), report->sources, FALSE, TRUE, 0);
	gtk_widget_set_name(report->details, "insight-ai-automatic-output");
	gchar *journal = g_key_file_get_string(record, "run", "journal", NULL);
	report_tab(GTK_NOTEBOOK(tabs), "Run journal", journal);
	g_free(journal);
	gchar *regression = g_key_file_get_string(record, "run", "regression-source", NULL);
	if (regression)
		report_tab(GTK_NOTEBOOK(tabs), "Regression test", regression);
	g_free(regression);
	GtkWidget *profile = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	report->profile_info = gtk_label_new("");
	gtk_label_set_line_wrap(GTK_LABEL(report->profile_info), TRUE);
	gtk_box_pack_start(GTK_BOX(profile), report->profile_info, FALSE, FALSE, 0);
	report->profile = gtk_list_store_new(HOT_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_UINT);
	GtkWidget *hotspots = gtk_tree_view_new_with_model(GTK_TREE_MODEL(report->profile));
	gtk_widget_set_name(hotspots, "insight-ai-automatic-hotspots");
	const gchar *headings[] = {"Profile", "Weight", "Function", "Source location"};
	for (guint n = 0; n < G_N_ELEMENTS(headings); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(hotspots), -1, insight_tr(headings[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
	g_signal_connect(hotspots, "row-activated", G_CALLBACK(open_hotspot), report);
	scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), hotspots);
	gtk_box_pack_start(GTK_BOX(profile), scroll, TRUE, TRUE, 0);
	gtk_notebook_append_page(GTK_NOTEBOOK(tabs), profile, gtk_label_new(insight_tr("CPU and memory")));
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(table));
	report->review = gtk_button_new_with_label(insight_tr("Review AI changes"));
	gtk_widget_set_name(report->review, "insight-ai-automatic-review");
	GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(box), actions, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(actions), report->review, FALSE, FALSE, 0);
	GtkWidget *resume = gtk_button_new_with_label(insight_tr("Continue from selected commit"));
	gtk_widget_set_name(resume, "insight-ai-automatic-resume");
	g_signal_connect(resume, "clicked", G_CALLBACK(resume_trial), report);
	gtk_box_pack_start(GTK_BOX(actions), resume, FALSE, FALSE, 0);
	gtk_widget_set_sensitive(resume, count > 0);
	GtkWidget *bisect = gtk_button_new_with_label(insight_tr("Find the first bad commit…"));
	gtk_widget_set_name(bisect, "insight-ai-automatic-bisect");
	g_signal_connect(bisect, "clicked", G_CALLBACK(bisect_report), report);
	gtk_box_pack_start(GTK_BOX(actions), bisect, FALSE, FALSE, 0);
	GtkWidget *investigate = gtk_button_new_with_label(insight_tr("Investigate saved revisions…"));
	gtk_widget_set_name(investigate, "insight-ai-automatic-investigate");
	g_signal_connect(investigate, "clicked", G_CALLBACK(investigate_trial), report);
	gtk_box_pack_start(GTK_BOX(actions), investigate, FALSE, FALSE, 0);
	GtkWidget *assurance = gtk_button_new_with_label(insight_tr("Checks and trade-offs"));
	gtk_widget_set_name(assurance, "insight-ai-automatic-assurance");
	g_signal_connect(assurance, "clicked", G_CALLBACK(assurance_trial), report);
	gtk_widget_set_halign(assurance, GTK_ALIGN_START);
	gtk_box_pack_start(GTK_BOX(box), assurance, FALSE, FALSE, 0);
	if (incomplete && report->id)
	{
		GtkWidget *checkpoint = gtk_button_new_with_label(insight_tr("Resume saved checkpoint"));
		gtk_widget_set_name(checkpoint, "insight-ai-automatic-checkpoint-resume");
		g_signal_connect(checkpoint, "clicked", G_CALLBACK(resume_saved), report);
		gtk_box_pack_start(GTK_BOX(actions), checkpoint, FALSE, FALSE, 0);
	}
	if (count > 1)
	{
		GtkWidget *compare = gtk_button_new_with_label(insight_tr("Compare automatic trials"));
		gtk_widget_set_name(compare, "insight-ai-automatic-compare");
		g_object_set_data(G_OBJECT(compare), "trial-selection", selection);
		g_signal_connect(compare, "clicked", G_CALLBACK(compare_trials), report);
		gtk_box_pack_start(GTK_BOX(actions), compare, FALSE, FALSE, 0);
		GtkWidget *compose = gtk_button_new_with_label(insight_tr("Assemble trial fragments…"));
		gtk_widget_set_name(compose, "insight-ai-automatic-compose");
		g_signal_connect(compose, "clicked", G_CALLBACK(compose_trials), report);
		gtk_box_pack_start(GTK_BOX(actions), compose, FALSE, FALSE, 0);
	}
	g_object_set_data(G_OBJECT(report->review), "trial-selection", selection);
	g_signal_connect(report->review, "clicked", G_CALLBACK(review_trial), report);
	g_signal_connect(selection, "changed", G_CALLBACK(select_trial), report);
	GtkTreePath *path = gtk_tree_path_new_from_indices(MAX(0, chosen), -1);
	gtk_tree_selection_select_path(selection, path);
	gtk_tree_path_free(path);
	gtk_widget_show_all(window);
}
