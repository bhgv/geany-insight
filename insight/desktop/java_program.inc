/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Launches the JDK helper and sends debugger commands to it.
 * RU: Запускает помощник JDK и передаёт ему команды отладчика. */

/* EN: Find the Java launcher using an explicit override, JAVA_HOME or PATH.
 * RU: Ищет java по заданному пути, JAVA_HOME или PATH. */
static gchar *java_executable(void)
{
	const gchar *override = g_getenv("GEANY_INSIGHT_JAVA");
	if (override && *override)
		return g_find_program_in_path(override);
	const gchar *home = g_getenv("JAVA_HOME");
	if (home && *home)
	{
#ifdef G_OS_WIN32
		const gchar *name = "java.exe";
#else
		const gchar *name = "java";
#endif
		gchar *candidate = g_build_filename(home, "bin", name, NULL);
		gchar *program = g_find_program_in_path(candidate);
		g_free(candidate);
		if (program)
			return program;
	}
	return g_find_program_in_path("java");
}

#ifdef G_OS_WIN32
/* EN: Own process and its descendants in a job. Return NULL if assignment fails.
 * RU: Помещает process и потомков в Job Object. При сбое возвращает NULL. */
static HANDLE java_process_job(GSubprocess *process)
{
	guint64 id = 0;
	const gchar *identifier = g_subprocess_get_identifier(process);
	if (!identifier || !g_ascii_string_to_unsigned(identifier, 10, 1, G_MAXUINT32, &id, NULL))
		return NULL;
	HANDLE child = OpenProcess(PROCESS_TERMINATE | PROCESS_SET_QUOTA, FALSE, (DWORD)id);
	HANDLE job = CreateJobObjectW(NULL, NULL);
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
	limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	gboolean assigned = child && job &&
		SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits) &&
		AssignProcessToJobObject(job, child);
	if (child)
		CloseHandle(child);
	if (job && !assigned)
		CloseHandle(job);
	return assigned ? job : NULL;
}
#endif

/* EN: Start run's Java helper with options and launcher, returning launch failures via error.
 * RU: Запускает помощник Java для run с options через launcher. Сообщает сбои в error. */
static void spawn_java(InsightPlaygroundRun *run, const InsightPlaygroundOptions *options,
	GSubprocessLauncher *launcher, GError **error)
{
	gchar *program = java_executable();
	if (!program)
	{
		g_set_error_literal(error, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT, "Install JDK 17 or newer to run Java");
		return;
	}
#ifdef G_OS_UNIX
	g_subprocess_launcher_set_child_setup(launcher, script_child_setup, NULL, NULL);
#endif
	gchar *helper = g_build_filename(options->tools_directory, "JavaRunner.java", NULL);
	run->debug_control = g_build_filename(run->directory, "control", NULL);
	const gchar *argv[] = {program, "-Dfile.encoding=UTF-8", "--add-modules", "jdk.compiler,jdk.jdi",
		helper, options->java_mode, run->snapshot, run->events, run->debug_control,
		options->filename ? options->filename : "", NULL};
	if (g_file_set_contents(run->debug_control, "", 0, error) &&
		insight_script_breakpoints(run, options->breakpoints, error))
		run->process = g_subprocess_launcher_spawnv(launcher, argv, error);
#ifdef G_OS_UNIX
	if (run->process)
	{
		guint64 id = 0;
		const gchar *identifier = g_subprocess_get_identifier(run->process);
		if (identifier && g_ascii_string_to_unsigned(identifier, 10, 1, G_MAXINT, &id, NULL))
			run->script_group = id;
	}
#endif
#ifdef G_OS_WIN32
	if (run->process && !(run->java_job = java_process_job(run->process)))
	{
		g_subprocess_force_exit(run->process);
		g_subprocess_wait(run->process, NULL, NULL);
		g_clear_object(&run->process);
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not manage the Java process group");
	}
#endif
	g_free(helper);
	g_free(program);
}

/* EN: Send a unique step or continue command to run. Report an I/O failure in error.
 * RU: Передаёт уникальную команду step для запуска run. Сообщает ошибку записи в error. */
gboolean insight_java_resume(InsightPlaygroundRun *run, const gchar *step, GError **error)
{
	if (!run || !run->waiting)
		return FALSE;
	gchar *record = g_strdup_printf("%u %s\n", ++run->java_serial, step);
	gboolean sent = g_file_set_contents(run->debug_control, record, -1, error);
	g_free(record);
	return sent;
}
