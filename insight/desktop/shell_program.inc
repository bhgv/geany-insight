/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Launches Bash and ash snapshots and controls their step gates.
 * RU: Запускает снимки Bash и ash и управляет пошаговыми остановками. */

#ifdef G_OS_UNIX
/* EN: Put the child in its own session before exec. data is unused.
 * RU: Помещает дочерний процесс в собственный сеанс до exec. data не используется. */
static void shell_child_setup(gpointer data)
{
	(void)data;
	if (setsid() < 0)
		_exit(126);
}
#endif

/* EN: Start the selected shell for run using options and launcher. Report launch errors.
 * RU: Запускает выбранную оболочку run через launcher по options. Сообщает ошибки запуска. */
static void spawn_shell(InsightPlaygroundRun *run, const InsightPlaygroundOptions *options,
	GSubprocessLauncher *launcher, GError **error)
{
	gboolean ash = options->language == INSIGHT_SCRIPT_ASH;
	gchar *program = g_find_program_in_path(ash ? "ash" : "bash");
	const gchar *applet = NULL;
	if (ash && !program)
	{
		program = g_find_program_in_path("busybox");
		applet = "ash";
	}
	if (!program)
	{
		g_set_error_literal(error, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT,
			ash ? "Install ash or BusyBox with the ash applet" : "Install Bash and make bash available in PATH");
		return;
	}

#ifdef G_OS_UNIX
	g_subprocess_launcher_set_child_setup(launcher, shell_child_setup, NULL, NULL);
#endif
	if (options->shell_paused || options->shell_check)
	{
		g_subprocess_launcher_unsetenv(launcher, "BASH_ENV");
		g_subprocess_launcher_unsetenv(launcher, "ENV");
	}

	if (options->shell_paused)
	{
#ifdef G_OS_UNIX
		const gchar *configured = g_getenv("GEANY_INSIGHT_PYTHON");
		gchar *python = g_find_program_in_path(configured && *configured ? configured : "python3");
		if (!python && (!configured || !*configured))
			python = g_find_program_in_path("python");
		if (python)
		{
			gchar *helper = g_build_filename(options->tools_directory, "shell_debug.py", NULL);
			run->shell_control = g_build_filename(run->directory, "control", NULL);
			const gchar *argv[] = {python, "-I", "-u", helper, run->snapshot, run->events,
				run->shell_control, program, applet, NULL};
			if (g_file_set_contents(run->shell_control, "", 0, error))
				run->process = g_subprocess_launcher_spawnv(launcher, argv, error);
			g_free(helper);
			g_free(python);
		}
		else
			g_set_error_literal(error, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT, "Python 3 is required for shell stepping");
#else
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
			"Shell stepping requires a POSIX host");
#endif
	}
	else
	{
		const gchar *argv[6];
		guint count = 0;
		argv[count++] = program;
		if (applet)
			argv[count++] = applet;
		if (options->shell_check)
			argv[count++] = "-n";
		argv[count++] = run->snapshot;
		argv[count] = NULL;
		run->process = g_subprocess_launcher_spawnv(launcher, argv, error);
	}

#ifdef G_OS_UNIX
	if (run->process)
	{
		guint64 id = 0;
		const gchar *identifier = g_subprocess_get_identifier(run->process);
		if (identifier && g_ascii_string_to_unsigned(identifier, 10, 1, G_MAXINT, &id, NULL))
			run->shell_group = id;
	}
#endif
	g_free(program);
}

/* EN: Release run's gate at line. continuous disables later pauses. Return false with error on I/O failure.
 * RU: Снимает остановку run на строке line. continuous отключает следующие паузы. При сбое возвращает false с error. */
gboolean insight_script_resume(InsightPlaygroundRun *run, guint line, gboolean continuous, GError **error)
{
	if (!run || !run->shell_control || !run->waiting || !line)
		return FALSE;
	gchar *record = g_strdup_printf("%u %s\n", line, continuous ? "continue" : "step");
	gboolean sent = g_file_set_contents(run->shell_control, record, -1, error);
	g_free(record);
	return sent;
}
