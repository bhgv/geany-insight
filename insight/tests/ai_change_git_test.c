/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verifies the private AI Git chain against a separate repository and working tree.
 * RU: Проверяет закрытую цепочку Git ИИ рядом с отдельным репозиторием и рабочими файлами. */
#include "../../src/insight-ai-change-git.h"
#include "../../src/insight-version-store.h"
#include <glib/gstdio.h>
#include <string.h>

/* EN: Run argv and return owned output, requiring the external fixture command to succeed.
 * RU: Выполняет argv, ожидает успех тестовой команды и возвращает вывод. */
static gchar *command(const gchar *const *argv)
{
	GError *error = NULL;
	GSubprocess *child = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, &error);
	g_assert_no_error(error);
	gchar *output = NULL;
	g_assert_true(g_subprocess_communicate_utf8(child, NULL, NULL, &output, NULL, &error));
	g_assert_no_error(error);
	g_assert_true(g_subprocess_get_successful(child));
	g_object_unref(child);
	return output;
}

/* EN: Return one fixture batch for path with before/after texts and original request.
 * RU: Создаёт тестовый пакет для path с текстами before/after и исходным запросом. */
static GKeyFile *batch(const gchar *path, const gchar *before, const gchar *after)
{
	GKeyFile *key = g_key_file_new();
	g_key_file_set_integer(key, "change", "files", 1);
	g_key_file_set_int64(key, "change", "time", g_get_real_time() / G_USEC_PER_SEC);
	g_key_file_set_string(key, "change", "request", "Change sample.\nKeep this exact request.");
	g_key_file_set_string(key, "file-0", "path", path);
	g_key_file_set_string(key, "file-0", "before", before);
	g_key_file_set_string(key, "file-0", "after", after);
	return key;
}

/* EN: Run a native checkout operation and return stdout. No executable can be reached through PATH.
 * RU: Выполняет встроенную операцию рабочей копии без внешних программ в PATH. */
static gchar *operate(const gchar *history, const gchar *work, const gchar *const *args)
{
	InsightVersionOperation *op = insight_private_git_worktree(history, work, args, 0);
	gchar *output = NULL, *diagnostic = NULL;
	g_assert_true(insight_version_communicate_utf8(op, NULL, NULL, &output, &diagnostic, NULL));
	if (insight_version_status(op))
		g_test_message("%s: %s", args[0], diagnostic);
	g_assert_cmpint(insight_version_status(op), ==, 0);
	g_free(diagnostic);
	g_object_unref(op);
	return output;
}

/* EN: Save a binary source revision, branch from it, edit it and transfer the revision as a text patch.
 * RU: Сохраняет двоичный снимок, создаёт ветку, редактирует файл и переносит правку текстовым патчем. */
