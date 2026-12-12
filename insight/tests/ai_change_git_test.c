/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verifies the private AI Git chain against a separate repository and working tree.
 * RU: Проверяет закрытую цепочку Git ИИ рядом с отдельным репозиторием и рабочими файлами. */
#include "../../src/insight-ai-change-git.h"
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
	g_assert_true(g_setenv("GIT_DIR", external_git, TRUE));
	g_assert_true(g_setenv("GIT_WORK_TREE", external, TRUE));
	g_assert_true(g_setenv("GIT_INDEX_FILE", external_index, TRUE));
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
