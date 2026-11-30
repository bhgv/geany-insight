/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Reads editor run events and forwards them to the active view.
 * RU: Читает события запуска в редакторе и передаёт их активному окну. */

#define SHELL_CHECK_OUTPUT_LIMIT (16u * 1024u)

/* EN: Locate the first native syntax error in run's failed syntax-only check.
 * RU: Находит первую ошибку с позицией после неудачной проверки синтаксиса run. */
static void publish_shell_check(InsightPlaygroundRun *run)
{
	if (!run->shell_check_output || !run->location || run->result != INSIGHT_PLAYGROUND_EXITED || !run->status)
		return;
	gchar *prefix = g_strconcat(run->snapshot, ": ", NULL);
	gsize prefix_length = strlen(prefix);
	gchar **lines = g_strsplit(run->shell_check_output->str, "\n", -1);
	for (gchar **line = lines; *line; line++)
	{
		if (!g_str_has_prefix(*line, prefix))
			continue;
		const gchar *first = *line + prefix_length;
		if (g_str_has_prefix(first, "line "))
			first += strlen("line ");
		gchar *end = NULL;
		guint64 number = g_ascii_strtoull(first, &end, 10);
		if (g_ascii_isdigit(*first) && number && number <= G_MAXINT && *end == ':' &&
			!g_str_has_prefix(end + 1 + strspn(end + 1, " \t"), "warning:"))
		{
			run->location(number, run->data);
			break;
		}
	}
	g_strfreev(lines);
	g_free(prefix);
}

/* EN: Decode one UTF-8 Base64 field from encoded. Return an owned string, or
 * NULL if the bytes are invalid or contain a NUL.
 * RU: Декодирует поле UTF-8 Base64 encoded. Возвращает выделенную строку
 * либо NULL при неверных байтах или NUL. */
static gchar *event_field(const gchar *encoded)
{
	if (!*encoded)
		return g_strdup("");
	gsize length = 0;
	guchar *bytes = g_base64_decode(encoded, &length);
	gchar *decoded = g_utf8_validate((const gchar *)bytes, length, NULL) ?
		g_strndup((const gchar *)bytes, length) : NULL;
	g_free(bytes);
	return decoded;
}

/* EN: Read the debugger's bounded variable record for run, or report failure if failed or unreadable.
 * RU: Читает ограниченную запись переменной для run или сообщает о сбое при failed или ошибке чтения. */
static void publish_shell_variable(InsightPlaygroundRun *run, gboolean failed)
{
	enum { VALUE_LIMIT = 4096 };
	gchar record[2 + VALUE_LIMIT + 1];
	gsize length = 0;
	gchar *value = NULL;
	if (!failed)
	{
		gchar *path = g_build_filename(run->directory, "variable", NULL);
		GFile *file = g_file_new_for_path(path);
		GFileInputStream *input = g_file_read(file, NULL, NULL);
		failed = !input || !g_input_stream_read_all(G_INPUT_STREAM(input), record,
			sizeof record, &length, NULL, NULL);
		g_clear_object(&input);
		g_object_unref(file);
		g_free(path);
	}
	if (!failed)
	{
		failed = length < 2 || record[1] != '\n' || (record[0] != 's' && record[0] != 'u');
		if (!failed && record[0] == 's')
			value = g_utf8_make_valid(record + 2, MIN(length - 2, VALUE_LIMIT));
	}
	run->shell_variable(value, length > 2 + VALUE_LIMIT, failed, run->data);
	g_free(value);
}

/* EN: Deliver complete value, source and shell debugger records for run. Keep an incomplete line.
 * RU: Передаёт полные записи значений, позиций и отладки оболочки для run. Сохраняет неполную строку. */
static void dispatch_events(InsightPlaygroundRun *run)
{
	GString *pending = run->pending_events;
	gsize offset = 0;
	while (offset < pending->len && (run->value || run->location || run->shell_paused))
	{
		const gchar *start = pending->str + offset;
		const gchar *end = memchr(start, '\n', pending->len - offset);
		if (!end)
			break;
		gsize length = end - start;
		offset += length + 1;
		if (length > 4096 || memchr(start, '\0', length))
			continue;
		gchar *record = g_strndup(start, length);
		gchar **columns = g_strsplit(record, "\t", 4);
		guint64 line = 0;
		guint64 last = 0;
		guint fields = g_strv_length(columns);
		if (run->location && fields == 2 && g_str_equal(columns[0], "error") &&
			g_ascii_string_to_unsigned(columns[1], 10, 1, G_MAXINT, &line, NULL))
			run->location(line, run->data);
		else if (run->shell_paused && fields == 2 && g_str_equal(columns[0], "step") &&
			g_ascii_string_to_unsigned(columns[1], 10, 1, G_MAXINT, &line, NULL))
			run->shell_paused(line, run->data);
		else if (run->shell_range && fields == 3 && g_str_equal(columns[0], "range") &&
			g_ascii_string_to_unsigned(columns[1], 10, 1, G_MAXINT, &line, NULL) &&
			g_ascii_string_to_unsigned(columns[2], 10, line, G_MAXINT, &last, NULL))
			run->shell_range(line, last, run->data);
		else if (run->shell_variable && fields == 1 &&
			(g_str_equal(columns[0], "inspected") || g_str_equal(columns[0], "inspect-error")))
			publish_shell_variable(run, g_str_equal(columns[0], "inspect-error"));
		else if (run->value && fields == 3 &&
			g_ascii_string_to_unsigned(columns[0], 10, 1, G_MAXINT, &line, NULL))
		{
			gchar *name = event_field(columns[1]);
			gchar *value = event_field(columns[2]);
			if (name && value)
				run->value(line, name, value, run->data);
			g_free(name);
			g_free(value);
		}
		g_strfreev(columns);
		g_free(record);
	}
	g_string_erase(pending, 0, offset);
}

/* EN: Read up to budget event bytes for run from the open regular file.
 * EOF can be temporary while the process is writing. A read error stops polling.
 * RU: Читает до budget байтов событий run из открытого обычного файла.
 * EOF бывает временным при работе процесса. Ошибка чтения прекращает опрос. */
static void publish_values(InsightPlaygroundRun *run, gsize budget)
{
	gchar bytes[4096];
	budget = MIN(budget, PLAYGROUND_EVENT_LIMIT - run->received_events);
	while (run->event_input && (run->value || run->location || run->shell_paused) && budget)
	{
		gssize length = g_input_stream_read(G_INPUT_STREAM(run->event_input), bytes,
			MIN(budget, sizeof bytes), NULL, NULL);
		if (length < 0)
			run->received_events = PLAYGROUND_EVENT_LIMIT;
		if (length <= 0)
			break;
		run->received_events += length;
		budget -= length;
		g_string_append_len(run->pending_events, bytes, length);
		dispatch_events(run);
	}
}

/* EN: Deliver new events for the run in data. At the byte cap end shell debugging so no gate is left waiting.
 * RU: Передаёт новые события запуска из data. При пределе байтов завершает отладку оболочки без зависшей паузы. */
static gboolean poll_values(gpointer data)
{
	InsightPlaygroundRun *run = data;
	publish_values(run, 8192);
	if (run->received_events < PLAYGROUND_EVENT_LIMIT)
		return G_SOURCE_CONTINUE;
	run->value_timer = 0;
	if (run->shell_paused && run->result == INSIGHT_PLAYGROUND_EXITED)
		interrupt_run(run, INSIGHT_PLAYGROUND_OUTPUT_LIMIT);
	return G_SOURCE_REMOVE;
}