static void exercise_versions(const gchar *history, const gchar *root)
{
	const gchar *ref = "refs/heads/project-state";
	InsightVersionSnapshot snapshot = insight_version_begin(history, ref, "First snapshot", 1200, FALSE, NULL);
	gchar binary[] = {'a', 0, 'b'};
	GBytes *bytes = g_bytes_new_static(binary, sizeof binary);
	insight_version_set(&snapshot, "files/bin", bytes, FALSE);
	g_bytes_unref(bytes);
	bytes = g_bytes_new_static("before\n", 7);
	insight_version_set(&snapshot, "files/source", bytes, FALSE);
	g_bytes_unref(bytes);
	g_assert_true(insight_version_finish(&snapshot));
	const gchar *tip[] = {"rev-parse", "--verify", ref, NULL};
	gchar *base = insight_private_git_run(history, tip, NULL);
	g_assert_nonnull(base);
	g_strstrip(base);
	gchar *work = g_build_filename(root, "edit-copy", NULL);
	const gchar *add[] = {"worktree", "add", "--quiet", "-b", "experiments/test", work, base, NULL};
	g_free(operate(history, NULL, add));
	gchar *file = g_build_filename(work, "files", "source", NULL);
	gchar *content = NULL;
	g_assert_true(g_file_get_contents(file, &content, NULL, NULL));
	g_assert_cmpstr(content, ==, "before\n");
	g_free(content);
	g_assert_true(g_file_set_contents(file, "after\n", -1, NULL));
	const gchar *stage[] = {"add", "-A", "--", "files", NULL};
	g_free(operate(history, work, stage));
	const gchar *staged[] = {"diff", "--cached", "--name-only", NULL};
	content = operate(history, work, staged);
	g_assert_cmpstr(content, ==, "files/source\n");
	g_free(content);
	const gchar *commit[] = {"commit", "-m", "Edit sample", NULL};
	g_free(operate(history, work, commit));
	const gchar *head[] = {"rev-parse", "--verify", "HEAD", NULL};
	gchar *result = operate(history, work, head);
	g_strstrip(result);
	g_assert_cmpstr(base, !=, result);
	const gchar *bin_history[] = {"log", "--format=%H%x09%s", result, "--", "files/bin", NULL};
	content = operate(history, NULL, bin_history);
	gchar *first = g_strdup_printf("%s\tFirst snapshot\n", base);
	g_assert_cmpstr(content, ==, first);
	g_free(content);
	const gchar *file_history[] = {"log", "--format=%H%x09%s", result, "--", "files/source", NULL};
	content = operate(history, NULL, file_history);
	gchar *both = g_strdup_printf("%s\tEdit sample\n%s", result, first);
	g_assert_cmpstr(content, ==, both);
	g_free(both);
	g_free(first);
	g_free(content);
	const gchar *changed[] = {"diff", "--no-renames", "--name-only", "-z", base, result, "--", "files", NULL};
	InsightVersionOperation *op = insight_private_git_spawn(history, changed, 0);
	GBytes *changed_paths = NULL;
	g_assert_true(insight_version_communicate(op, NULL, NULL, &changed_paths, NULL, NULL));
	g_assert_cmpint(insight_version_status(op), ==, 0);
	g_assert_cmpuint(g_bytes_get_size(changed_paths), ==, sizeof "files/source");
	g_assert_cmpmem(g_bytes_get_data(changed_paths, NULL), g_bytes_get_size(changed_paths), "files/source", sizeof "files/source");
	g_bytes_unref(changed_paths);
	g_object_unref(op);
	gchar *range = g_strconcat(base, "..", result, NULL);
	const gchar *export[] = {"format-patch", "--stdout", "--no-binary", "--stat", "--no-signature", range, "--", "files", NULL};
	gchar *patch = operate(history, NULL, export);
	g_assert_nonnull(strstr(patch, "diff --git a/files/source b/files/source"));
	gchar *patch_path = g_build_filename(root, "transfer.patch", NULL);
	g_assert_true(g_file_set_contents(patch_path, patch, -1, NULL));
	gchar *comparison = g_build_filename(root, "comparison", NULL);
	const gchar *detach[] = {"worktree", "add", "--quiet", "--detach", comparison, base, NULL};
	g_free(operate(history, NULL, detach));
	const gchar *import[] = {"am", "--no-3way", "--keep-cr", "--", patch_path, NULL};
	g_free(operate(history, comparison, import));
	gchar *imported = operate(history, comparison, head);
	content = insight_ai_change_git_show(history, g_strstrip(imported), "files/source");
	g_assert_cmpstr(content, ==, "after\n");
	const gchar *remove[] = {"worktree", "remove", "--force", comparison, NULL};
	g_free(operate(history, NULL, remove));
	g_assert_false(g_file_test(comparison, G_FILE_TEST_EXISTS));
	remove[3] = work;
	g_free(operate(history, NULL, remove));
	g_free(content);
	g_free(imported);
	g_free(comparison);
	g_free(patch_path);
	g_free(patch);
	g_free(range);
	g_free(file);
	g_free(work);
	g_free(result);
	g_free(base);
}

/* EN: Verify that two history commits preserve their snapshots and leave external Git untouched.
 * RU: Проверяет сохранение снимков двух коммитов истории и независимость внешнего Git. */
