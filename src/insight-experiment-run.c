/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Execute user-selected commands in detached private Git worktrees and keep build records.
 * RU: Выполняет выбранные команды в отдельных рабочих копиях закрытого Git и хранит записи сборок. */
#include "../insight/desktop/glib_compat.h"
#include "geany.h"
#include "app.h"
#include "build.h"
#include "insight-ai-workspace.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-git.h"
#include "insight-experiment-environment.h"
#include "insight-experiment-run.h"
#include "insight-i18n.h"
#include <string.h>
#ifdef G_OS_UNIX
#include <signal.h>
#include <unistd.h>
#endif

typedef struct
{
	gchar *directory, *id, *experiment, *command, *subdir, *tip, *log, *previous;
	gint status;
	gboolean recorded;
	GtkWidget *label;
} ExperimentRun;

/* EN: Release run and the inputs and captured output it owns.
 * RU: Освобождает run вместе с параметрами и собранным выводом. */
static void free_run(gpointer data)
{
	ExperimentRun *run = data;
	g_free(run->directory);
	g_free(run->id);
	g_free(run->experiment);
	g_free(run->command);
	g_free(run->subdir);
	g_free(run->tip);
	g_free(run->log);
	g_free(run->previous);
	g_free(run);
}

#ifdef G_OS_UNIX
/* EN: Assign the build child its own process group. data is unused.
 * RU: Назначает сборке отдельную группу процессов. data не используется. */
static void build_process_group(G_GNUC_UNUSED gpointer data)
{
	setpgid(0, 0);
}
#endif

/* EN: Run argv in cwd, capturing bounded output and status. cancel terminates the child.
 * RU: Запускает argv в cwd, собирает ограниченный вывод и status. cancel останавливает процесс. */
gchar *insight_experiment_process_argv(const gchar *cwd, const gchar *const *argv,
	GCancellable *cancel, gint *status)
{
	GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
		G_SUBPROCESS_FLAGS_STDERR_MERGE);
	g_subprocess_launcher_set_cwd(launcher, cwd);
#ifdef G_OS_UNIX
	g_subprocess_launcher_set_child_setup(launcher, build_process_group, NULL, NULL);
#endif
	gchar **environment = g_listenv();
	for (guint n = 0; environment[n]; n++)
		if (g_str_has_prefix(environment[n], "GIT_"))
			g_subprocess_launcher_unsetenv(launcher, environment[n]);
	g_strfreev(environment);
	GError *error = NULL;
	GSubprocess *child = g_subprocess_launcher_spawnv(launcher, argv, &error);
	g_object_unref(launcher);
	*status = -1;
	if (!child)
	{
		gchar *message = g_strdup(error->message);
		g_clear_error(&error);
		return message;
	}
#ifdef G_OS_UNIX
	const gchar *identifier = g_subprocess_get_identifier(child);
	gint64 group = identifier ? g_ascii_strtoll(identifier, NULL, 10) : 0;
#endif
	GString *output = g_string_new(NULL);
	gchar buffer[4096];
	gboolean truncated = FALSE;
	GInputStream *stream = g_subprocess_get_stdout_pipe(child);
	gssize count;
	while ((count = g_input_stream_read(stream, buffer, sizeof(buffer), cancel, NULL)) > 0)
	{
		gsize add = MIN((gsize)count, 128 * 1024 - output->len);
		g_string_append_len(output, buffer, add);
		truncated |= add < (gsize)count;
	}
	if (count < 0 || !g_subprocess_wait(child, cancel, NULL))
	{
#ifdef G_OS_UNIX
		if (group > 0 && group <= G_MAXINT)
			kill(-(pid_t)group, SIGKILL);
#endif
		g_subprocess_force_exit(child);
		g_subprocess_wait(child, NULL, NULL);
	}
	if (g_subprocess_get_if_exited(child))
		*status = g_subprocess_get_exit_status(child);
	if (truncated)
		g_string_append(output, "\n[Output truncated at 128 KiB]\n");
	gchar *valid = g_utf8_make_valid(output->str, output->len);
	g_string_free(output, TRUE);
	g_object_unref(child);
	return valid;
}

/* EN: Run command in cwd using the platform shell with cancel, returning the log and status.
 * RU: Выполняет command в cwd через оболочку платформы с cancel, возвращая вывод и status. */
gchar *insight_experiment_process_log(const gchar *cwd, const gchar *command, GCancellable *cancel, gint *status)
{
#ifdef G_OS_WIN32
	const gchar *argv[] = {"cmd.exe", "/D", "/S", "/C", command, NULL};
#else
	const gchar *argv[] = {"/bin/sh", "-c", command, NULL};
#endif
	return insight_experiment_process_argv(cwd, argv, cancel, status);
}

/* EN: Resolve subdir below files without following symlinks or leaving the detached checkout.
 * RU: Разрешает subdir под files без перехода по ссылкам или выхода из рабочей копии. */
