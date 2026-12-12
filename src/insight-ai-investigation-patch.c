/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Split private Git patches and stage selected fragments in isolated indexes.
 * RU: Делит закрытые патчи Git и помещает выбранные фрагменты в отдельные индексы. */
#include "geany.h"
#include "app.h"
#include "insight-ai-investigation.h"
#include "insight-ai-change-git.h"
#include "insight-ai-changes.h"
#include "insight-experiment-git.h"
#include "insight-project-git.h"
#include "project.h"
#include <string.h>

/* EN: Add a file patch or its independent text hunks to parts. Structural file changes remain atomic.
 * RU: Добавляет патч файла или его текстовые блоки в parts. Структурные изменения остаются целыми. */
static void split_file(GPtrArray *parts, const gchar *file)
{
	const gchar *first = strstr(file, "\n@@ ");
	if (!first || strstr(file, "\nnew file mode ") || strstr(file, "\ndeleted file mode ") ||
		strstr(file, "\nold mode ") || strstr(file, "\nnew mode "))
	{
		g_ptr_array_add(parts, g_strdup(file));
		return;
	}
	gchar *header = g_strndup(file, first + 1 - file);
	for (const gchar *hunk = first; hunk;)
	{
		const gchar *next = strstr(hunk + 1, "\n@@ ");
		gchar *body = next ? g_strndup(hunk + 1, next - hunk) : g_strdup(hunk + 1);
		g_ptr_array_add(parts, g_strconcat(header, body, NULL));
		g_free(body);
		hunk = next;
	}
	g_free(header);
}

/* EN: Read job's base-to-tip patch. Return ordered owned fragments, or NULL for an empty or oversized patch.
 * RU: Читает патч от base до tip из job. Возвращает фрагменты по порядку либо NULL для пустого или большого патча. */
GPtrArray *insight_investigation_fragments(Investigation *job)
{
	const gchar *args[] = {"diff", "--binary", "--full-index", "--no-renames", "--no-color", "--no-ext-diff",
		"--no-textconv", "--src-prefix=a/", "--dst-prefix=b/", job->base, job->tip, "--", "files", NULL};
	gchar *patch = insight_private_git_run(job->recipe->directory, args, NULL);
	GPtrArray *parts = NULL;
	if (patch && g_str_has_prefix(patch, "diff --git ") && strlen(patch) <= 1024 * 1024)
	{
		parts = g_ptr_array_new_with_free_func(g_free);
		for (const gchar *file = patch; file && parts->len <= 60;)
		{
			const gchar *next = strstr(file, "\ndiff --git ");
			gchar *section = next ? g_strndup(file, next + 1 - file) : g_strdup(file);
			split_file(parts, section);
			g_free(section);
			file = next ? next + 1 : NULL;
		}
		if (parts->len > 60 && job->mode != INVESTIGATE_TRANSFER)
			g_clear_pointer(&parts, g_ptr_array_unref);
		if (parts && job->mode == INVESTIGATE_TRANSFER)
		{
			g_ptr_array_set_size(parts, 0);
			g_ptr_array_add(parts, g_steal_pointer(&patch));
		}
	}
	g_free(patch);
	return parts;
}

/* EN: Apply patch in tree's index. With merge, use the embedded base blobs for a three-way apply.
 * Log Git's diagnostics on merge failure; cancel stops communication.
 * RU: Применяет patch в индексе tree. merge включает трёхстороннее применение с базовыми объектами.
 * При конфликте пишет диагностику Git в журнал. cancel прекращает работу. */
static gboolean stage_patch(Investigation *job, const gchar *tree, const gchar *patch,
	gboolean merge, GCancellable *cancel)
{
	const gchar *args[] = {"apply", "--cached", "--whitespace=nowarn", merge ? "--3way" : "--recount", "-", NULL};
	GSubprocess *child = insight_private_git_worktree(job->recipe->directory, tree, args,
		G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_PIPE);
	gchar *diagnostic = NULL;
	gboolean ok = child && g_subprocess_communicate_utf8(child, patch, cancel, NULL, &diagnostic, NULL) &&
		g_subprocess_get_successful(child);
	if (!ok && merge && diagnostic)
		insight_ai_automatic_append_log(job->log, "Git", 1, diagnostic);
	if (child && g_cancellable_is_cancelled(cancel))
	{
		g_subprocess_force_exit(child);
		g_subprocess_wait(child, NULL, NULL);
	}
	g_clear_object(&child);
	g_free(diagnostic);
	return ok;
}

/* EN: Stage mask from parts on base in the temporary tree, and return a private commit.
 * merge allows 3-way apply; failed or interrupted patches return NULL. job owns the journal.
 * RU: Накладывает маску mask из parts на base во временной копии tree и возвращает закрытый коммит.
 * merge разрешает трёхстороннее применение. При сбое или отмене возвращает NULL. Журнал принадлежит job. */
