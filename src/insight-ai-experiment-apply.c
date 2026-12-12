/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Commit a validated AI source plan only inside its dedicated experiment worktree.
 * RU: Коммитит проверенный план ИИ только в выделенной рабочей копии эксперимента. */
#include "geany.h"
#include "document.h"
#include "insight-ai-change-git.h"
#include "insight-ai-experiment.h"
#include "insight-experiment-git.h"
#include "insight-experiment-transfer-data.h"
#include "../insight/desktop/ai_source_plan.h"
#include <string.h>

/* EN: Run args against the linked worktree tree belonging to directory.
 * Return owned output, or NULL if Git refuses the operation.
 * RU: Запускает args в связанной копии tree из directory. При сбое Git возвращает NULL. */
static gchar *experiment_git(const gchar *directory, const gchar *tree, const gchar *const *args)
{
	GSubprocess *child = insight_private_git_worktree(directory, tree, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	gchar *output = NULL;
	if (child && (!g_subprocess_communicate_utf8(child, NULL, NULL, &output, NULL, NULL) ||
		!g_subprocess_get_successful(child)))
		g_clear_pointer(&output, g_free);
	g_clear_object(&child);
	return output;
}

/* EN: Read proposed sources in root and check their digests; return owned disk changes or set error.
 * RU: Читает sources из root и проверяет хеши. Возвращает изменения файлов либо задаёт error. */
static GPtrArray *capture_changes(const gchar *root, const GPtrArray *sources, GError **error)
{
	GPtrArray *files = g_ptr_array_new_with_free_func(insight_transfer_file_free);
	for (guint n = 0; n < sources->len; n++)
	{
		const InsightAiFile *source = sources->pdata[n];
		TransferFile *file = g_new0(TransferFile, 1);
		file->relative = g_strdup(source->name);
		g_ptr_array_add(files, file);
		if (!insight_transfer_read(root, source->name, &file->before, error))
		{
			g_ptr_array_unref(files);
			return NULL;
		}
		gchar *digest = file->before.text ? g_compute_checksum_for_string(G_CHECKSUM_SHA256,
			file->before.text, -1) : NULL;
		gboolean matches = !g_strcmp0(digest, source->base_sha256);
		g_free(digest);
		if (!matches)
		{
			g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "The experiment source changed: %s", source->name);
			g_ptr_array_unref(files);
			return NULL;
		}
		gsize size;
		const gchar *text = g_bytes_get_data(source->data, &size);
		file->after.text = g_strndup(text ? text : "", size);
		file->after.mode = file->before.text ? file->before.mode : 0644;
		if (!g_strcmp0(file->before.text, file->after.text))
			g_ptr_array_remove_index(files, files->len - 1);
	}
	if (!files->len)
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "The AI returned no source changes for the experiment.");
		g_clear_pointer(&files, g_ptr_array_unref);
	}
	return files;
}

/* EN: Reload clean editor tabs for files written below root after a successful private commit.
 * RU: Перечитывает чистые вкладки files из root после успешного закрытого коммита. */
static void reload_experiment_buffers(const gchar *root, const GPtrArray *files)
{
	for (guint n = 0; n < files->len; n++)
	{
		const TransferFile *file = files->pdata[n];
		gchar *path = insight_experiment_source_path(root, file->relative, FALSE);
		GeanyDocument *doc = path ? document_find_by_filename(path) : NULL;
		if (DOC_VALID(doc) && !doc->changed)
			document_reload_force(doc, "UTF-8");
		g_free(path);
	}
}

/* EN: Write and commit sources in experiment id, tied to base and request/summary in directory.
 * settings preserves chosen check commands. root must be the experiment files folder. On failure report error and keep the working project untouched.
 * RU: Записывает и коммитит sources в эксперимент id, связывает base и request/summary в directory.
 * settings хранит выбранные команды. root должен быть папкой файлов эксперимента. При сбое задаёт error, исходный проект остаётся нетронутым. */
gboolean insight_ai_experiment_apply(const gchar *directory, const gchar *id, const gchar *root,
	const gchar *base, const gchar *request, const gchar *summary, const GPtrArray *sources, GKeyFile *settings, GError **error)
{
	if (!insight_ai_sources_validate(sources, error))
		return FALSE;
	gchar *tree = insight_experiment_worktree(directory, id, FALSE);
	gchar *files_root = tree ? g_build_filename(tree, "files", NULL) : NULL;
	gchar *tip = insight_experiment_tip(directory, id);
	const gchar *status_args[] = {"status", "--porcelain", "--untracked-files=all", NULL};
	gchar *status = tree && !g_strcmp0(root, files_root) && !g_strcmp0(tip, base) ?
		experiment_git(directory, tree, status_args) : NULL;
	GPtrArray *files = status && !*status ? capture_changes(root, sources, error) : NULL;
	if (!files && (!error || !*error))
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "The AI experiment changed since the request began.");
	GKeyFile *record = g_key_file_new();
	if (settings)
	{
		gsize length;
		gchar *data = g_key_file_to_data(settings, &length, NULL);
		g_key_file_load_from_data(record, data, length, G_KEY_FILE_NONE, NULL);
		g_free(data);
	}
	g_key_file_set_string(record, "workflow", "request", request);
	g_key_file_set_string(record, "workflow", "summary", summary ? summary : "");
	g_key_file_set_string(record, "workflow", "base", base);
	gboolean staged = files && insight_experiment_store(directory, "ai-experiments", id, record);
	if (files && !staged)
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not save the AI experiment request.");
	gboolean written = staged && insight_transfer_files(root, files, FALSE, error);
	gboolean ok = written && insight_experiment_commit(directory, id);
	if (ok)
	{
		gchar *commit = insight_experiment_tip(directory, id);
		if (commit)
		{
			g_key_file_set_string(record, "workflow", "commit", commit);
			ok = insight_experiment_store(directory, "ai-experiments", id, record);
		}
		else
			ok = FALSE;
		g_free(commit);
		reload_experiment_buffers(root, files);
		if (!ok)
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "The branch was saved, but its AI review record could not be finalized.");
	}
	else if (written)
	{
		gboolean restored = insight_transfer_files(root, files, TRUE, NULL);
		const gchar *unstage[] = {"reset", "--mixed", "HEAD", NULL};
		g_free(experiment_git(directory, tree, unstage));
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, restored ?
			"Could not commit the AI experiment." : "Could not commit or completely restore the AI experiment.");
	}
	g_key_file_unref(record);
	g_clear_pointer(&files, g_ptr_array_unref);
	g_free(status);
	g_free(tip);
	g_free(files_root);
	g_free(tree);
	return ok;
}
