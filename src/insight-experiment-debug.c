/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Launch the native debugger from an exact, preserved experiment check revision.
 * RU: Запускает штатный отладчик на точной версии сохранённой проверки. */
#include "geany.h"
#include "insight-ai-change-git.h"
#include "insight-ai-workspace.h"
#include "insight-experiment-advanced.h"
#include "insight-experiment-git.h"
#include "insight-experiment-run.h"
#include "insight-i18n.h"
#include "ui_utils.h"

typedef struct
{
	gchar *directory, *id, *check, *commit, *subdir, *target, *command, *args, *output;
	gchar *root, *cwd, *executable, *diagnostic, *build_log;
	gint line;
	gboolean checkout;
} DebugCheck;

/* EN: Delete an owned checkout in check unless responsibility moved to a debugger window.
 * RU: Удаляет рабочую копию check, если её владение не передали окну отладчика. */
static void remove_debug_checkout(DebugCheck *check)
{
	if (check->checkout)
	{
		insight_experiment_remove_checkout(check->directory, check->id);
		check->checkout = FALSE;
	}
}

/* EN: Free debug data and release any temporary checkout it still owns.
 * RU: Освобождает data и принадлежащую ему временную рабочую копию. */
static void free_debug_check(gpointer data)
{
	DebugCheck *check = data;
	remove_debug_checkout(check);
	g_free(check->directory);
	g_free(check->id);
	g_free(check->check);
	g_free(check->commit);
	g_free(check->subdir);
	g_free(check->target);
	g_free(check->command);
	g_free(check->args);
	g_free(check->output);
	g_free(check->root);
	g_free(check->cwd);
	g_free(check->executable);
	g_free(check->diagnostic);
	g_free(check->build_log);
	g_free(check);
}

/* EN: Rebase the saved check's compiler messages into its recreated checkout in check.
 * RU: Переносит пути сохранённой диагностики в заново созданную копию check. */
static void locate_breakpoint(DebugCheck *check)
{
	if (!check->check)
		return;
	gchar *previous = insight_experiment_worktree(check->directory, check->check, TRUE);
	gchar *files = g_build_filename(previous, "files", NULL);
	gchar **parts = g_strsplit(check->output ? check->output : "", files, -1);
	gchar *mapped = g_strjoinv(check->root, parts);
	check->diagnostic = insight_ai_diagnostics_anchor(mapped, check->cwd, check->root, &check->line);
	g_free(mapped);
	g_strfreev(parts);
	g_free(files);
	g_free(previous);
}

/* EN: Checkout and optionally prepare data's executable for task. object is unused; cancel stops work.
 * RU: Создаёт копию и при необходимости подготавливает программу data для task. object не используется, cancel отменяет работу. */
static void debug_prepare(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	DebugCheck *check = data;
	check->checkout = !g_cancellable_is_cancelled(cancel) &&
		insight_experiment_checkout(check->directory, check->id, check->commit);
	if (check->checkout)
	{
		check->cwd = insight_experiment_build_directory(check->root, check->subdir);
		if (check->cwd && *check->command && !g_cancellable_is_cancelled(cancel))
		{
			gint status;
			check->build_log = insight_experiment_process_log(check->cwd, check->command, cancel, &status);
		}
		gchar *target = insight_experiment_source_path(check->root, check->target, FALSE);
		check->executable = target ? g_filename_from_utf8(target, -1, NULL, NULL, NULL) : NULL;
		g_free(target);
	}
	g_task_return_boolean(task, check->executable && check->cwd && !g_cancellable_is_cancelled(cancel));
}

/* EN: Start the debugger from result and display preparation failures in object. data is unused.
 * RU: Запускает отладчик из result или показывает в object сбой подготовки. data не используется. */
static void debug_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	gboolean ok = g_task_propagate_boolean(G_TASK(result), NULL);
	DebugCheck *check = g_task_get_task_data(G_TASK(result));
	if (g_object_get_data(object, "debug-check-closed"))
		return;
	GtkWidget *debugger = NULL;
	if (ok)
	{
		locate_breakpoint(check);
		debugger = insight_debug_saved_executable(check->executable, check->cwd, check->args,
			check->diagnostic, check->line);
	}
	if (debugger)
	{
		g_object_set_data_full(G_OBJECT(debugger), INSIGHT_SAVED_CHECK_TASK, g_object_ref(result), g_object_unref);
		gtk_widget_destroy(GTK_WIDGET(object));
		return;
	}
	GtkWidget *box = gtk_bin_get_child(GTK_BIN(object));
	GtkWidget *status = g_object_get_data(object, "debug-check-status");
	gtk_label_set_text(GTK_LABEL(status), insight_tr(ok ? "GDB could not be opened." :
		"The executable was not produced in the saved checkout."));
	if (check->build_log && *check->build_log)
	{
		GtkWidget *text = gtk_text_view_new();
		gtk_text_view_set_editable(GTK_TEXT_VIEW(text), FALSE);
		gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(text)), check->build_log, -1);
		GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
		gtk_container_add(GTK_CONTAINER(scroll), text);
		gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
		gtk_widget_show_all(box);
	}
}

/* EN: Stop preparation for window via data when it is closed.
 * RU: При закрытии window прекращает подготовку через data. */
static void close_debug_check(GtkWidget *window, gpointer data)
{
	g_object_set_data(G_OBJECT(window), "debug-check-closed", GINT_TO_POINTER(1));
	g_cancellable_cancel(data);
}

/* EN: Add editable value to box with a descriptive label and a widget name.
 * RU: Добавляет редактируемое value в box с подписью label и именем виджета name. */
