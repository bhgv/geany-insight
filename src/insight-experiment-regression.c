/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Replay a stored check chronologically to identify its first failing revision.
 * RU: Повторяет сохранённую проверку по порядку, чтобы найти первый сбой в истории. */
#include "geany.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-git.h"
#include "insight-experiment-advanced.h"
#include "insight-experiment-run.h"
#include "insight-i18n.h"
#include "ui_utils.h"

enum { REGRESSION_LIMIT = 128 };

typedef struct
{
	gchar *directory, *experiment, *command, *subdir, *good, *bad, *good_id;
	gchar *found, *found_id, *stopped, *reason, *output;
	GString *timeline;
} Regression;

/* EN: Release a regression scan in data and its owned inputs and findings.
 * RU: Освобождает поиск регрессии data с параметрами и результатами. */
static void free_regression(gpointer data)
{
	Regression *scan = data;
	g_free(scan->directory);
	g_free(scan->experiment);
	g_free(scan->command);
	g_free(scan->subdir);
	g_free(scan->good);
	g_free(scan->bad);
	g_free(scan->good_id);
	g_free(scan->found);
	g_free(scan->found_id);
	g_free(scan->stopped);
	g_free(scan->reason);
	g_free(scan->output);
	g_string_free(scan->timeline, TRUE);
	g_free(scan);
}

/* EN: Return whether status represents a recorded program failure usable as an endpoint.
 * Shell setup and command lookup failures cannot establish a regression.
 * RU: Проверяет, годится ли status как зафиксированный сбой для границы поиска.
 * Ошибки запуска и поиска команды не подтверждают регрессию. */
static gboolean failed_check(gint status)
{
	return status > 0 && status < 125;
}

/* EN: Return the bounded first-parent chain from bad in directory.
 * RU: Возвращает ограниченную цепочку первых родителей bad из directory. */
static gchar **regression_chain(const gchar *directory, const gchar *bad)
{
	if (!insight_private_git_object_id(bad))
		return NULL;
	const gchar *args[] = {"rev-list", "--first-parent", "--max-count=129", bad, NULL};
	gchar *text = insight_private_git_run(directory, args, NULL);
	gchar **revisions = text ? g_strsplit(g_strchomp(text), "\n", -1) : NULL;
	g_free(text);
	return revisions;
}

/* EN: Return first-parent revisions from bad back to good in directory, or NULL for a gap or limit.
 * RU: Возвращает цепочку первых родителей от bad до good в directory либо NULL при разрыве или лимите. */
static gchar **regression_revisions(const gchar *directory, const gchar *good, const gchar *bad)
{
	if (!insight_private_git_object_id(good) || !g_strcmp0(good, bad))
		return NULL;
	gchar **revisions = regression_chain(directory, bad);
	if (!revisions)
		return NULL;
	for (guint n = 1; revisions[n] && n <= REGRESSION_LIMIT; n++)
		if (!g_strcmp0(revisions[n], good))
		{
			for (guint k = n; revisions[k]; k++)
				g_free(revisions[k]);
			revisions[n] = NULL;
			return revisions;
		}
	g_strfreev(revisions);
	return NULL;
}

/* EN: Replay scan from data in task with cancel. The first failing check finishes the search.
 * object is unused. Chronological replay also works when a later commit had fixed an earlier failure.
 * RU: Повторяет проверки data в task с отменой cancel до первого сбоя. object не используется.
 * Порядок учитывает случаи, когда более поздний коммит исправил ранний сбой. */
static void regression_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	Regression *scan = data;
	gchar **revisions = regression_revisions(scan->directory, scan->good, scan->bad);
	if (!revisions)
		scan->reason = g_strdup("Choose a passing ancestor within 128 commits on the first-parent history.");
	else
	{
		gchar *previous = g_strdup(scan->good_id);
		g_string_append_printf(scan->timeline, "%.12s · %s\n", scan->good, insight_tr("Passed"));
		for (guint n = g_strv_length(revisions); n > 0 && !g_cancellable_is_cancelled(cancel); n--)
		{
			const gchar *revision = revisions[n - 1];
			InsightExperimentCheck check = insight_experiment_execute(scan->directory, scan->experiment, revision,
				scan->command, scan->subdir, previous, cancel);
			g_string_append_printf(scan->timeline, "%.12s · %s (%d)\n", revision,
				insight_tr(check.status == 0 ? "Passed" : failed_check(check.status) ? "Failed" : "Stopped"),
				check.status);
			g_free(previous);
			previous = g_strdup(check.id);
			if (failed_check(check.status) && check.recorded)
			{
				scan->found = g_strdup(revision);
				scan->found_id = g_strdup(check.id);
			}
			else if (check.status != 0 || !check.recorded)
				scan->stopped = g_strdup(revision);
			if (scan->found || scan->stopped)
				scan->output = g_steal_pointer(&check.output);
			insight_experiment_check_clear(&check);
			if (scan->found || scan->stopped)
				break;
		}
		g_free(previous);
		g_strfreev(revisions);
	}
	g_task_return_boolean(task, TRUE);
}