gchar *insight_investigation_commit(Investigation *job, const gchar *tree,
	const gchar *base, const GPtrArray *parts, guint64 mask, gboolean merge, GCancellable *cancel)
{
	if (g_cancellable_is_cancelled(cancel))
		return NULL;
	if (!mask)
		return g_strdup(base);
	const gchar *directory = job->recipe->directory;
	const gchar *reset[] = {"read-tree", "--reset", base, NULL};
	gchar *index = insight_experiment_worktree_run(directory, tree, reset);
	if (!index)
		return NULL;
	g_free(index);
	GString *patch = g_string_new(NULL);
	for (guint n = 0; n < parts->len; n++)
		if (mask & (G_GUINT64_CONSTANT(1) << n))
			g_string_append(patch, g_ptr_array_index(parts, n));
	gboolean applied = stage_patch(job, tree, patch->str, merge, cancel);
	g_string_free(patch, TRUE);
	if (!applied)
		return NULL;
	const gchar *write[] = {"write-tree", NULL};
	gchar *snapshot = insight_experiment_worktree_run(directory, tree, write);
	gchar *commit = NULL;
	if (snapshot && insight_private_git_object_id(g_strstrip(snapshot)))
	{
		const gchar *args[] = {"-c", "user.name=Geany Insight", "-c", "user.email=geany-insight@local",
			"commit-tree", snapshot, "-p", base, "-m", "Checked experiment fragment selection", NULL};
		commit = insight_private_git_run(directory, args, NULL);
		if (commit && !insight_private_git_object_id(g_strstrip(commit)))
			g_clear_pointer(&commit, g_free);
	}
	g_free(snapshot);
	return commit;
}

/* EN: Stage the full patch onto working and capture the exact resulting transfers from that clean snapshot.
 * job owns the prepared commit and files; tree is the index checkout. cancel stops Git apply.
 * RU: Применяет весь патч к working и сохраняет точные изменения из чистого снимка.
 * job владеет коммитом и файлами; tree задаёт копию для индекса. cancel прерывает применение. */
gboolean insight_investigation_prepare_transfer(Investigation *job, const gchar *working,
	const gchar *tree, const GPtrArray *parts, GCancellable *cancel)
{
	job->candidate = insight_investigation_commit(job, tree, working, parts, 1, TRUE, cancel);
	if (!job->candidate)
		return FALSE;
	gchar *snapshot = g_build_filename(tree, "files", NULL);
	GPtrArray *plan = insight_transfer_plan(job->recipe->directory, snapshot, working, job->candidate);
	job->files = plan ? insight_transfer_selection(plan) : NULL;
	gboolean valid = job->files && job->files->len;
	for (guint n = 0; valid && n < plan->len; n++)
	{
		TransferChange *change = g_ptr_array_index(plan, n);
		if (!change->enabled || change->conflict || change->unavailable)
			valid = FALSE;
	}
	if (valid)
	{
		for (guint n = 0; n < plan->len; n++)
		{
			TransferChange *change = g_ptr_array_index(plan, n);
			change->primary = change->destination = NULL;
		}
		g_ptr_array_set_free_func(job->files, insight_transfer_file_free);
	}
	else
		g_clear_pointer(&job->files, g_ptr_array_unref);
	g_clear_pointer(&plan, g_ptr_array_unref);
	return valid;
}

/* EN: Accept current only when its saved source tree still equals checked; editor-only metadata may change.
 * RU: Принимает current только при совпадении дерева исходников с checked. Метаданные редактора могут меняться. */
static gboolean same_sources(const gchar *directory, const gchar *checked, const gchar *current)
{
	if (!current || !checked)
		return FALSE;
	if (!strcmp(checked, current))
		return TRUE;
	const gchar *args[] = {"diff", "--name-only", "--no-ext-diff", checked, current, "--", "files", NULL};
	gchar *changes = insight_private_git_run(directory, args, NULL);
	gboolean same = changes && !*changes;
	g_free(changes);
	return same;
}

/* EN: Transfer job's exact rehearsed bytes into the still-matching project and save a restore point.
 * Set error when the project moved, a source changed or the transfer failed.
 * RU: Переносит проверенные байты job в тот же проект и сохраняет точку восстановления.
 * Заполняет error, если проект или файл изменился либо перенос не удался. */
gboolean insight_investigation_transfer(Investigation *job, GError **error)
{
	InsightAiAutomatic *recipe = job->recipe;
	gchar *root = app->project ? project_get_base_path() : NULL;
	gboolean same = root && !g_strcmp0(root, recipe->root) && !g_strcmp0(app->project->file_name, recipe->project);
	g_free(root);
	if (same)
		insight_project_git_flush();
	gchar *working = same ? insight_experiment_tip(recipe->directory, NULL) : NULL;
	if (!same_sources(recipe->directory, recipe->base, working))
	{
		g_free(working);
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "The project changed. Run the transfer rehearsal again.");
		return FALSE;
	}
	GError *problem = NULL;
	GFile *pending = insight_transfer_stage_ai(recipe->project, recipe->root, recipe->question, job->files, &problem);
	gchar *restore = problem ? NULL : insight_transfer_save(recipe->directory, working, job->candidate, job->files);
	g_free(working);
	if (!restore && !problem)
		g_set_error_literal(&problem, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not save a transfer restore point.");
	gboolean applied = restore && insight_transfer_files(recipe->root, job->files, FALSE, &problem);
	g_free(restore);
	if (applied)
		insight_transfer_publish(job->files, recipe->root, FALSE);
	insight_ai_changes_finish(pending, applied);
	if (problem)
		g_propagate_error(error, problem);
	return applied;
}