static GtkWidget *debug_field(GtkWidget *box, const gchar *label, const gchar *name, const gchar *value)
{
	GtkWidget *entry = gtk_entry_new();
	gtk_widget_set_name(entry, name);
	gtk_entry_set_text(GTK_ENTRY(entry), value ? value : "");
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr(label)), FALSE, FALSE, 4);
	gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 4);
	return entry;
}

/* EN: Prepare job's exact saved revision in a new debugger window under parent.
 * RU: Готовит сохранённую версию job в новом окне отладчика под parent. */
static void start_debug_checkout(GtkWidget *parent, DebugCheck *job)
{
	gchar *tree = insight_experiment_worktree(job->directory, job->id, TRUE);
	job->root = g_build_filename(tree, "files", NULL);
	g_free(tree);
	GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(window), insight_tr("Prepare saved revision for GDB"));
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
	gtk_window_set_destroy_with_parent(GTK_WINDOW(window), TRUE);
	gtk_window_set_default_size(GTK_WINDOW(window), 720, 340);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_add(GTK_CONTAINER(window), box);
	GtkWidget *status = gtk_label_new(insight_tr("Preparing the executable in a separate checkout…"));
	gtk_box_pack_start(GTK_BOX(box), status, FALSE, FALSE, 8);
	g_object_set_data(G_OBJECT(window), "debug-check-status", status);
	GCancellable *cancel = g_cancellable_new();
	g_object_set_data_full(G_OBJECT(window), "debug-check-cancel", cancel, g_object_unref);
	g_signal_connect(window, "destroy", G_CALLBACK(close_debug_check), cancel);
	GTask *task = g_task_new(window, cancel, debug_ready, NULL);
	g_task_set_task_data(task, job, free_debug_check);
	g_task_run_in_thread(task, debug_prepare);
	g_object_unref(task);
	gtk_widget_show_all(window);
}

/* EN: Open native GDB at commit from directory using the automation recipe target/subdir/command/args.
 * parent owns the preparation window; the live automation keeps its own checkout.
 * RU: Открывает GDB на commit из directory с параметрами target/subdir/command/args.
 * parent владеет окном подготовки, автоматика использует свою копию. */
void insight_experiment_debug_revision(GtkWidget *parent, const gchar *directory, const gchar *commit,
	const gchar *target, const gchar *subdir, const gchar *command, const gchar *args)
{
	if (!insight_private_git_object_id(commit))
		return;
	DebugCheck *job = g_new0(DebugCheck, 1);
	job->directory = g_strdup(directory);
	job->id = g_uuid_string_random();
	job->commit = g_strdup(commit);
	job->target = g_strdup(target);
	job->subdir = g_strdup(subdir);
	job->command = g_strdup(command);
	job->args = g_strdup(args);
	start_debug_checkout(parent, job);
}

/* EN: Configure a GDB replay of saved check in directory. parent owns the configuration dialog.
 * RU: Настраивает запуск GDB для сохранённой проверки check из directory. parent владеет диалогом. */
void insight_experiment_debug_check(GtkWidget *parent, const gchar *directory, const gchar *check)
{
	GKeyFile *record = insight_experiment_load(directory, "checks", check);
	if (!record)
		return;
	DebugCheck *job = g_new0(DebugCheck, 1);
	job->directory = g_strdup(directory);
	job->id = g_uuid_string_random();
	job->check = g_strdup(check);
	job->commit = g_key_file_get_string(record, "run", "commit", NULL);
	job->subdir = g_key_file_get_string(record, "run", "subdir", NULL);
	job->output = g_key_file_get_string(record, "run", "output", NULL);
	gchar *experiment = g_key_file_get_string(record, "run", "experiment", NULL);
	gchar *command = g_key_file_get_string(record, "run", "command", NULL);
	g_key_file_unref(record);
	GKeyFile *recipe = insight_experiment_load(directory, "check-debug", experiment);
	gchar *target = recipe ? g_key_file_get_string(recipe, "launch", "target", NULL) : NULL;
	gchar *args = recipe ? g_key_file_get_string(recipe, "launch", "args", NULL) : NULL;
	gchar *build = recipe ? g_key_file_get_string(recipe, "launch", "build", NULL) : NULL;
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Debug saved check…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Start GDB"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-check-debug-options");
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gtk_widget_set_size_request(box, 560, -1);
	GtkWidget *executable = debug_field(box, "Executable path relative to the project", "insight-check-debug-target",
		target ? target : "a.out");
	GtkWidget *arguments = debug_field(box, "Program arguments", "insight-check-debug-args", args);
	GtkWidget *prepare = debug_field(box, "Preparation command (optional)", "insight-check-debug-build", build ? build : command);
	gtk_widget_show_all(dialog);
	gboolean accepted = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT;
	if (accepted)
	{
		job->target = g_strdup(gtk_entry_get_text(GTK_ENTRY(executable)));
		job->args = g_strdup(gtk_entry_get_text(GTK_ENTRY(arguments)));
		job->command = g_strdup(gtk_entry_get_text(GTK_ENTRY(prepare)));
		if (!recipe)
			recipe = g_key_file_new();
		g_key_file_set_string(recipe, "launch", "target", job->target);
		g_key_file_set_string(recipe, "launch", "args", job->args);
		g_key_file_set_string(recipe, "launch", "build", job->command);
		insight_experiment_store(directory, "check-debug", experiment, recipe);
	}
	gtk_widget_destroy(dialog);
	g_free(target);
	g_free(args);
	g_free(build);
	g_free(command);
	g_free(experiment);
	g_clear_pointer(&recipe, g_key_file_unref);
	if (!accepted || !insight_private_git_object_id(job->commit))
	{
		free_debug_check(job);
		return;
	}
	start_debug_checkout(parent, job);
}
