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

/* EN: Append options' positional arguments to argv when executing a script.
 * RU: Добавляет в argv позиционные аргументы options при выполнении скрипта. */
static void append_shell_arguments(GPtrArray *argv, const InsightPlaygroundOptions *options)
{
	if (!options->shell_check && options->shell_arguments)
		for (const gchar *const *arg = options->shell_arguments; *arg; arg++)
			g_ptr_array_add(argv, (gpointer)*arg);
	g_ptr_array_add(argv, NULL);
}

/* EN: Start the shell for run using options and launcher. Report interpreter or spawn failures in error.
 * RU: Запускает оболочку run через launcher по options. Сообщает сбои запуска через error. */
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
	if (options->shell_check)
		g_subprocess_launcher_setenv(launcher, "LC_ALL", "C", TRUE);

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
			const gchar *prefix[] = {python, "-I", "-u", helper, run->snapshot, run->events,
				run->shell_control, program, applet ? applet : ""};
			GPtrArray *argv = g_ptr_array_sized_new(G_N_ELEMENTS(prefix) + 1);
			for (guint i = 0; i < G_N_ELEMENTS(prefix); i++)
				g_ptr_array_add(argv, (gpointer)prefix[i]);
			append_shell_arguments(argv, options);
			if (g_file_set_contents(run->shell_control, "", 0, error) &&
				insight_script_breakpoints(run, options->shell_breakpoints, error))
				run->process = g_subprocess_launcher_spawnv(launcher, (const gchar *const *)argv->pdata, error);
			g_ptr_array_unref(argv);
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
		GPtrArray *argv = g_ptr_array_new();
		g_ptr_array_add(argv, program);
		if (applet)
			g_ptr_array_add(argv, (gpointer)applet);
		if (options->shell_check)
			g_ptr_array_add(argv, (gpointer)"-n");
		g_ptr_array_add(argv, run->snapshot);
		append_shell_arguments(argv, options);
		run->process = g_subprocess_launcher_spawnv(launcher, (const gchar *const *)argv->pdata, error);
		g_ptr_array_unref(argv);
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

/* EN: Atomically send action and argument to run's gate at line. Report write failures through error.
 * RU: Атомарно передаёт action и argument на остановку run в строке line. Сообщает ошибки записи через error. */
static gboolean shell_request(InsightPlaygroundRun *run, guint line, const gchar *action,
	const gchar *argument, GError **error)
{
	if (!run || !run->shell_control || !run->waiting || !line)
		return FALSE;
	gchar *record = g_strdup_printf("%u %u %s %s\n", line, ++run->shell_serial, action, argument);
	gboolean sent = g_file_set_contents(run->shell_control, record, -1, error);
	g_free(record);
	return sent;
}

/* EN: Release run's gate at line. Stop at target or breakpoints during continuous execution.
 * Return false on an inactive run or set error on write failure.
 * RU: Снимает паузу run на line. При продолжении останавливается на target или точках останова.
 * Возвращает false для неактивного запуска; при сбое записи задаёт error. */
gboolean insight_script_resume(InsightPlaygroundRun *run, guint line, gboolean continuous,
	guint target, GError **error)
{
	gchar argument[16];
	g_snprintf(argument, sizeof argument, "%u", target);
	return shell_request(run, line, target ? "until" : continuous ? "continue" : "step", argument, error);
}

/* EN: Replace newline-separated breakpoint lines for run. Return false with error on write failure.
 * RU: Заменяет строки точек останова lines для run. При сбое записи возвращает false с error. */
gboolean insight_script_breakpoints(InsightPlaygroundRun *run, const gchar *lines, GError **error)
{
	if (!run || !run->shell_control)
		return FALSE;
	gchar *path = g_build_filename(run->directory, "breakpoints", NULL);
	gboolean saved = g_file_set_contents(path, lines ? lines : "", -1, error);
	g_free(path);
	return saved;
}

/* EN: Request variable name at run's paused line. Return false for an inactive run or a write error.
 * RU: Запрашивает переменную name на паузе run в строке line. Возвращает false при сбое записи error или вне сеанса. */
gboolean insight_script_inspect(InsightPlaygroundRun *run, guint line, const gchar *name, GError **error)
{
	return shell_request(run, line, "inspect", name, error);
}
