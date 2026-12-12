/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Pin saved experiment recipes, offer a rerun after a relevant save, and retain evidence.
 * RU: Закрепляет проверки эксперимента, предлагает повтор после сохранения и хранит результаты. */
#include "geany.h"
#include "app.h"
#include "insight-ai-assurance.h"
#include "insight-ai-automatic.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-git.h"
#include "insight-experiment-graph-data.h"
#include "insight-i18n.h"
#include "insight-project-git.h"
#include "project.h"
#include "ui_utils.h"
#include "../insight/desktop/project_db.h"
#include <string.h>

#define PIN_CATEGORY "pinned-automatic-checks"
#define PIN_RESULTS "pinned-automatic-results"

typedef struct
{
	gchar *project, *root, *directory, *id, *scope;
} Watch;

typedef struct
{
	InsightAiAutomatic *recipe;
	gchar *id, *scope, *commit, *previous;
	GKeyFile *last;
	GString *log;
	GtkWidget *view;
} Rerun;

static GHashTable *offers;
static const gchar *stage_keys[] = {"build", "gdb", "test", "regression"};

/* EN: Release data's project identity after its notification is dismissed.
 * RU: Освобождает сведения о проекте data после закрытия уведомления. */
static void free_watch(gpointer data)
{
	Watch *watch = data;
	g_free(watch->id);
	g_free(watch->scope);
	g_free(watch->project);
	g_free(watch->root);
	g_free(watch->directory);
	g_free(watch);
}

/* EN: Free the immutable recipe, earlier snapshot and output in data after its worker completes.
 * RU: Освобождает схему, предыдущий снимок и вывод data после окончания потока. */
static void free_rerun(gpointer data)
{
	Rerun *rerun = data;
	insight_ai_automatic_free(rerun->recipe);
	g_clear_pointer(&rerun->last, g_key_file_unref);
	g_string_free(rerun->log, TRUE);
	g_free(rerun->id);
	g_free(rerun->scope);
	g_free(rerun->previous);
	g_free(rerun->commit);
	g_free(rerun);
}

/* EN: Make a private report pane in parent, optionally initialized with text and a Cancel button.
 * RU: Создаёт панель отчёта в parent с необязательным начальным text и кнопкой отмены. */
static GtkWidget *output_dialog(GtkWidget *parent, const gchar *text, gboolean running, GtkWidget **view)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Pinned checks…"), GTK_WINDOW(parent),
		GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr(running ? "Cancel" : "Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_widget_set_name(dialog, "insight-ai-pinned-result");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 820, 460);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	*view = gtk_text_view_new();
	gtk_widget_set_name(*view, "insight-ai-pinned-output");
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(*view), TRUE);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(*view), FALSE);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(*view)), text, -1);
	gtk_container_add(GTK_CONTAINER(scroll), *view);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), scroll, TRUE, TRUE, 0);
	return dialog;
}

/* EN: Append checks and the source diff since the prior successful rerun, then store this completed result.
 * RU: Добавляет этапы и diff исходников с прошлого успеха, затем сохраняет завершённый результат. */
