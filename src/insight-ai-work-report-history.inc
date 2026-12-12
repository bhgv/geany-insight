/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Read private Git history and retain bounded file details for the daily work report.
 * RU: Читает закрытую Git-историю и хранит ограниченные сведения о файлах для дневного отчёта. */

/* EN: Free day and its owned date and file summary.
 * RU: Освобождает day, его дату и сводку по файлам. */
static void day_free(gpointer day)
{
	ReportDay *row = day;
	g_free(row->date);
	g_hash_table_unref(row->files);
	g_free(row);
}

/* EN: Release report after its window and worker finish.
 * RU: Освобождает report после закрытия окна и завершения фоновой задачи. */
static void report_free(gpointer report)
{
	WorkReport *view = report;
	g_clear_object(&view->table);
	g_clear_object(&view->file_table);
	g_clear_object(&view->cancel);
	g_clear_pointer(&view->rows, g_ptr_array_unref);
	g_hash_table_unref(view->days);
	g_hash_table_unref(view->files);
	g_string_chunk_free(view->revisions);
	g_free(view->directory);
	g_free(view->since);
	g_free(view->until);
	g_free(view->project);
	g_free(view->root);
	g_free(view->range);
	g_free(view);
}

/* EN: Return or create the day in view corresponding to a Git commit timestamp.
 * RU: Возвращает или создаёт день view по времени коммита Git. */
static ReportDay *report_day(WorkReport *view, const gchar *timestamp)
{
	GDateTime *time = g_date_time_new_from_unix_local(g_ascii_strtoll(timestamp, NULL, 10));
	if (!time)
		return NULL;
	gchar *date = g_date_time_format(time, "%Y-%m-%d");
	g_date_time_unref(time);
	ReportDay *day = g_hash_table_lookup(view->days, date);
	if (day)
	{
		g_free(date);
		return day;
	}
	day = g_new0(ReportDay, 1);
	day->date = date;
	day->files = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
	g_hash_table_insert(view->days, date, day);
	return day;
}

/* EN: Count operation for path in files and capture boundaries from newest-to-oldest commit/parent.
 * view bounds file details; empty paths represent grouped rows without snapshots.
 * RU: Учитывает operation для path в files и сохраняет границы commit/parent при обходе от новых к старым.
 * view ограничивает подробности; пустой путь обозначает группу без снимков. */
static void count_file(WorkReport *view, GHashTable *files, const gchar *path, guint operation,
	const gchar *commit, const gchar *parent)
{
	ReportFileActivity *activity = g_hash_table_lookup(files, path);
	if (!activity)
	{
		if (view->file_details >= FILE_DETAIL_LIMIT || strlen(path) > 8192)
		{
			view->limited_details = TRUE;
			return;
		}
		activity = g_new0(ReportFileActivity, 1);
		if (*path)
		{
			activity->after = operation == REMOVED ? NULL : commit;
			activity->last_before = operation == ADDED ? NULL : parent;
		}
		g_hash_table_insert(files, g_strdup(path), activity);
		view->file_details++;
	}
	if (*path)
		activity->before = operation == ADDED ? NULL : parent;
	activity->counts[operation]++;
}

/* EN: Count status for tree path in day and view and record commit/parent endpoints.
 * RU: Учитывает status пути Git в day и view и сохраняет границы commit/parent. */
static void count_path(WorkReport *view, ReportDay *day, const gchar *path, gchar status,
	const gchar *commit, const gchar *parent)
{
	gboolean regular = g_str_has_prefix(path, "files/");
	if (!day || (!regular && !g_str_has_prefix(path, "other/")))
		return;
	guint operation;
	switch (status)
	{
		case 'A': operation = ADDED; break;
		case 'D': operation = REMOVED; break;
		case 'M': operation = SAVED; break;
		default: return;
	}
	day->counts[operation]++;
	const gchar *relative = regular && g_utf8_validate(path, -1, NULL) ? path + strlen("files/") : "";
	count_file(view, view->files, relative, operation, commit, parent);
	count_file(view, day->files, relative, operation, commit, parent);
}

/* EN: Check whether text is a complete Git object ID for a captured history boundary.
 * RU: Проверяет, содержит ли text полный идентификатор объекта Git для захваченной границы истории. */
static gboolean report_object_id(const gchar *text)
{
	return text && (strlen(text) == 40 || strlen(text) == 64) &&
		strspn(text, "0123456789abcdef") == strlen(text);
}

/* EN: Decode the timestamp, commit and first parent from token for view. Return FALSE for malformed records.
 * RU: Извлекает время, коммит и первого родителя из token для view. Возвращает FALSE при повреждённой записи. */
