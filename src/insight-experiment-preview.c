/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Rehearse a selected merge in a detached snapshot of saved project files.
 * RU: Проверяет выбранное слияние в отдельном снимке сохранённых файлов проекта. */
#include "geany.h"
#include "insight-ai-change-git.h"
#include "insight-ai-workspace.h"
#include "insight-diff.h"
#include "insight-experiment-advanced.h"
#include "insight-experiment-git.h"
#include "insight-experiment-run.h"
#include "insight-experiment-transfer-data.h"
#include "insight-i18n.h"
#include "insight-project-git.h"
#include "insight-workbench.h"
#include "ui_utils.h"
#include <glib/gstdio.h>
#include <string.h>

typedef struct
{
	gchar *directory, *experiment, *root, *base, *working, *merged, *command, *subdir;
	GPtrArray *paths, *files;
	InsightExperimentCheck check;
} PreviewJob;

/* EN: Free job data, including its captured selection and output.
 * RU: Освобождает data, включая снимки выбранных файлов и вывод. */
static void free_preview(gpointer data)
{
	PreviewJob *job = data;
	g_free(job->directory);
	g_free(job->experiment);
	g_free(job->root);
	g_free(job->base);
	g_free(job->working);
	g_free(job->merged);
	g_free(job->command);
	g_free(job->subdir);
	g_ptr_array_unref(job->paths);
	g_ptr_array_unref(job->files);
	insight_experiment_check_clear(&job->check);
	g_free(job);
}

/* EN: Resolve relative under root to an owned native file. Reject links and unsafe components.
 * RU: Определяет relative под root и возвращает файл. Отклоняет ссылки и недопустимые компоненты. */
static GFile *preview_file(const gchar *root, const gchar *relative)
{
	gchar *path = insight_experiment_source_path(root, relative, TRUE);
	gchar *native = path ? g_filename_from_utf8(path, -1, NULL, NULL, NULL) : NULL;
	GFile *file = native ? g_file_new_for_path(native) : NULL;
	g_free(native);
	g_free(path);
	return file;
}

/* EN: Ensure file's parent directories are available, respecting cancel.
 * RU: Создаёт родительские папки file с учётом cancel. */
static gboolean preview_parent(GFile *file, GCancellable *cancel)
{
	GFile *parent = g_file_get_parent(file);
	GError *error = NULL;
	gboolean ok = g_file_make_directory_with_parents(parent, cancel, &error) ||
		g_error_matches(error, G_IO_ERROR, G_IO_ERROR_EXISTS);
	g_clear_error(&error);
	g_object_unref(parent);
	return ok;
}

/* EN: Delete file if present. cancel stops the operation.
 * RU: Удаляет file, если он существует. cancel останавливает операцию. */
static gboolean preview_delete(GFile *file, GCancellable *cancel)
{
	GError *error = NULL;
	gboolean ok = g_file_delete(file, cancel, &error) || g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
	g_clear_error(&error);
	return ok;
}

/* EN: Copy saved relative from job's root to root, or mirror its removal. cancel stops I/O.
 * RU: Копирует сохранённый relative из проекта job в root либо отражает его удаление. cancel отменяет I/O. */
static gboolean copy_saved(PreviewJob *job, const gchar *root, const gchar *relative, GCancellable *cancel)
{
	GFile *before = preview_file(job->root, relative);
	GFile *after = preview_file(root, relative);
	GError *error = NULL;
	GFileInfo *info = before ? g_file_query_info(before, "standard::type", G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS,
		cancel, &error) : NULL;
	gboolean ok = after && (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND) ? preview_delete(after, cancel) :
		info && g_file_info_get_file_type(info) == G_FILE_TYPE_REGULAR && preview_parent(after, cancel) &&
		g_file_copy(before, after, G_FILE_COPY_OVERWRITE | G_FILE_COPY_ALL_METADATA | G_FILE_COPY_NOFOLLOW_SYMLINKS,
			cancel, NULL, NULL, NULL));
	g_clear_error(&error);
	g_clear_object(&info);
	g_clear_object(&before);
	g_clear_object(&after);
	return ok;
}

/* EN: Capture known and previously tracked project files into root for job. cancel stops the capture.
 * RU: Сохраняет известные и ранее учтённые файлы проекта в root для job. cancel прекращает съём. */