static void store_rerun(Rerun *rerun, const InsightAiTrial *trial, gboolean passed)
{
	GKeyFile *last = rerun->last;
	const gchar *args[] = {"diff", "--stat", "--no-ext-diff", rerun->previous, rerun->commit, "--", "files", NULL};
	gchar *diff = insight_private_git_object_id(rerun->previous) ? insight_private_git_run(rerun->recipe->directory, args, NULL) : NULL;
	g_string_append_printf(rerun->log, "%s · %s\n", insight_tr(passed ? "Passed" : "Failed"), rerun->commit);
	if (diff)
		g_string_append_printf(rerun->log, "\n%s · %.12s\n%s\n", insight_tr("Changes since last successful check"),
			rerun->previous, *diff ? diff : insight_tr("No differences"));
	g_free(diff);
	const gint status[] = {trial->build, trial->debug, trial->test, trial->regression};
	const gchar *labels[] = {"Build", "Debugger", "Test", "Regression test"};
	const gchar *previous = rerun->scope;
	for (guint n = 0; n < G_N_ELEMENTS(stage_keys); n++)
	{
		if (g_key_file_has_key(last, previous, stage_keys[n], NULL))
			g_string_append_printf(rerun->log, "%s · %d → %d\n", insight_tr(labels[n]),
				g_key_file_get_integer(last, previous, stage_keys[n], NULL), status[n]);
		else
			g_string_append_printf(rerun->log, "%s · %d\n", insight_tr(labels[n]), status[n]);
		if (passed)
			g_key_file_set_integer(last, previous, stage_keys[n], status[n]);
	}
	if (passed)
		g_key_file_set_string(last, previous, "passed-commit", rerun->commit);
	g_key_file_set_string(last, previous, "last-commit", rerun->commit);
	insight_ai_automatic_append_log(rerun->log, "Output", passed ? 0 : 1, trial->log->str);
	g_key_file_set_string(last, previous, "log", rerun->log->str);
	if (!insight_experiment_store(rerun->recipe->directory, PIN_RESULTS, rerun->id, last))
		g_string_append(rerun->log, "\nCould not save the pinned check result.\n");
}

/* EN: Replay data's pinned recipe on its saved revision in a detached copy. object is unused.
 * RU: Повторяет закреплённые проверки data на сохранённой версии в отдельной копии. object не используется. */
static void run_pinned(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	Rerun *rerun = data;
	InsightAiAutomatic *recipe = rerun->recipe;
	InsightAiTrial trial = {0};
	InsightAiRegression fixed = {recipe->fixed_regression_path, recipe->fixed_regression_text};
	insight_ai_automatic_evaluate(recipe, rerun->commit, &trial, fixed.path && fixed.text ? &fixed : NULL, cancel);
	gboolean stopped = g_cancellable_is_cancelled(cancel);
	if (!stopped)
		store_rerun(rerun, &trial, trial.passed);
	insight_ai_automatic_remove_checkout(recipe->directory, &trial.copy);
	g_string_free(trial.log, TRUE);
	g_task_return_boolean(task, !stopped && trial.passed);
}

/* EN: Mark dialog closed, then cancel its data task if the user dismisses it.
 * RU: Отмечает закрытие dialog и отменяет задачу data при закрытии пользователем. */
static void close_rerun(GtkWidget *dialog, gpointer data)
{
	g_object_set_data(G_OBJECT(dialog), "pinned-closed", GINT_TO_POINTER(1));
	g_cancellable_cancel(data);
}

/* EN: Show result in object while it remains open; data is unused.
 * RU: Показывает result в object, пока окно открыто. data не используется. */
static void rerun_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	g_task_propagate_boolean(G_TASK(result), NULL);
	Rerun *rerun = g_task_get_task_data(G_TASK(result));
	if (!g_object_get_data(object, "pinned-closed"))
	{
		gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(rerun->view)), rerun->log->str, -1);
		GtkWidget *button = gtk_dialog_get_widget_for_response(GTK_DIALOG(object), GTK_RESPONSE_CLOSE);
		gtk_button_set_label(GTK_BUTTON(button), insight_tr("Close"));
	}
	gchar *path = g_build_filename(rerun->recipe->directory, rerun->id, NULL);
	if (offers)
		g_hash_table_remove(offers, path);
	g_free(path);
}

/* EN: Start a previously pinned check for watch after the user accepts. Return whether it was scheduled.
 * RU: Запускает закреплённую проверку watch после согласия пользователя. Возвращает факт запуска. */