/* EN: Debug the discovered run associated with button and directory in data.
 * RU: Запускает отладку найденной проверки из button с каталогом data. */
static void debug_first_failure(GtkButton *button, gpointer data)
{
	const gchar *id = g_object_get_data(G_OBJECT(button), "regression-check-id");
	insight_experiment_debug_check(gtk_widget_get_toplevel(GTK_WIDGET(button)), data, id);
}

/* EN: Publish the timeline and final check log from result to object. data is unused.
 * RU: Показывает в object хронологию и вывод завершившей проверки из result. data не используется. */
static void regression_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	Regression *scan = g_task_get_task_data(G_TASK(result));
	g_task_propagate_boolean(G_TASK(result), NULL);
	if (g_object_get_data(object, "regression-closed"))
		return;
	GtkLabel *label = g_object_get_data(object, "regression-status");
	GtkTextBuffer *buffer = g_object_get_data(object, "regression-output");
	gchar *status = scan->found ? g_strdup_printf(insight_tr("First failing revision %.12s"), scan->found) :
		scan->stopped ? g_strdup_printf(insight_tr("Could not classify revision %.12s"), scan->stopped) :
		g_strdup(insight_tr(scan->reason ? scan->reason :
			g_cancellable_is_cancelled(g_task_get_cancellable(G_TASK(result))) ? "Stopped" :
			"The stored failure did not reproduce."));
	gtk_label_set_text(label, status);
	g_free(status);
	if (scan->output)
		g_string_append_printf(scan->timeline, "\n%s", scan->output);
	gtk_text_buffer_set_text(buffer, scan->timeline->str, -1);
	if (scan->found_id)
	{
		GtkWidget *button = gtk_button_new_with_label(insight_tr("Debug saved check…"));
		gtk_widget_set_name(button, "insight-regression-debug");
		g_object_set_data_full(G_OBJECT(button), "regression-check-id", g_strdup(scan->found_id), g_free);
		g_object_set_data_full(G_OBJECT(button), "regression-directory", g_strdup(scan->directory), g_free);
		g_signal_connect(button, "clicked", G_CALLBACK(debug_first_failure),
			g_object_get_data(G_OBJECT(button), "regression-directory"));
		gtk_box_pack_start(GTK_BOX(gtk_bin_get_child(GTK_BIN(object))), button, FALSE, FALSE, 6);
		gtk_widget_show(button);
	}
}

/* EN: Mark window closed and stop the revision replay using cancel.
 * RU: Отмечает window закрытым и прекращает перебор коммитов через cancel. */
static void close_regression(GtkWidget *window, gpointer cancel)
{
	g_object_set_data(G_OBJECT(window), "regression-closed", GINT_TO_POINTER(1));
	g_cancellable_cancel(cancel);
}

/* EN: Start owned scan and display progress in a cancellable GTK window attached to parent.
 * RU: Запускает переданный во владение scan, показывает ход в закрываемом окне parent. */
static void launch_regression(GtkWidget *parent, Regression *scan)
{
	GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(window, "insight-experiment-regression");
	gtk_window_set_title(GTK_WINDOW(window), insight_tr("Find first failing revision…"));
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
	gtk_window_set_default_size(GTK_WINDOW(window), 800, 480);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_add(GTK_CONTAINER(window), box);
	GtkWidget *status = gtk_label_new(insight_tr("Replaying the check in commit order…"));
	gtk_widget_set_name(status, "insight-regression-status");
	gtk_label_set_selectable(GTK_LABEL(status), TRUE);
	gtk_box_pack_start(GTK_BOX(box), status, FALSE, FALSE, 8);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *text = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(text), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(text), TRUE);
	gtk_container_add(GTK_CONTAINER(scroll), text);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	g_object_set_data(G_OBJECT(window), "regression-status", status);
	g_object_set_data(G_OBJECT(window), "regression-output", gtk_text_view_get_buffer(GTK_TEXT_VIEW(text)));
	GCancellable *cancel = g_cancellable_new();
	g_object_set_data_full(G_OBJECT(window), "regression-cancel", cancel, g_object_unref);
	g_signal_connect(window, "destroy", G_CALLBACK(close_regression), cancel);
	GTask *task = g_task_new(window, cancel, regression_ready, NULL);
	g_task_set_task_data(task, scan, free_regression);
	gtk_widget_show_all(window);
	g_task_run_in_thread(task, regression_worker);
	g_object_unref(task);
}

typedef struct
{
	gchar *id;
	gint64 time;
} PassingCheck;

/* EN: Release baseline data and its saved check identifier.
 * RU: Освобождает сведения об исходной проверке data и её идентификатор. */
static void free_passing_check(gpointer data)
{
	PassingCheck *check = data;
	g_free(check->id);
	g_free(check);
}

/* EN: Add eligible passing checks from scan's directory to combo in nearest-ancestor order.
 * RU: Добавляет в combo успешные проверки из каталога scan в порядке ближайших предков. */
