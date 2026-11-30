/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Manages editor markers and resolves shell commands in the paused snapshot.
 * RU: Управляет метками редактора и определяет команды в снимке на паузе. */

enum { SHELL_BREAKPOINT_MARKER = 17, SHELL_BREAKPOINT_MASK = 1u << SHELL_BREAKPOINT_MARKER };

static void shell_store_breakpoints(GeanyDocument *doc);

/* EN: Add a shell breakpoint to the zero-based line in sci.
 * RU: Добавляет точку останова оболочки в sci на строку line от нуля. */
static void shell_mark_breakpoint(ScintillaObject *sci, gint line)
{
	SSM(sci, SCI_MARKERDEFINE, SHELL_BREAKPOINT_MARKER, SC_MARK_CIRCLE);
	SSM(sci, SCI_MARKERSETFORE, SHELL_BREAKPOINT_MARKER, 0x2020df);
	SSM(sci, SCI_MARKERSETBACK, SHELL_BREAKPOINT_MARKER, 0x2020df);
	SSM(sci, SCI_MARKERADD, line, SHELL_BREAKPOINT_MARKER);
}

/* EN: Return an owned newline-separated list of marked lines in sci's buffer.
 * RU: Возвращает выделенный список отмеченных строк буфера sci через перевод строки. */
static gchar *shell_breakpoints(ScintillaObject *sci)
{
	GString *lines = g_string_new(NULL);
	gint line = 0;
	while ((line = SSM(sci, SCI_MARKERNEXT, line, SHELL_BREAKPOINT_MASK)) >= 0)
	{
		g_string_append_printf(lines, "%d\n", line + 1);
		line++;
	}
	return g_string_free(lines, FALSE);
}

/* EN: Toggle doc's marker at zero-based line, or remove all markers when line is -1.
 * Update stored markers for clean buffers and sync the matching run.
 * RU: Переключает в doc метку на строке line от нуля или удаляет все при -1.
 * Обновляет сохранённые метки чистого буфера и точки активного запуска. */
static void shell_change_breakpoints(GeanyDocument *doc, gint line)
{
	ScintillaObject *sci = doc->editor->sci;
	if (line < 0)
		SSM(sci, SCI_MARKERDELETEALL, SHELL_BREAKPOINT_MARKER, 0);
	else if (SSM(sci, SCI_MARKERGET, line, 0) & SHELL_BREAKPOINT_MASK)
		SSM(sci, SCI_MARKERDELETE, line, SHELL_BREAKPOINT_MARKER);
	else
		shell_mark_breakpoint(sci, line);
	if (line < 0 || !SSM(sci, SCI_GETMODIFY, 0, 0))
		shell_store_breakpoints(doc);
	ShellView *view = shell_view;
	if (view && view->run && view->action == SHELL_STEP && view->document == doc->id && !view->stopping)
	{
		GError *error = NULL;
		gchar *lines = shell_breakpoints(sci);
		if (!insight_script_breakpoints(view->run, lines, &error) && error)
			shell_error(view, error->message);
		g_clear_error(&error);
		g_free(lines);
	}
}

/* EN: Record a parsed statement range start to end for the shell view in data.
 * RU: Сохраняет диапазон разобранной команды от start до end в окне из data. */
static void shell_range(guint start, guint end, gpointer data)
{
	ShellView *view = data;
	if (end <= view->lines)
	{
		ShellRange range = {start, end};
		g_array_append_val(view->ranges, range);
	}
}

/* EN: Return the start of the later statement at view's source caret, or zero if unavailable.
 * RU: Возвращает начало следующей по порядку команды под курсором исходника view или ноль. */
static guint shell_cursor_target(ShellView *view)
{
	GeanyDocument *doc = view->document ? document_find_by_id(view->document) : NULL;
	if (!DOC_VALID(doc))
		return 0;
	ScintillaObject *sci = doc->editor->sci;
	guint line = sci_get_line_from_position(sci, sci_get_current_position(sci)) + 1;
	for (guint i = 0; i < view->ranges->len; i++)
	{
		ShellRange range = g_array_index(view->ranges, ShellRange, i);
		if (range.start > view->line && line >= range.start && line <= range.end)
			return range.start;
	}
	return 0;
}