static gboolean start_watch(const Watch *watch)
{
	gchar *current = app->project ? project_get_base_path() : NULL;
	gboolean active = current && !g_strcmp0(current, watch->root) && !g_strcmp0(app->project->file_name, watch->project);
	g_free(current);
	if (!active)
		return FALSE;
	GKeyFile *pin = insight_experiment_load(watch->directory, PIN_CATEGORY, watch->id);
	if (!pin || !g_key_file_get_boolean(pin, "pin", "enabled", NULL))
	{
		g_clear_pointer(&pin, g_key_file_unref);
		return FALSE;
	}
	gchar *id = g_key_file_get_string(pin, "pin", "run", NULL);
	GKeyFile *report = insight_experiment_load(watch->directory, "automatic-runs", id);
	g_free(id);
	InsightAiAutomatic *recipe = g_new0(InsightAiAutomatic, 1);
	recipe->directory = g_strdup(watch->directory);
	gboolean configured = report && insight_ai_automatic_restore_recipe(recipe, report, NULL);
	g_clear_pointer(&report, g_key_file_unref);
	gboolean branch = !strcmp(watch->scope, "experiment");
	insight_project_git_flush();
	gchar *commit = configured && (!branch || insight_experiment_commit(watch->directory, watch->id)) ?
		insight_experiment_tip(watch->directory, branch ? watch->id : NULL) : NULL;
	if (!commit)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Could not prepare the pinned project check."));
		insight_ai_automatic_free(recipe);
		g_key_file_unref(pin);
		return FALSE;
	}
	insight_ai_automatic_local_recipe(recipe);
	recipe->profile = FALSE;
	Rerun *rerun = g_new0(Rerun, 1);
	rerun->recipe = recipe;
	rerun->commit = commit;
	rerun->id = g_strdup(watch->id);
	rerun->scope = g_strdup(watch->scope);
	rerun->last = insight_experiment_load(watch->directory, PIN_RESULTS, watch->id);
	if (!rerun->last)
		rerun->last = g_key_file_new();
	rerun->previous = g_key_file_get_string(rerun->last, watch->scope, "passed-commit", NULL);
	if (!rerun->previous && g_key_file_get_boolean(pin, "pin", "passed", NULL))
	{
		rerun->previous = g_key_file_get_string(pin, "pin", "commit", NULL);
		for (guint n = 0; n < G_N_ELEMENTS(stage_keys); n++)
			if (g_key_file_has_key(pin, "pin", stage_keys[n], NULL))
				g_key_file_set_integer(rerun->last, watch->scope, stage_keys[n],
					g_key_file_get_integer(pin, "pin", stage_keys[n], NULL));
	}
	g_key_file_unref(pin);
	rerun->log = g_string_new(NULL);
	GtkWidget *dialog = output_dialog(main_widgets.window, insight_tr("Checking saved revisions…"), TRUE, &rerun->view);
	GCancellable *cancel = g_cancellable_new();
	g_signal_connect_object(dialog, "destroy", G_CALLBACK(close_rerun), cancel, 0);
	g_signal_connect_swapped(dialog, "response", G_CALLBACK(gtk_widget_destroy), dialog);
	GTask *task = g_task_new(dialog, cancel, rerun_ready, NULL);
	g_task_set_task_data(task, rerun, free_rerun);
	g_task_run_in_thread(task, run_pinned);
	g_object_unref(task);
	g_object_unref(cancel);
	gtk_widget_show_all(dialog);
	return TRUE;
}

/* EN: Discard dialog's notification and free data unless response schedules a run for this pin.
 * RU: Закрывает уведомление dialog и освобождает data, если response не запускает проверку. */
static void answer_watch(GtkDialog *dialog, gint response, gpointer data)
{
	Watch *watch = data;
	gchar *key = g_build_filename(watch->directory, watch->id, NULL);
	if (response != GTK_RESPONSE_ACCEPT || !start_watch(watch))
		g_hash_table_remove(offers, key);
	g_free(key);
	gtk_widget_destroy(GTK_WIDGET(dialog));
}