int main(void)
{
	gchar *git = g_find_program_in_path("git");
	if (!git)
		return 77;
	gchar *root = g_dir_make_tmp("insight-ai-git-XXXXXX", NULL);
	g_assert_nonnull(root);
	gchar *external = g_build_filename(root, "external", NULL);
	gchar *history = g_build_filename(root, "database", NULL);
	g_assert_cmpint(g_mkdir(external, 0700), ==, 0);
	g_assert_cmpint(g_mkdir(history, 0700), ==, 0);
	const gchar *init[] = {git, "-C", external, "init", "--template=", "--quiet", NULL};
	g_free(command(init));
	gchar *path = g_build_filename(external, "source.c", NULL);
	g_assert_true(g_file_set_contents(path, "int version = 1;\n", -1, NULL));
	const gchar *add[] = {git, "-C", external, "add", "source.c", NULL};
	g_free(command(add));
	const gchar *commit_args[] = {git, "-C", external, "-c", "user.name=Fixture",
		"-c", "user.email=fixture@example.invalid", "commit", "-m", "Original source", "--quiet", NULL};
	g_free(command(commit_args));
	const gchar *head_args[] = {git, "-C", external, "rev-parse", "HEAD", NULL};
	gchar *head = command(head_args);
	g_assert_true(g_file_set_contents(path, "int version = 7;\n", -1, NULL));
	const gchar *status_args[] = {git, "-C", external, "status", "--porcelain", NULL};
	gchar *status = command(status_args);
	const gchar *ref_args[] = {git, "-C", external, "for-each-ref", "--format=%(refname)", NULL};
	gchar *refs = command(ref_args);

	gchar *external_git = g_build_filename(external, ".git", NULL);
	gchar *external_index = g_build_filename(external_git, "index", NULL);
	gchar *prior = g_build_filename(history, "history.git", NULL);
	const gchar *old_repo[] = {git, "clone", "--quiet", "--bare", external, prior, NULL};
	g_free(command(old_repo));
	gchar *old_tip = g_strdup(head);
	g_strstrip(old_tip);
	const gchar *old_ref[] = {git, "--git-dir", prior, "update-ref", "refs/heads/legacy-sample", old_tip, NULL};
	g_free(command(old_ref));
	g_free(old_tip);
	g_assert_true(g_setenv("GIT_DIR", external_git, TRUE));
	g_assert_true(g_setenv("GIT_WORK_TREE", external, TRUE));
	g_assert_true(g_setenv("GIT_INDEX_FILE", external_index, TRUE));
	gchar *old_path = g_strdup(g_getenv("PATH"));
	g_assert_true(g_setenv("PATH", history, TRUE));
	g_assert_true(insight_private_git_ensure(history));
	g_assert_false(g_file_test(prior, G_FILE_TEST_EXISTS));
	g_free(prior);
	const gchar *legacy_ref[] = {"rev-parse", "--verify", "refs/heads/legacy-sample", NULL};
	gchar *legacy = insight_private_git_run(history, legacy_ref, NULL);
	g_assert_cmpstr(legacy, ==, head);
	g_free(legacy);

	exercise_versions(history, root);
	gchar *versions = g_build_filename(history, "versions", NULL);
	g_assert_true(g_file_test(versions, G_FILE_TEST_IS_DIR));
	g_free(versions);
	GKeyFile *first = batch(path, "int version = 1;\n", "int version = 2;\n");
	GKeyFile *second = batch(path, "int version = 7;\n", "int version = 8;\n");
	g_assert_true(insight_ai_change_git_store(history, first));
	g_assert_true(insight_ai_change_git_store(history, second));
	g_key_file_unref(first);
	g_key_file_unref(second);
	g_unsetenv("GIT_DIR");
	g_unsetenv("GIT_WORK_TREE");
	g_unsetenv("GIT_INDEX_FILE");

	gchar *log = insight_ai_change_git_log(history);
	g_assert_nonnull(log);
	gchar **commits = g_strsplit(log, "\n", -1);
	g_assert_cmpuint(g_strv_length(commits), ==, 3);
	g_assert_nonnull(strchr(commits[0], '\t'));
	g_assert_nonnull(strchr(commits[1], '\t'));
	gchar *latest = insight_ai_change_git_show(history, strchr(commits[0], '\t') + 1, "after/0");
	gchar *older = insight_ai_change_git_show(history, strchr(commits[1], '\t') + 1, "after/0");
	gchar *record = insight_ai_change_git_show(history, strchr(commits[1], '\t') + 1, "record");
	g_assert_cmpstr(latest, ==, "int version = 8;\n");
	g_assert_cmpstr(older, ==, "int version = 2;\n");
	g_assert_nonnull(record);
	GKeyFile *metadata = g_key_file_new();
	g_assert_true(g_key_file_load_from_data(metadata, record, strlen(record), G_KEY_FILE_NONE, NULL));
	gchar *request = g_key_file_get_string(metadata, "change", "request", NULL);
	g_assert_cmpstr(request, ==, "Change sample.\nKeep this exact request.");
	g_free(request);
	g_key_file_unref(metadata);
	g_free(record);
	g_free(older);
	g_free(latest);
	g_strfreev(commits);
	g_free(log);

	if (old_path)
		g_setenv("PATH", old_path, TRUE);
	else
		g_unsetenv("PATH");
	g_free(old_path);
	gchar *current_head = command(head_args);
	gchar *current_status = command(status_args);
	gchar *current_refs = command(ref_args);
	g_assert_cmpstr(current_head, ==, head);
	g_assert_cmpstr(current_status, ==, status);
	g_assert_cmpstr(current_refs, ==, refs);
	g_free(current_head);
	g_free(current_status);
	g_free(current_refs);
	g_free(head);
	g_free(status);
	g_free(refs);
	g_free(external_index);
	g_free(external_git);
	g_free(path);
	g_free(history);
	g_free(external);
	g_free(root);
	g_free(git);
	return 0;
}