static void passing_checks(Regression *scan, GtkComboBoxText *combo)
{
	gchar **chain = regression_chain(scan->directory, scan->bad);
	if (!chain)
		return;
	GHashTable *found = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_passing_check);
	GPtrArray *ids = insight_experiment_records(scan->directory, "checks");
	for (guint n = 0; n < ids->len; n++)
	{
		const gchar *id = ids->pdata[n];
		GKeyFile *record = insight_experiment_load(scan->directory, "checks", id);
		if (!record)
			continue;
		gchar *command = g_key_file_get_string(record, "run", "command", NULL);
		gchar *subdir = g_key_file_get_string(record, "run", "subdir", NULL);
		gchar *commit = g_key_file_get_string(record, "run", "commit", NULL);
		if (g_key_file_has_key(record, "run", "status", NULL) &&
			!g_key_file_get_integer(record, "run", "status", NULL) && !g_strcmp0(command, scan->command) &&
			!g_strcmp0(subdir, scan->subdir) && commit && g_strv_contains((const gchar *const *)chain, commit))
		{
			gint64 time = g_key_file_get_int64(record, "run", "time-us", NULL);
			if (!time)
				time = g_key_file_get_int64(record, "run", "time", NULL) * G_USEC_PER_SEC;
			const PassingCheck *previous = g_hash_table_lookup(found, commit);
			if (!previous || time > previous->time)
			{
				PassingCheck *check = g_new0(PassingCheck, 1);
				check->id = g_strdup(id);
				check->time = time;
				g_hash_table_replace(found, g_steal_pointer(&commit), check);
			}
		}
		g_free(command);
		g_free(subdir);
		g_free(commit);
		g_key_file_unref(record);
	}
	for (guint n = 1; chain[n]; n++)
	{
		const PassingCheck *check = g_hash_table_lookup(found, chain[n]);
		if (!check)
			continue;
		GDateTime *date = g_date_time_new_from_unix_local(check->time / G_USEC_PER_SEC);
		gchar *when = date ? g_date_time_format(date, "%Y-%m-%d %H:%M:%S") : g_strdup("");
		gchar *label = g_strdup_printf("%s · %.12s", when, chain[n]);
		gtk_combo_box_text_append(combo, check->id, label);
		g_free(label);
		g_free(when);
		g_clear_pointer(&date, g_date_time_unref);
	}
	g_hash_table_unref(found);
	g_ptr_array_unref(ids);
	g_strfreev(chain);
	gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
}

/* EN: Choose a prior passing run for bad_id in directory and replay the recorded command under parent.
 * RU: Выбирает успешный запуск для bad_id из directory и повторяет сохранённую команду в parent. */
void insight_experiment_regression_start(GtkWidget *parent, const gchar *directory, const gchar *bad_id)
{
	GKeyFile *record = insight_experiment_load(directory, "checks", bad_id);
	if (!record || !failed_check(g_key_file_get_integer(record, "run", "status", NULL)))
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Select a failed check to locate its first failing revision."));
		g_clear_pointer(&record, g_key_file_unref);
		return;
	}
	Regression *scan = g_new0(Regression, 1);
	scan->directory = g_strdup(directory);
	scan->bad = g_key_file_get_string(record, "run", "commit", NULL);
	scan->experiment = g_key_file_get_string(record, "run", "experiment", NULL);
	scan->command = g_key_file_get_string(record, "run", "command", NULL);
	scan->subdir = g_key_file_get_string(record, "run", "subdir", NULL);
	scan->timeline = g_string_new(NULL);
	g_key_file_unref(record);
	if (!scan->command || !*scan->command || !insight_experiment_id_valid(scan->experiment) ||
		!insight_private_git_object_id(scan->bad))
	{
		free_regression(scan);
		return;
	}
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Find first failing revision…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Replay check"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-regression-baseline");
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkWidget *label = gtk_label_new(scan->command);
	gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
	gtk_label_set_selectable(GTK_LABEL(label), TRUE);
	gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 8);
	GtkComboBoxText *combo = GTK_COMBO_BOX_TEXT(gtk_combo_box_text_new());
	passing_checks(scan, combo);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr("Choose the last passing check")), FALSE, FALSE, 6);
	gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(combo), FALSE, FALSE, 8);
	gboolean available = gtk_combo_box_get_active(GTK_COMBO_BOX(combo)) >= 0;
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT, available);
	if (!available)
		gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr("No passing ancestor used this command within 128 commits.")),
			FALSE, FALSE, 8);
	gtk_widget_show_all(dialog);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		scan->good_id = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo)));
		GKeyFile *baseline = insight_experiment_load(scan->directory, "checks", scan->good_id);
		if (baseline)
		{
			scan->good = g_key_file_get_string(baseline, "run", "commit", NULL);
			g_key_file_unref(baseline);
		}
	}
	gtk_widget_destroy(dialog);
	if (scan->good)
		launch_regression(parent, scan);
	else
		free_regression(scan);
}