/* EN: Debounce saves briefly, then offer to check the pinned saved source represented by data.
 * RU: Объединяет близкие сохранения и предлагает проверить закреплённый источник из data. */
static gboolean offer_watch(gpointer data)
{
	Watch *watch = data;
	gchar *key = g_build_filename(watch->directory, watch->id, NULL);
	if (!app->project || g_strcmp0(app->project->file_name, watch->project))
	{
		g_hash_table_remove(offers, key);
		free_watch(watch);
		g_free(key);
		return G_SOURCE_REMOVE;
	}
	GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(main_widgets.window), GTK_DIALOG_DESTROY_WITH_PARENT,
		GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", insight_tr(!strcmp(watch->scope, "experiment") ?
			"Save the experiment snapshot and repeat its pinned checks?" : "Repeat pinned checks on the saved project?"));
	gtk_widget_set_name(dialog, "insight-ai-pinned-offer");
	gtk_dialog_add_button(GTK_DIALOG(dialog), insight_tr("Close"), GTK_RESPONSE_CANCEL);
	gtk_dialog_add_button(GTK_DIALOG(dialog), insight_tr("Run"), GTK_RESPONSE_ACCEPT);
	g_object_set_data_full(G_OBJECT(dialog), "pinned-watch", watch, free_watch);
	g_signal_connect(dialog, "response", G_CALLBACK(answer_watch), watch);
	gtk_widget_show_all(dialog);
	g_free(key);
	return G_SOURCE_REMOVE;
}

/* EN: Resolve path relative to root with Gio, returning an allocated local Git path if contained.
 * RU: Вычисляет path относительно root через Gio и возвращает локальный путь Git внутри root. */
static gchar *relative_path(const gchar *root, const gchar *path)
{
	GFile *parent = root ? g_file_new_for_path(root) : NULL;
	GFile *file = parent ? g_file_new_for_path(path) : NULL;
	gchar *relative = file ? g_file_get_relative_path(parent, file) : NULL;
	g_clear_object(&file);
	g_clear_object(&parent);
	return relative;
}

/* EN: On a successful local save of path, offer each relevant opted-in recipe at most once while pending.
 * RU: После успешной локальной записи path предлагает подходящую закреплённую проверку один раз до завершения. */
void insight_ai_pinned_saved(const gchar *path)
{
	if (!path || !app->project)
		return;
	gchar *root = project_get_base_path();
	gchar *directory = insight_project_db_history_path(app->configdir, app->project->file_name);
	GPtrArray *ids = root ? insight_experiment_records(directory, PIN_CATEGORY) : NULL;
	for (guint n = 0; ids && n < ids->len && n < 128; n++)
	{
		const gchar *id = g_ptr_array_index(ids, n);
		GKeyFile *pin = insight_experiment_load(directory, PIN_CATEGORY, id);
		gchar *key = g_build_filename(directory, id, NULL);
		if (pin && g_key_file_get_boolean(pin, "pin", "enabled", NULL) && (!offers || !g_hash_table_contains(offers, key)))
		{
			gchar *tree = insight_experiment_worktree(directory, id, FALSE);
			gchar *files = tree ? g_build_filename(tree, "files", NULL) : NULL;
			gchar *relative = relative_path(files, path);
			gboolean branch = relative != NULL;
			if (!relative)
				relative = relative_path(root, path);
			gchar **paths = g_key_file_get_string_list(pin, "pin", "paths", NULL, NULL);
			if (relative && paths && g_strv_contains((const gchar *const *)paths, relative))
			{
				if (!offers)
					offers = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
				g_hash_table_add(offers, g_strdup(key));
				Watch *watch = g_new0(Watch, 1);
				watch->project = g_strdup(app->project->file_name);
				watch->root = g_strdup(root);
				watch->directory = g_strdup(directory);
				watch->id = g_strdup(id);
				watch->scope = g_strdup(branch ? "experiment" : "project");
				g_timeout_add(400, offer_watch, watch);
			}
			g_strfreev(paths);
			g_free(relative);
			g_free(files);
			g_free(tree);
		}
		g_clear_pointer(&pin, g_key_file_unref);
		g_free(key);
	}
	g_clear_pointer(&ids, g_ptr_array_unref);
	g_free(directory);
	g_free(root);
}

