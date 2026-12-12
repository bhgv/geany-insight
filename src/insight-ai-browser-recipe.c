/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Freeze user-selected browser scenarios outside disposable AI checkouts.
 * RU: Закрепляет выбранные пользователем сценарии браузера вне временных копий ИИ. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include <glib/gstdio.h>
#include <string.h>

/* EN: Copy filename relative to root into directory by digest and return its absolute path.
 * RU: Копирует filename относительно root в directory по хешу и возвращает абсолютный путь. */
static gchar *freeze_file(const gchar *directory, const gchar *root, const gchar *filename, GError **error)
{
	gchar *path = g_path_is_absolute(filename) ? g_strdup(filename) : g_build_filename(root, filename, NULL);
	GStatBuf info;
	gchar *text = NULL;
	gsize length = 0;
	gchar *frozen = NULL;
	if (g_stat(path, &info) == 0 && S_ISREG(info.st_mode) && info.st_size <= 32768 &&
		g_file_get_contents(path, &text, &length, error) && length <= 32768 &&
		g_utf8_validate(text, length, NULL))
	{
		gchar *folder = g_build_filename(directory, "browser-scenarios", NULL);
		gchar *digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)text, length);
		gchar *name = g_strconcat(digest, ".json", NULL);
		if (g_mkdir_with_parents(folder, 0700) == 0)
		{
			frozen = g_build_filename(folder, name, NULL);
			GFile *destination = g_file_new_for_path(frozen);
			if (!g_file_replace_contents(destination, text, length, NULL, FALSE,
				G_FILE_CREATE_PRIVATE | G_FILE_CREATE_REPLACE_DESTINATION, NULL, NULL, error))
				g_clear_pointer(&frozen, g_free);
			g_object_unref(destination);
		}
		g_free(name);
		g_free(digest);
		g_free(folder);
	}
	if (!frozen && (!error || !*error))
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
			"Choose a readable UTF-8 browser scenario file up to 32 KiB.");
	g_free(text);
	g_free(path);
	return frozen;
}

/* EN: Freeze job's explicitly selected @file test matrix, returning a diagnostic on failure.
 * RU: Закрепляет явно выбранную матрицу тестов @файл для job и сообщает причину ошибки. */
gboolean insight_ai_test_suite_freeze(InsightAiAutomatic *job, GError **error)
{
	g_clear_pointer(&job->test_suite, g_free);
	if (!g_str_has_prefix(job->test, "@"))
		return TRUE;
	job->test_suite = freeze_file(job->directory, job->root, job->test + 1, error);
	return job->test_suite != NULL;
}

/* EN: Freeze an approved Chromium plan from root for job. Recording is exclusive to explicit manual runs.
 * RU: Фиксирует план Chromium из root для job. Запись доступна только при явном ручном запуске. */
gboolean insight_ai_browser_freeze(InsightAiAutomatic *job, const gchar *root, gboolean can_record, GError **error)
{
	g_clear_pointer(&job->frozen_arguments, g_free);
	if (g_strcmp0(job->language, "chromium"))
		return TRUE;
	GString *arguments = g_string_new(NULL);
	gboolean valid = TRUE;
	gboolean frozen = FALSE;
	for (guint n = 0; valid && job->arguments && job->arguments[n]; n++)
	{
		gchar **arg = &job->arguments[n];
		if ((!can_record && (!strcmp(*arg, "--record") || g_str_has_prefix(*arg, "--record="))) ||
			g_str_has_prefix(*arg, "--scenario="))
		{
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
				"Record in the manual debugger. Specify a suite as --scenario followed by its path.");
			valid = FALSE;
			break;
		}
		if (n > 0 && !strcmp(job->arguments[n - 1], "--scenario"))
		{
			gchar *path = freeze_file(job->directory, root, *arg, error);
			if (!path)
			{
				valid = FALSE;
				break;
			}
			g_free(*arg);
			*arg = path;
			frozen = TRUE;
		}
		gchar *quoted = g_shell_quote(*arg);
		g_string_append_printf(arguments, "%s%s", n ? " " : "", quoted);
		g_free(quoted);
	}
	if (valid && frozen)
		job->frozen_arguments = g_string_free(arguments, FALSE);
	else
		g_string_free(arguments, TRUE);
	return valid;
}