static gboolean capture_working(PreviewJob *job, const gchar *tree, const gchar *root, GCancellable *cancel)
{
	GHashTable *paths = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	const gchar *args[] = {"ls-files", "-z", "--", "files", NULL};
	InsightVersionOperation *child = insight_private_git_worktree(job->directory, tree, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	GBytes *output = NULL;
	gboolean ok = child && insight_version_communicate(child, NULL, cancel, &output, NULL, NULL) &&
		insight_version_status(child) == 0;
	if (ok)
	{
		gsize size;
		const gchar *bytes = g_bytes_get_data(output, &size);
		for (gsize n = 0; n < size;)
		{
			const gchar *end = memchr(bytes + n, 0, size - n);
			if (!end)
				break;
			if (g_str_has_prefix(bytes + n, "files/"))
				g_hash_table_add(paths, g_strdup(bytes + n + 6));
			n = end - bytes + 1;
		}
	}
	g_clear_pointer(&output, g_bytes_unref);
	g_clear_object(&child);
	for (guint n = 0; n < job->paths->len; n++)
	{
		gchar *relative = insight_ai_workspace_relative(job->root, job->paths->pdata[n]);
		if (relative)
			g_hash_table_add(paths, relative);
	}
	GHashTableIter iter;
	gpointer path;
	g_hash_table_iter_init(&iter, paths);
	while (ok && g_hash_table_iter_next(&iter, &path, NULL))
		ok = !g_cancellable_is_cancelled(cancel) && copy_saved(job, root, path, cancel);
	g_hash_table_unref(paths);
	return ok;
}

/* EN: Put the reviewed after version of file into root if the captured before still matches. cancel stops writes.
 * RU: Записывает согласованную версию file в root, если прежний снимок совпал. cancel прекращает запись. */
static gboolean preview_overlay(const gchar *root, const TransferFile *file, GCancellable *cancel)
{
	TransferVersion actual = {0};
	gboolean ok = insight_transfer_read(root, file->relative, &actual, NULL) &&
		!g_strcmp0(file->before.text, actual.text) && !((file->before.mode ^ actual.mode) & 0111);
	insight_transfer_version_clear(&actual);
	GFile *target = ok ? preview_file(root, file->relative) : NULL;
	ok = target && (file->after.text ? preview_parent(target, cancel) &&
		g_file_replace_contents(target, file->after.text, strlen(file->after.text), NULL, FALSE,
			G_FILE_CREATE_NONE, NULL, cancel, NULL) : preview_delete(target, cancel));
#ifndef G_OS_WIN32
	if (ok && file->after.text)
		ok = g_file_set_attribute_uint32(target, "unix::mode", file->after.mode,
			G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, cancel, NULL);
#endif
	g_clear_object(&target);
	return ok;
}

/* EN: Commit tree in directory, returning its exact revision, or NULL if staging or committing failed.
 * RU: Коммитит tree из directory и возвращает точную версию либо NULL при сбое. */
static gchar *commit_snapshot(const gchar *directory, const gchar *tree, const gchar *message)
{
	const gchar *stage[] = {"add", "-A", "-f", "--", "files", NULL};
	const gchar *commit[] = {"-c", "user.name=Geany Insight", "-c", "user.email=experiments@localhost",
		"-c", "commit.gpgSign=false", "commit", "--allow-empty", "-m", message, NULL};
	const gchar *head[] = {"rev-parse", "--verify", "HEAD", NULL};
	gchar *staged = insight_experiment_worktree_run(directory, tree, stage);
	gchar *saved = staged ? insight_experiment_worktree_run(directory, tree, commit) : NULL;
	gchar *tip = saved ? insight_experiment_worktree_run(directory, tree, head) : NULL;
	g_free(staged);
	g_free(saved);
	return tip ? g_strstrip(tip) : NULL;
}

/* EN: Build and verify the snapshot from data in task. object is unused; cancel stops work.
 * RU: Собирает и проверяет снимок data в task. object не используется, cancel отменяет работу. */
static void preview_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	PreviewJob *job = data;
	gchar *id = g_uuid_string_random();
	gchar *tree = insight_experiment_worktree(job->directory, id, TRUE);
	gchar *root = g_build_filename(tree, "files", NULL);
	gboolean ok = FALSE;
	if (insight_experiment_checkout(job->directory, id, job->base))
	{
		ok = g_mkdir_with_parents(root, 0700) == 0 && capture_working(job, tree, root, cancel);
		job->working = ok ? commit_snapshot(job->directory, tree, "Saved working files for merge rehearsal") : NULL;
		ok = job->working != NULL;
		for (guint n = 0; ok && n < job->files->len; n++)
			ok = preview_overlay(root, job->files->pdata[n], cancel);
		job->merged = ok ? commit_snapshot(job->directory, tree, "Reviewed project merge rehearsal") : NULL;
		gchar *ref = g_strconcat("refs/heads/merge-previews/", id, NULL);
		const gchar *update[] = {"update-ref", ref, job->merged, NULL};
		gchar *pinned = job->merged ? insight_private_git_run(job->directory, update, NULL) : NULL;
		ok = pinned != NULL;
		g_free(pinned);
		g_free(ref);
		insight_experiment_remove_checkout(job->directory, id);
	}
	if (ok && !g_cancellable_is_cancelled(cancel))
		job->check = insight_experiment_execute(job->directory, job->experiment, job->merged,
			job->command, job->subdir, NULL, cancel);
	g_free(root);
	g_free(tree);
	g_free(id);
	g_task_return_boolean(task, ok);
}