/* EN: Enable or disable pinned checks for the trial in record/group and display prior evidence.
 * RU: Включает или выключает закреплённые проверки попытки из record/group и показывает прежние результаты. */
void insight_ai_pinned_checks(GtkWidget *parent,
	const gchar *directory, GKeyFile *record, const gchar *group)
{
	gchar *id = g_key_file_get_string(record, group, "id", NULL);
	gchar *commit = g_key_file_get_string(record, group, "commit", NULL);
	gchar *base = g_key_file_get_string(record, "run", "base", NULL);
	gchar *run = g_key_file_get_string(record, "run", "id", NULL);
	GCancellable *cancel = g_cancellable_new();
	GHashTable *changed = id && commit && base && strcmp(base, commit) ? insight_graph_changed_paths(directory, base, commit, cancel) : NULL;
	g_object_unref(cancel);
	if (insight_experiment_id_valid(id) && insight_experiment_id_valid(run) && changed && g_hash_table_size(changed))
	{
		GKeyFile *pin = insight_experiment_load(directory, PIN_CATEGORY, id);
		gboolean enabled = pin && g_key_file_get_boolean(pin, "pin", "enabled", NULL);
		if (!pin)
			pin = g_key_file_new();
		GKeyFile *results = insight_experiment_load(directory, PIN_RESULTS, id);
		gchar *working = results ? g_key_file_get_string(results, "project", "log", NULL) : NULL;
		gchar *branch = results ? g_key_file_get_string(results, "experiment", "log", NULL) : NULL;
		gchar *text = g_strdup_printf("%s\n%s\n\n%s\n%s", insight_tr("Working project"), working ? working : "—",
			insight_tr("Experiment"), branch ? branch : "—");
		GtkWidget *view;
		GtkWidget *dialog = output_dialog(parent, text, FALSE, &view);
		gtk_dialog_add_button(GTK_DIALOG(dialog), insight_tr(enabled ? "Unpin checks" : "Pin checks after saves"), GTK_RESPONSE_ACCEPT);
		gtk_widget_show_all(dialog);
		if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
		{
			guint count;
			gpointer *paths = g_hash_table_get_keys_as_array(changed, &count);
			g_key_file_set_boolean(pin, "pin", "enabled", !enabled);
			g_key_file_set_boolean(pin, "pin", "passed", g_key_file_get_boolean(record, group, "passed", NULL));
			g_key_file_set_string(pin, "pin", "run", run);
			g_key_file_set_string(pin, "pin", "commit", commit);
			g_key_file_set_string_list(pin, "pin", "paths", (const gchar *const *)paths, count);
			for (guint n = 0; n < G_N_ELEMENTS(stage_keys); n++)
				if (g_key_file_has_key(record, group, stage_keys[n], NULL))
					g_key_file_set_integer(pin, "pin", stage_keys[n], g_key_file_get_integer(record, group, stage_keys[n], NULL));
			if (!insight_experiment_store(directory, PIN_CATEGORY, id, pin))
				ui_set_statusbar(TRUE, "%s", insight_tr("Could not prepare the pinned project check."));
			g_free(paths);
		}
		gtk_widget_destroy(dialog);
		g_free(text);
		g_free(working);
		g_free(branch);
		g_clear_pointer(&results, g_key_file_unref);
		g_key_file_unref(pin);
	}
	else
		ui_set_statusbar(TRUE, "%s", insight_tr("Select an experiment with a saved source change."));
	g_clear_pointer(&changed, g_hash_table_unref);
	g_free(id);
	g_free(commit);
	g_free(base);
	g_free(run);
}