gchar *insight_experiment_build_directory(const gchar *files, const gchar *subdir)
{
	if (!subdir || !*subdir)
		return g_file_test(files, G_FILE_TEST_IS_DIR) ? g_strdup(files) : NULL;
	gchar **parts = g_strsplit(subdir, "/", -1);
	GFile *node = g_file_new_for_path(files);
	for (guint n = 0; node && parts[n]; n++)
	{
		const gchar *part = parts[n];
		GFile *child = !*part || !strcmp(part, ".") || !strcmp(part, "..") || strchr(part, '\\') ?
			NULL : g_file_get_child_for_display_name(node, part, NULL);
		g_object_unref(node);
		node = child;
		if (node && g_file_query_file_type(node, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) != G_FILE_TYPE_DIRECTORY)
			g_clear_object(&node);
	}
	gchar *cwd = node ? g_file_get_path(node) : NULL;
	g_clear_object(&node);
	g_strfreev(parts);
	return cwd;
}

/* EN: Execute and record run in its private detached checkout, allowing cancel to stop the command.
 * RU: Выполняет и записывает run в отдельной копии, cancel останавливает команду. */
static void execute_run(ExperimentRun *run, GCancellable *cancel)
{
	gchar *tree = insight_experiment_worktree(run->directory, run->id, TRUE);
	gchar *files = g_build_filename(tree, "files", NULL);
	gchar *cwd = NULL;
	GKeyFile *record = insight_check_environment_capture(run->directory, cancel);
	run->status = -1;
	if (!g_cancellable_is_cancelled(cancel) && insight_experiment_checkout(run->directory, run->id, run->tip))
	{
		cwd = insight_experiment_build_directory(files, run->subdir);
		if (cwd)
			run->log = insight_experiment_process_log(cwd, run->command, cancel, &run->status);
		else
			run->log = g_strdup("The configured build directory is absent from the experiment.");
		insight_experiment_remove_checkout(run->directory, run->id);
	}
	else
		run->log = g_strdup("The selected revision could not be checked out for the build.");
	if (g_cancellable_is_cancelled(cancel))
		run->status = -1;
	gint64 timestamp = g_get_real_time();
	g_key_file_set_int64(record, "run", "time", timestamp / G_USEC_PER_SEC);
	g_key_file_set_int64(record, "run", "time-us", timestamp);
	g_key_file_set_string(record, "run", "experiment", run->experiment);
	g_key_file_set_string(record, "run", "commit", run->tip);
	g_key_file_set_string(record, "run", "command", run->command);
	g_key_file_set_string(record, "run", "subdir", run->subdir);
	g_key_file_set_string(record, "run", "output", run->log);
	g_key_file_set_integer(record, "run", "status", run->status);
	if (run->previous)
		g_key_file_set_string(record, "run", "previous", run->previous);
	run->recorded = insight_experiment_store(run->directory, "checks", run->id, record);
	g_key_file_unref(record);
	g_free(files);
	g_free(cwd);
	g_free(tree);
}

/* EN: Run command/subdir at commit of experiment id in directory, linking previous if given.
 * cancel stops work. The returned status, record id and output belong to the caller.
 * RU: Запускает command/subdir на commit эксперимента id в directory со ссылкой previous, если она задана.
 * cancel останавливает запуск. Результат с ID, статусом и выводом принадлежит вызывающему. */
InsightExperimentCheck insight_experiment_execute(const gchar *directory, const gchar *id, const gchar *commit,
	const gchar *command, const gchar *subdir, const gchar *previous, GCancellable *cancel)
{
	ExperimentRun run = {.directory = (gchar *)directory, .experiment = (gchar *)id,
		.tip = (gchar *)commit, .command = (gchar *)command, .subdir = (gchar *)(subdir ? subdir : ""),
		.previous = (gchar *)previous, .id = g_uuid_string_random()};
	execute_run(&run, cancel);
	InsightExperimentCheck result = {run.id, run.log, run.status, run.recorded};
	return result;
}

/* EN: Release the ID and output owned by check.
 * RU: Освобождает ID и вывод из check. */
void insight_experiment_check_clear(InsightExperimentCheck *check)
{
	g_free(check->id);
	g_free(check->output);
	*check = (InsightExperimentCheck){0};
}

/* EN: Execute data for task. object is unused; cancel stops its subprocess.
 * RU: Выполняет data для task. object не используется, cancel останавливает процесс. */
static void run_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	ExperimentRun *run = data;
	execute_run(run, cancel);
	g_task_return_boolean(task, run->recorded);
}

/* EN: Expand configured project placeholders in value to paths inside a check checkout.
 * RU: Заменяет подстановки проекта в value на пути внутри копии для проверки. */
static gchar *expand_project_paths(const gchar *value)
{
	gchar **parts = g_strsplit(value ? value : "", "%p", -1);
	gchar *project = g_strjoinv(".", parts);
	g_strfreev(parts);
	parts = g_strsplit(project, "%d", -1);
	gchar *expanded = g_strjoinv(".", parts);
	g_strfreev(parts);
	g_free(project);
	return expanded;
}

