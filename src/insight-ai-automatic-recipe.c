/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Persist automatic recipes and enforce optional user-selected candidate rules.
 * RU: Сохраняет параметры автоматики и применяет выбранные пользователем правила проверки правок. */
#include "geany.h"
#include "app.h"
#include "insight-ai-automatic.h"
#include "insight-ai-language-debug.h"
#include "../insight/desktop/ai_client.h"
#include <glib/gstdio.h>
#include <string.h>

/* EN: Read key from the run record, returning owned text or an empty string.
 * RU: Читает key из record запуска, возвращая строку либо пустой текст. */
static gchar *value(GKeyFile *record, const gchar *key)
{
	gchar *text = g_key_file_get_string(record, "run", key, NULL);
	return text ? text : g_strdup("");
}

/* EN: Read an optional rules keyfile from file in job's project. Return FALSE with error if invalid.
 * RU: Читает необязательные правила file из проекта job. При ошибке возвращает FALSE и error. */
gboolean insight_ai_automatic_rule_file(InsightAiAutomatic *job, const gchar *file, GError **error)
{
	g_clear_pointer(&job->rules, g_free);
	if (!file || !*file)
	{
		gchar *defaults = g_build_filename(job->root, ".geany-insight-ai.ini", NULL);
		gboolean exists = g_file_test(defaults, G_FILE_TEST_EXISTS);
		g_free(defaults);
		if (!exists)
			return insight_ai_automatic_rules(job, error);
		file = ".geany-insight-ai.ini";
	}
	gchar *path = g_path_is_absolute(file) ? g_strdup(file) : g_build_filename(job->root, file, NULL);
	GStatBuf info;
	gsize length = 0;
	gboolean read = g_stat(path, &info) == 0 && S_ISREG(info.st_mode) && info.st_size <= 16384 &&
		g_file_get_contents(path, &job->rules, &length, error) && length <= 16384 &&
		g_utf8_validate(job->rules, length, NULL);
	g_free(path);
	if (!read)
	{
		g_clear_pointer(&job->rules, g_free);
		if (!error || !*error)
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Choose a UTF-8 rules file up to 16 KiB.");
		return FALSE;
	}
	return insight_ai_automatic_rules(job, error);
}

/* EN: Match command text against exact literals allowed for the current recipe.
 * RU: Сравнивает текст команды command с явно разрешёнными командами текущего рецепта. */
static gboolean allowed_command(const gchar *command, gchar **allow)
{
	if (!command || !*command)
		return TRUE;
	for (guint n = 0; allow && allow[n]; n++)
		if (!strcmp(command, allow[n]))
			return TRUE;
	return FALSE;
}

/* EN: Decode job's frozen rules and validate required stages and minimum timing gain.
 * RU: Разбирает закреплённые правила job и проверяет обязательные этапы и минимальный выигрыш. */
gboolean insight_ai_automatic_rules(InsightAiAutomatic *job, GError **error)
{
	g_clear_pointer(&job->allow_paths, g_strfreev);
	g_clear_pointer(&job->deny_paths, g_strfreev);
	g_clear_pointer(&job->input_paths, g_strfreev);
	job->minimum_gain = 3;
	job->required = 0;
	job->independent_candidates = FALSE;
	if (!job->rules || !*job->rules)
		return TRUE;
	GKeyFile *rules = g_key_file_new();
	gboolean valid = g_key_file_load_from_data(rules, job->rules, -1, G_KEY_FILE_NONE, error);
	if (valid)
	{
		gsize count = 0;
		gchar **keys = g_key_file_get_keys(rules, "rules", &count, error);
		valid = keys != NULL;
		for (guint n = 0; valid && n < count; n++)
			valid = !strcmp(keys[n], "allow") || !strcmp(keys[n], "protect") ||
				!strcmp(keys[n], "require") || !strcmp(keys[n], "minimum-gain") || !strcmp(keys[n], "inputs") ||
				!strcmp(keys[n], "commands") || !strcmp(keys[n], "max-seconds") ||
				!strcmp(keys[n], "max-attempts") || !strcmp(keys[n], "independent-candidates");
		g_strfreev(keys);
	}
	if (valid)
	{
		job->allow_paths = g_key_file_get_string_list(rules, "rules", "allow", NULL, NULL);
		job->deny_paths = g_key_file_get_string_list(rules, "rules", "protect", NULL, NULL);
		job->input_paths = g_key_file_get_string_list(rules, "rules", "inputs", NULL, NULL);
		for (guint n = 0; valid && job->input_paths && job->input_paths[n]; n++)
			valid = n < 64 && insight_ai_language_relative(job->input_paths[n], FALSE);
		if (g_key_file_has_key(rules, "rules", "commands", NULL))
		{
			gchar **commands = g_key_file_get_string_list(rules, "rules", "commands", NULL, NULL);
			valid = valid && commands && g_strv_length(commands) <= 24 &&
				allowed_command(job->build, commands) && allowed_command(job->test, commands) &&
				allowed_command(job->benchmark, commands);
			g_strfreev(commands);
		}
		const gchar *limits[] = {"max-seconds", "max-attempts"};
		guint *settings[] = {&job->timeout, &job->attempts};
		const guint lows[] = {5, 1}, highs[] = {1800, 3};
		for (guint n = 0; valid && n < G_N_ELEMENTS(limits); n++)
			if (g_key_file_has_key(rules, "rules", limits[n], NULL))
			{
				guint cap = (guint)g_key_file_get_integer(rules, "rules", limits[n], NULL);
				valid = cap >= lows[n] && cap <= highs[n];
				if (valid)
					*settings[n] = MIN(*settings[n], cap);
			}
		if (g_key_file_has_key(rules, "rules", "independent-candidates", NULL))
		{
			GError *problem = NULL;
			job->independent_candidates = g_key_file_get_boolean(rules, "rules", "independent-candidates", &problem);
			valid = valid && !problem;
			g_clear_error(&problem);
		}
		gchar **stages = g_key_file_get_string_list(rules, "rules", "require", NULL, NULL);
		for (guint n = 0; stages && stages[n] && valid; n++)
		{
			if (!strcmp(stages[n], "build") && *job->build)
				job->required |= AUTO_REQUIRE_BUILD;
			else if (!strcmp(stages[n], "test") && *job->test)
				job->required |= AUTO_REQUIRE_TEST;
			else if (!strcmp(stages[n], "debug") && *job->executable)
				job->required |= AUTO_REQUIRE_DEBUG;
			else
				valid = FALSE;
		}
		g_strfreev(stages);
		if (g_key_file_has_key(rules, "rules", "minimum-gain", NULL))
		{
			GError *problem = NULL;
			gint gain = g_key_file_get_integer(rules, "rules", "minimum-gain", &problem);
			valid = valid && !problem && gain >= 1 && gain <= 99 && *job->benchmark;
			if (valid)
				job->minimum_gain = gain;
			g_clear_error(&problem);
		}
	}
	if (!valid && (!error || !*error))
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
			"Check the rules keys, required commands and minimum-gain benchmark.");
	g_key_file_unref(rules);
	return valid;
}

