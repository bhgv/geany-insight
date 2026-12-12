/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Read project-defined command suggestions for the automatic and manual assistant dialogs.
 * RU: Считывает команды проекта для окон автоматического и ручного помощника. */

/* EN: Read npm defaults for suggested from the local project at root using python; return an owned keyfile or NULL.
 * RU: Считывает команды npm для suggested из проекта root с помощью python. Возвращает настройки или NULL. */
static GKeyFile *npm_recipe(const gchar *python, const gchar *root, const gchar *suggested)
{
	if (!python || !*python)
		return NULL;
	gchar *helper = g_build_filename(app->datadir, "insight", "tools", "ai_project_recipe.py", NULL);
	const gchar *argv[] = {python, "-I", helper, root, suggested ? suggested : "", NULL};
	gint status = 0;
	GCancellable *cancel = g_cancellable_new();
	gchar *output = insight_ai_automatic_process(root, NULL, argv, 2, cancel, &status, NULL);
	g_object_unref(cancel);
	GKeyFile *recipe = g_key_file_new();
	if (status || !g_key_file_load_from_data(recipe, output, -1, G_KEY_FILE_NONE, NULL) ||
		!g_key_file_has_group(recipe, "recipe"))
		g_clear_pointer(&recipe, g_key_file_unref);
	g_free(output);
	g_free(helper);
	return recipe;
}

/* EN: Validate the relative folder and executable in job and parse its optional launch arguments.
 * Return a translated validation error or NULL after accepting the recipe.
 * RU: Проверяет относительные пути и аргументы запуска job. Возвращает сообщение либо NULL при успехе. */
static const gchar *validate_automatic(InsightAiAutomatic *job)
{
	if (!g_strcmp0(job->cwd, "."))
		*job->cwd = '\0';
	if (g_str_has_prefix(job->executable, "./"))
		memmove(job->executable, job->executable + 2, strlen(job->executable) - 1);
	gchar *cwd = insight_experiment_build_directory(job->root, job->cwd);
	if (!cwd)
		return "Choose an existing working directory relative to the project.";
	g_free(cwd);
	if (*job->executable)
	{
		if (!g_strcmp0(job->language, "swift"))
		{
			if (!insight_ai_language_relative(job->executable, FALSE))
				return "Choose an executable path inside the project.";
		}
		else
		{
			gchar *target = insight_experiment_source_path(job->root, job->executable, TRUE);
			if (!target)
				return "Choose an executable path inside the project.";
			g_free(target);
		}
	}
	if (!*job->test && (*job->benchmark || !*job->executable))
		return "Set a test command for benchmarking, or an executable for debugging.";
	g_strfreev(job->arguments);
	job->arguments = NULL;
	if (*job->argument_text && !g_shell_parse_argv(job->argument_text, NULL, &job->arguments, NULL))
		return "Check the quotes in the program arguments.";
	GError *error = NULL;
	if (!insight_ai_browser_freeze(job, job->root, FALSE, &error))
	{
		g_clear_error(&error);
		return "Check the browser scenario path and options.";
	}
	if (!insight_ai_automatic_rule_file(job, job->rules_file, &error))
	{
		g_clear_error(&error);
		return "Check the AI rules file and the required commands.";
	}
	if (!insight_ai_test_suite_freeze(job, &error))
	{
		g_clear_error(&error);
		return "Check the test matrix file path.";
	}
	return NULL;
}
