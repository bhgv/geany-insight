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

/* EN: Free the journal event in data and its optional file list.
 * RU: Освобождает событие журнала из data и его необязательный список файлов. */
static void event_free(gpointer data)
{
	ReportEvent *event = data;
	g_clear_pointer(&event->files, g_array_unref);
	g_free(event);
}

/* EN: Release report after its window and worker finish.
 * RU: Освобождает report после закрытия окна и завершения фоновой задачи. */
static void report_free(gpointer report)
{
	WorkReport *view = report;
	g_clear_object(&view->table);
	g_clear_object(&view->file_table);
	g_clear_object(&view->journal_table);
	g_clear_object(&view->journal_file_table);
	g_clear_object(&view->cancel);
	g_clear_pointer(&view->rows, g_ptr_array_unref);
	g_hash_table_unref(view->days);
	g_hash_table_unref(view->files);
	g_ptr_array_unref(view->events);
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
static ReportDay *report_day(WorkReport *view, gint64 timestamp)
{
	GDateTime *time = g_date_time_new_from_unix_local(timestamp);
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

/* EN: Count the Git tree path and status in view and event, retaining bounded comparison details.
 * RU: Учитывает путь path и статус status дерева Git в view и event и сохраняет подробности для сравнения. */
static void count_path(WorkReport *view, ReportEvent *event, const gchar *path, gchar status)
{
	gboolean regular = g_str_has_prefix(path, "files/");
	if (!event || !event->day || (!regular && !g_str_has_prefix(path, "other/")))
		return;
	guint operation;
	switch (status)
	{
		case 'A': operation = ADDED; break;
		case 'D': operation = REMOVED; break;
		case 'M': operation = SAVED; break;
		default: return;
	}
	event->day->counts[operation]++;
	event->counts[operation]++;
	const gchar *relative = regular && g_utf8_validate(path, -1, NULL) ? path + strlen("files/") : "";
	count_file(view, view->files, relative, operation, event->commit, event->parent);
	count_file(view, event->day->files, relative, operation, event->commit, event->parent);
	if (!*relative || strlen(relative) > 8192 || view->event_details >= FILE_DETAIL_LIMIT)
	{
		event->limited = TRUE;
		return;
	}
	if (!event->files)
		event->files = g_array_new(FALSE, FALSE, sizeof(ReportEventFile));
	ReportEventFile file = {g_string_chunk_insert_const(view->revisions, relative), operation, 0};
	g_array_append_val(event->files, file);
	view->event_details++;
}

/* EN: Check whether text is a complete Git object ID for a captured history boundary.
 * RU: Проверяет, содержит ли text полный идентификатор объекта Git для захваченной границы истории. */
static gboolean report_object_id(const gchar *text)
{
	return text && (strlen(text) == 40 || strlen(text) == 64) &&
		strspn(text, "0123456789abcdef") == strlen(text);
}

/* EN: Add a journal event to view from token; ai marks an AI change. Return NULL for malformed records.
 * RU: Добавляет событие в view из token; ai обозначает правку ИИ. При повреждённой записи возвращает NULL. */
static ReportEvent *decode_commit(WorkReport *view, const gchar *token, gboolean ai)
{
	gchar **fields = g_strsplit(token + 1, "	", 3);
	ReportEvent *event = NULL;
	gboolean valid = g_strv_length(fields) == 3 && report_object_id(fields[1]);
	if (valid)
	{
		gchar *end = strchr(fields[2], ' ');
		if (end)
			*end = '\0';
		valid = !*fields[2] || report_object_id(fields[2]);
		if (valid)
		{
			event = g_new0(ReportEvent, 1);
			event->timestamp = g_ascii_strtoll(fields[0], NULL, 10);
			event->day = report_day(view, event->timestamp);
			event->commit = g_string_chunk_insert_const(view->revisions, fields[1]);
			event->parent = *fields[2] ? g_string_chunk_insert_const(view->revisions, fields[2]) : NULL;
			event->ai = ai;
			event->order = view->events->len;
			g_ptr_array_add(view->events, event);
			if (ai && event->day)
				event->day->counts[AI_BATCHES]++;
		}
	}
	g_strfreev(fields);
	return event;
}

/* EN: Index the affected paths in event from its immutable AI metadata in view's Git store.
 * Missing metadata leaves the batch visible in the unfiltered journal.
 * RU: Индексирует пути из сохранённых метаданных события event в Git отчёта view.
 * Пакет с недоступными метаданными остаётся виден в журнале без поиска по пути. */
static void index_ai_event(WorkReport *view, ReportEvent *event)
{
	GKeyFile *metadata = insight_ai_changes_git_metadata(view->directory, event->commit);
	if (!metadata)
		return;
	gint count = MIN(g_key_file_get_integer(metadata, "change", "files", NULL), 16);
	for (gint n = 0; n < count; n++)
	{
		gchar *group = g_strdup_printf("file-%d", n);
		gchar *path = g_key_file_get_string(metadata, group, "path", NULL);
		g_free(group);
		if (path && *path && strlen(path) <= 8192 && g_utf8_validate(path, -1, NULL))
		{
			if (!event->files)
				event->files = g_array_new(FALSE, FALSE, sizeof(ReportEventFile));
			ReportEventFile file = {g_string_chunk_insert_const(view->revisions, path), AI_BATCHES, n};
			g_array_append_val(event->files, file);
		}
		g_free(path);
	}
	g_key_file_unref(metadata);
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
	const gchar *args[] = {"log", "--max-count=501", "--format=T%ct%x09%H%x09%P",
		"-z", "--first-parent", "--no-renames", "--root",
		view->since, view->until, rev, ai ? NULL : "--name-status", NULL};
	GSubprocess *child = insight_private_git_spawn(view->directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	if (!child)
		return FALSE;

	GDataInputStream *input = g_data_input_stream_new(g_subprocess_get_stdout_pipe(child));
	GError *error = NULL;
	gchar *field;
	ReportEvent *event = NULL;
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
			event = decode_commit(view, token, ai);
			if (ai && event && event->day && !g_cancellable_is_cancelled(cancel))
				index_ai_event(view, event);
			if (!event)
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
			count_path(view, event, path, *token);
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