static gboolean decode_commit(WorkReport *view, const gchar *token, ReportDay **day,
	const gchar **commit, const gchar **parent)
{
	gchar **fields = g_strsplit(token + 1, "	", 3);
	gboolean valid = g_strv_length(fields) == 3 && report_object_id(fields[1]);
	if (valid)
	{
		gchar *end = strchr(fields[2], ' ');
		if (end)
			*end = '\0';
		valid = !*fields[2] || report_object_id(fields[2]);
		if (valid)
		{
			*day = report_day(view, fields[0]);
			*commit = g_string_chunk_insert_const(view->revisions, fields[1]);
			*parent = *fields[2] ? g_string_chunk_insert_const(view->revisions, fields[2]) : NULL;
		}
	}
	g_strfreev(fields);
	return valid;
}

/* EN: Read one NUL-terminated Git field from input. Report missing terminators through error and honor cancel.
 * RU: Читает поле Git до NUL из input. Отсутствие разделителя сообщает через error, учитывает cancel. */
static gchar *next_field(GDataInputStream *input, GCancellable *cancel, GError **error)
{
	gsize length;
	gchar *field = g_data_input_stream_read_upto(input, "", 1, &length, cancel, error);
	if (field && g_data_input_stream_read_byte(input, cancel, error) == 0 && !*error)
		return field;
	g_free(field);
	return NULL;
}

/* EN: Count file operations or AI batches from rev in view. Return FALSE on failed or cancelled Git reads.
 * RU: Считает операции с файлами или правки ИИ из rev для view. Возвращает FALSE при сбое или отмене Git. */
static gboolean read_commits(WorkReport *view, const gchar *rev, gboolean ai, GCancellable *cancel)
{
	const gchar *args[] = {"log", "--max-count=501", ai ? "--format=T%ct" : "--format=T%ct%x09%H%x09%P",
		"-z", "--first-parent", "--no-renames", "--root",
		view->since, view->until, rev, ai ? NULL : "--name-status", NULL};
	GSubprocess *child = insight_private_git_spawn(view->directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	if (!child)
		return FALSE;

	GDataInputStream *input = g_data_input_stream_new(g_subprocess_get_stdout_pipe(child));
	GError *error = NULL;
	gchar *field;
	ReportDay *day = NULL;
	const gchar *commit = NULL, *parent = NULL;
	guint commits = 0;
	gboolean limited = FALSE;
	while ((field = next_field(input, cancel, &error)))
	{
		const gchar *token = field;
		while (*token == '\n')
			token++;
		if (*token == 'T' && g_ascii_isdigit(token[1]))
		{
			if (++commits > COMMIT_LIMIT)
			{
				limited = TRUE;
				g_free(field);
				break;
			}
			if (ai)
			{
				day = report_day(view, token + 1);
				if (day)
					day->counts[AI_BATCHES]++;
			}
			else if (!decode_commit(view, token, &day, &commit, &parent))
				g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid project history commit");
		}
		else if (!ai && *token)
		{
			gchar *path = next_field(input, cancel, &error);
			if (!path)
			{
				g_free(field);
				if (!error)
					g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Incomplete project history record");
				break;
			}
			count_path(view, day, path, *token, commit, parent);
			g_free(path);
		}
		g_free(field);
		if (error)
			break;
	}
	view->truncated |= limited;
	if (!ai)
		view->project_truncated = limited;
	if (limited || error)
		g_subprocess_force_exit(child);
	gboolean ok = g_subprocess_wait_check(child, NULL, NULL);
	ok = !error && (limited || ok);
	g_clear_error(&error);
	g_object_unref(input);
	g_object_unref(child);
	return ok;
}

/* EN: Read private refs and commits for data on the GTask worker with cancel. object is unused.
 * RU: Читает закрытые ветки и коммиты для data в задаче GTask с отменой cancel. object не используется. */
static void report_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	WorkReport *view = data;
	const gchar *args[] = {"for-each-ref", "--format=%(objectname) %(refname)",
		"refs/heads/project-state", "refs/heads/ai-changes", NULL};
	gchar *refs = insight_private_git_run(view->directory, args, NULL);
	gboolean ok = refs != NULL;
	gchar **lines = refs ? g_strsplit(refs, "\n", -1) : NULL;
	for (guint n = 0; ok && lines[n] && *lines[n]; n++)
	{
		gchar **fields = g_strsplit(lines[n], " ", 2);
		if (!g_strcmp0(fields[1], "refs/heads/project-state"))
			ok = read_commits(view, fields[0], FALSE, cancel);
		else if (!g_strcmp0(fields[1], "refs/heads/ai-changes"))
			ok = read_commits(view, fields[0], TRUE, cancel);
		g_strfreev(fields);
	}
	g_strfreev(lines);
	g_free(refs);
	g_task_return_boolean(task, ok);
}