/* EN: Open button's selected file as an exact before/after diff for data.
 * RU: Открывает выбранный через button файл как точное сравнение снимков data. */
static void preview_diff(GtkButton *button, gpointer data)
{
	PreviewJob *job = data;
	GtkComboBox *combo = g_object_get_data(G_OBJECT(button), "preview-paths");
	gint selected = gtk_combo_box_get_active(combo);
	if (selected < 0 || (guint)selected >= job->files->len)
		return;
	const TransferFile *file = job->files->pdata[selected];
	gchar *entry = g_strconcat("files/", file->relative, NULL);
	gchar *before = insight_ai_change_git_show(job->directory, job->working, entry);
	gchar *after = insight_ai_change_git_show(job->directory, job->merged, entry);
	insight_diff_show_project_history(gtk_widget_get_toplevel(GTK_WIDGET(button)), file->relative,
		before, after, insight_tr("Rehearsed merge against saved project files"));
	g_free(before);
	g_free(after);
	g_free(entry);
}

/* EN: Show result in object, including output and navigable snapshot diffs. data is unused.
 * RU: Показывает result в object с выводом и переходами к диффам. data не используется. */
static void preview_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	gboolean ok = g_task_propagate_boolean(G_TASK(result), NULL);
	if (g_object_get_data(object, "preview-closed"))
		return;
	PreviewJob *job = g_task_get_task_data(G_TASK(result));
	GtkWidget *box = gtk_bin_get_child(GTK_BIN(object));
	GtkWidget *status = g_object_get_data(object, "preview-status");
	gtk_label_set_text(GTK_LABEL(status), insight_tr(!ok ? "Could not capture the reviewed merge. Reopen its preview." :
		job->check.status == 0 ? "The rehearsed merge passed the check." : "The rehearsed merge failed or stopped."));
	if (!ok)
		return;
	GtkWidget *text = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(text), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(text), TRUE);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(text)), job->check.output ? job->check.output : "", -1);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), text);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GtkWidget *combo = gtk_combo_box_text_new();
	for (guint n = 0; n < job->files->len; n++)
	{
		const TransferFile *file = job->files->pdata[n];
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), file->relative);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
	gtk_box_pack_start(GTK_BOX(box), combo, FALSE, FALSE, 0);
	GtkWidget *button = gtk_button_new_with_label(insight_tr("Compare rehearsed file"));
	gtk_widget_set_name(button, "insight-preview-compare");
	g_object_set_data_full(object, "preview-task", g_object_ref(result), g_object_unref);
	g_object_set_data(G_OBJECT(button), "preview-paths", combo);
	g_signal_connect(button, "clicked", G_CALLBACK(preview_diff), job);
	gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
	gtk_widget_show_all(box);
}

/* EN: Cancel work and release the finished result when window is destroyed. data is its cancellable.
 * RU: Отменяет работу и освобождает результат при закрытии window. data — объект отмены. */
