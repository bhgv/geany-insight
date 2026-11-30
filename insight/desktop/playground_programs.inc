/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Selects the language tools and launches Lua and Python Playground scripts.
 * RU: Подбирает инструментарий и запускает скрипты Playground на Lua и Python. */

#ifdef G_OS_WIN32
# define LUA_PLAYGROUND_PROGRAM "geany-insight-lua-playground.exe"
#else
# define LUA_PLAYGROUND_PROGRAM "geany-insight-lua-playground"
#endif

#include "shell_program.inc"
#include "java_program.inc"

/* EN: Launch the new snapshot in run using options. Return false with error
 * when the interpreter or helper cannot be started.
 * RU: Запускает новый снимок run по options. Возвращает false с error,
 * если не удалось запустить интерпретатор или вспомогательную программу. */
static gboolean start_program(InsightPlaygroundRun *run, const InsightPlaygroundOptions *options,
	GError **error)
{
	if (options->language == INSIGHT_PLAYGROUND_SWIFT)
	{
		gchar *logger = run->preparing ? g_build_filename(options->tools_directory,
			"swift_playground_logger.swift", NULL) : NULL;
		gboolean started = spawn_swift(run, logger, error);
		g_free(logger);
		return started;
	}

	GSubprocessLauncher *launcher = g_subprocess_launcher_new(
		G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE);
	if (run->working_directory)
		g_subprocess_launcher_set_cwd(launcher, run->working_directory);
	const gchar *events = run->events ? run->events : "";
	const gchar *filename = options->filename ? options->filename : "<playground>";
	if (options->language == INSIGHT_SCRIPT_BASH || options->language == INSIGHT_SCRIPT_ASH)
		spawn_shell(run, options, launcher, error);
	else if (options->language == INSIGHT_SCRIPT_JAVA)
		spawn_java(run, options, launcher, error);
	else if (options->language == INSIGHT_PLAYGROUND_LUA)
	{
		gchar *program = g_build_filename(options->tools_directory, LUA_PLAYGROUND_PROGRAM, NULL);
		const gchar *argv[] = {program, run->snapshot, filename, events, run->value ? "1" : "0", NULL};
		run->process = g_subprocess_launcher_spawnv(launcher, argv, error);
		g_free(program);
	}
	else
	{
		const gchar *configured = g_getenv("GEANY_INSIGHT_PYTHON");
		gchar *python = g_find_program_in_path(configured && *configured ? configured : "python3");
		if (!python && (!configured || !*configured))
			python = g_find_program_in_path("python");
		if (python)
		{
			gchar *helper = g_build_filename(options->tools_directory, "python_playground.py", NULL);
			const gchar *mode = !run->value ? "off" : options->python_expressions ? "expressions" : "watch";
			const gchar *argv[] = {python, "-u", "-B", helper, run->snapshot, filename, events,
				mode, options->selection ? "1" : "0", NULL};
			g_subprocess_launcher_setenv(launcher, "PYTHONIOENCODING", "UTF-8", TRUE);
			run->process = g_subprocess_launcher_spawnv(launcher, argv, error);
			g_free(helper);
			g_free(python);
		}
		else
			g_set_error_literal(error, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT,
				"Python 3 not found; set GEANY_INSIGHT_PYTHON to its executable");
	}

	g_object_unref(launcher);
	if (!run->process)
		return FALSE;
	run->cancel_input = g_cancellable_new();
	observe_process(run, TRUE);
	return TRUE;
}