/* EN: Test whether a case-folded project path matches any of patterns.
 * RU: Проверяет путь проекта path без учёта регистра по шаблонам patterns. */
static gboolean matches_pattern(gchar **patterns, const gchar *path)
{
	for (guint n = 0; patterns && patterns[n]; n++)
	{
		gchar *pattern = g_utf8_casefold(patterns[n], -1);
		gboolean found = g_pattern_match_simple(pattern, path);
		g_free(pattern);
		if (found)
			return TRUE;
	}
	return FALSE;
}

/* EN: Return an explanatory rejection for an out-of-scope file in job's sources, or NULL.
 * RU: Возвращает причину отказа для недопустимого файла sources в job либо NULL. */
gchar *insight_ai_automatic_path_rejection(const InsightAiAutomatic *job, const GPtrArray *sources)
{
	for (guint n = 0; n < sources->len; n++)
	{
		const InsightAiFile *file = sources->pdata[n];
		gchar *path = g_utf8_casefold(file->name, -1);
		gboolean forbidden = matches_pattern(job->deny_paths, path) ||
			(job->allow_paths && !matches_pattern(job->allow_paths, path));
		for (guint k = 0; job->input_paths && job->input_paths[k] && !forbidden; k++)
		{
			gchar *input = g_utf8_casefold(job->input_paths[k], -1);
			forbidden = !strcmp(input, path);
			g_free(input);
		}
		g_free(path);
		if (forbidden)
			return g_strdup_printf("Candidate rejected by file rules: %s", file->name);
	}
	return NULL;
}

/* EN: Restore run inputs from record into job, preserving frozen scenario and rule data.
 * RU: Восстанавливает параметры record в job с сохранёнными сценариями и правилами. */
gboolean insight_ai_automatic_restore_recipe(InsightAiAutomatic *job, GKeyFile *record, GError **error)
{
	job->cwd = value(record, "cwd");
	job->build = value(record, "build");
	job->test = value(record, "test");
	job->test_suite = g_key_file_get_string(record, "run", "test-suite", NULL);
	job->benchmark = value(record, "benchmark");
	job->executable = value(record, "executable");
	job->language = value(record, "language");
	if (!*job->language)
	{
		g_free(job->language);
		job->language = g_strdup("gdb");
	}
	job->argument_text = value(record, "arguments");
	job->rules = g_key_file_get_string(record, "run", "rules", NULL);
	job->timeout = CLAMP(g_key_file_get_integer(record, "run", "timeout", NULL), 5, 1800);
	job->attempts = CLAMP(g_key_file_get_integer(record, "run", "attempts", NULL), 1, 3);
	job->regression = g_key_file_get_boolean(record, "run", "generate-regression", NULL);
	job->fixed_regression_path = g_key_file_get_string(record, "run", "regression-path", NULL);
	job->fixed_regression_text = g_key_file_get_string(record, "run", "regression-source", NULL);
	job->regression |= job->fixed_regression_path && job->fixed_regression_text;
	job->profile = g_key_file_get_boolean(record, "run", "collect-profile", NULL);
	return (!*job->argument_text || g_shell_parse_argv(job->argument_text, NULL, &job->arguments, error)) &&
		insight_ai_automatic_rules(job, error);
}

/* EN: Use a native Python interpreter and installed helpers for local checks in job.
 * RU: Подключает локальный Python и установленные инструменты проверки к job. */
void insight_ai_automatic_local_recipe(InsightAiAutomatic *job)
{
	if (!job->python)
		job->python = g_find_program_in_path("python3");
	if (!job->python)
		job->python = g_strdup("python");
	job->helper = g_build_filename(app->datadir, "insight", "tools", "ai_client.py", NULL);
	job->debug_helper = g_build_filename(app->datadir, "insight", "tools", "ai_automatic_debug.py", NULL);
	job->profile_helper = g_build_filename(app->datadir, "insight", "tools", "ai_automatic_profile.py", NULL);
	job->regression_helper = g_build_filename(app->datadir, "insight", "tools", "ai_automatic_regression.py", NULL);
	job->control = insight_ai_control_new();
}