static void preview_closed(GtkWidget *window, gpointer data)
{
	g_object_set_data(G_OBJECT(window), "preview-closed", GINT_TO_POINTER(1));
	g_cancellable_cancel(data);
	g_object_set_data(G_OBJECT(window), "preview-task", NULL);
}

/* EN: Select configured checks and start a rehearsal under parent, capturing files against saved root.
 * directory owns the Git store and experiment identifies the source branch.
 * RU: Выбирает проверку и запускает пробное слияние в parent, снимая files относительно root.
 * directory хранит Git, experiment определяет исходную ветку. */
void insight_experiment_preview_check(GtkWidget *parent, const gchar *directory, const gchar *experiment,
	const gchar *root, const GPtrArray *files)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Check rehearsed merge…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Run check"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-preview-options");
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkWidget *command = gtk_entry_new();
	gtk_widget_set_name(command, "insight-preview-command");
	gchar *subdir = NULL;
	gchar *configured = insight_experiment_configured_command(1, root, &subdir);
	if (!configured || !*configured)
	{
		g_free(configured);
		g_free(subdir);
		configured = insight_experiment_configured_command(0, root, &subdir);
	}
	gtk_entry_set_text(GTK_ENTRY(command), configured ? configured : "");
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr("The check uses saved project files and the selected changes.")),
		FALSE, FALSE, 8);
	gtk_box_pack_start(GTK_BOX(box), command, FALSE, FALSE, 8);
	gtk_widget_show_all(dialog);
	gchar *run = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT ?
		g_strdup(gtk_entry_get_text(GTK_ENTRY(command))) : NULL;
	gtk_widget_destroy(dialog);
	g_free(configured);
	if (!run || !*g_strstrip(run) || !files->len)
	{
		g_free(run);
		g_free(subdir);
		return;
	}
	insight_project_git_flush();
	PreviewJob *job = g_new0(PreviewJob, 1);
	job->directory = g_strdup(directory);
	job->experiment = g_strdup(experiment);
	job->root = g_strdup(root);
	job->base = insight_experiment_tip(directory, NULL);
	job->command = run;
	job->subdir = subdir;
	job->paths = insight_workbench_source_paths(NULL, 10000);
	job->files = g_ptr_array_new_with_free_func(insight_transfer_file_free);
	for (guint n = 0; n < files->len; n++)
	{
		const TransferFile *file = files->pdata[n];
		TransferFile *copy = g_new0(TransferFile, 1);
		copy->relative = g_strdup(file->relative);
		copy->before.text = g_strdup(file->before.text);
		copy->before.mode = file->before.mode;
		copy->after.text = g_strdup(file->after.text);
		copy->after.mode = file->after.mode;
		g_ptr_array_add(job->files, copy);
	}
	if (!job->base)
	{
		free_preview(job);
		return;
	}
	GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(window, "insight-merge-rehearsal");
	gtk_window_set_title(GTK_WINDOW(window), insight_tr("Merge rehearsal"));
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
	gtk_window_set_destroy_with_parent(GTK_WINDOW(window), TRUE);
	gtk_window_set_modal(GTK_WINDOW(window), gtk_window_get_modal(GTK_WINDOW(parent)));
	gtk_window_set_default_size(GTK_WINDOW(window), 800, 450);
	box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_add(GTK_CONTAINER(window), box);
	GtkWidget *status = gtk_label_new(insight_tr("Preparing and checking the merged snapshot…"));
	gtk_widget_set_name(status, "insight-preview-status");
	g_object_set_data(G_OBJECT(window), "preview-status", status);
	gtk_box_pack_start(GTK_BOX(box), status, FALSE, FALSE, 8);
	GCancellable *cancel = g_cancellable_new();
	g_object_set_data_full(G_OBJECT(window), "preview-cancel", cancel, g_object_unref);
	g_signal_connect(window, "destroy", G_CALLBACK(preview_closed), cancel);
	GTask *task = g_task_new(window, cancel, preview_ready, NULL);
	g_task_set_task_data(task, job, free_preview);
	gtk_widget_show_all(window);
	g_task_run_in_thread(task, preview_worker);
	g_object_unref(task);
}