/* EN: Resolve the configured build slot for root. Return an allocated command and subdir.
 * An absolute working directory outside root is unavailable.
 * RU: Возвращает выделенную команду слота slot и subdir для root.
 * Абсолютный рабочий каталог за пределами root отклоняется. */
gchar *insight_experiment_configured_command(guint slot, const gchar *root, gchar **subdir)
{
	const gchar *command = build_get_current_menu_item(GEANY_GBG_NON_FT, slot, GEANY_BC_COMMAND);
	const gchar *working = build_get_current_menu_item(GEANY_GBG_NON_FT, slot, GEANY_BC_WORKING_DIR);
	gchar *expanded = expand_project_paths(working);
	gchar *cwd = insight_canonicalize_filename(*expanded ? expanded : ".", root);
	*subdir = g_strcmp0(cwd, root) ? insight_ai_workspace_relative(root, cwd) : g_strdup("");
	g_free(cwd);
	g_free(expanded);
	return *subdir ? expand_project_paths(command) : NULL;
}

/* EN: Replace object's progress view with the completed run from result. data is unused.
 * RU: Заменяет индикатор окна object результатом сборки result. data не используется. */
static void run_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	ExperimentRun *run = g_task_get_task_data(G_TASK(result));
	g_task_propagate_boolean(G_TASK(result), NULL);
	if (g_object_get_data(object, "experiment-closed"))
		return;
	GtkWidget *box = gtk_bin_get_child(GTK_BIN(object));
	gtk_widget_destroy(run->label);
	GtkWidget *page = insight_experiment_runs_page(run->directory, 0, G_MAXINT64, run->experiment);
	gtk_box_pack_start(GTK_BOX(box), page, TRUE, TRUE, 0);
	if (!run->recorded)
	{
		gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr("Could not save the experiment check.")),
			FALSE, FALSE, 0);
		GtkWidget *output = gtk_text_view_new();
		gtk_text_view_set_editable(GTK_TEXT_VIEW(output), FALSE);
		gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(output)), run->log, -1);
		GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
		gtk_container_add(GTK_CONTAINER(scroll), output);
		gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	}
	gtk_widget_show_all(box);
}

/* EN: Mark window closed and cancel its build using data.
 * RU: Отмечает window закрытым и прерывает сборку через data. */
static void run_closed(GtkWidget *window, gpointer data)
{
	g_object_set_data(G_OBJECT(window), "experiment-closed", GINT_TO_POINTER(1));
	g_cancellable_cancel(data);
}

/* EN: Run command at exact commit of experiment id in directory, relative to working_directory.
 * parent owns the view; previous identifies the check being rerun if present.
 * RU: Запускает command на точном commit эксперимента id в directory из working_directory.
 * parent владеет окном, previous указывает проверку для повторного запуска. */
void insight_experiment_run_commit_start(GtkWidget *parent, const gchar *directory, const gchar *id,
	const gchar *commit, const gchar *command, const gchar *working_directory, const gchar *previous)
{
	if (!insight_private_git_object_id(commit) || !insight_experiment_id_valid(id) || !command || !*command)
		return;
	ExperimentRun *run = g_new0(ExperimentRun, 1);
	run->directory = g_strdup(directory);
	run->id = g_uuid_string_random();
	run->experiment = g_strdup(id);
	run->tip = g_strdup(commit);
	run->command = g_strdup(command);
	run->subdir = g_strdup(working_directory ? working_directory : "");
	run->previous = g_strdup(previous);
	GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(window), insight_tr("Experiment build and tests"));
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
	gtk_window_set_default_size(GTK_WINDOW(window), 850, 540);
	gtk_widget_set_name(window, "insight-experiment-run");
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_container_add(GTK_CONTAINER(window), box);
	run->label = gtk_label_new(insight_tr("Running the committed experiment in a separate checkout…"));
	gtk_box_pack_start(GTK_BOX(box), run->label, TRUE, TRUE, 4);
	GCancellable *cancel = g_cancellable_new();
	g_object_set_data_full(G_OBJECT(window), "experiment-run-cancel", cancel, g_object_unref);
	g_signal_connect(window, "destroy", G_CALLBACK(run_closed), cancel);
	GTask *task = g_task_new(window, cancel, run_ready, NULL);
	g_task_set_task_data(task, run, free_run);
	gtk_widget_show_all(window);
	g_task_run_in_thread(task, run_worker);
	g_object_unref(task);
}


/* EN: Run command at experiment id's current tip in directory under parent/subdirectory working_directory.
 * previous links the check being rerun.
 * RU: Запускает command на вершине id из directory в окне parent и папке working_directory.
 * previous связывает запуск с предыдущей проверкой. */
void insight_experiment_run_start(GtkWidget *parent, const gchar *directory, const gchar *id, const gchar *command,
	const gchar *working_directory, const gchar *previous)
{
	gchar *tip = insight_experiment_tip(directory, id);
	insight_experiment_run_commit_start(parent, directory, id, tip, command, working_directory, previous);
	g_free(tip);
}
