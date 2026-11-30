/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Shows and clears editor markers tied to a shell run's source snapshot.
 * RU: Показывает и сбрасывает метки редактора, привязанные к снимку запуска. */

enum { SHELL_ERROR_MARKER = 15, SHELL_PAUSED_MARKER = 16 };

/* EN: Return view's document while it still matches the run's source.
 * RU: Возвращает документ view, пока он соответствует исходному снимку запуска. */
static GeanyDocument *shell_source_document(const ShellView *view)
{
	return view->document ? document_find_by_id(view->document) : NULL;
}

/* EN: Set or clear view's marker at line. marker selects the pause or syntax error style.
 * RU: Ставит или снимает метку view на line. marker задаёт стиль паузы или ошибки синтаксиса. */
static void shell_source_marker(ShellView *view, gint marker, guint line)
{
	GeanyDocument *doc = shell_source_document(view);
	if (!DOC_VALID(doc))
		return;
	ScintillaObject *sci = doc->editor->sci;
	SSM(sci, SCI_MARKERDELETEALL, marker, 0);
	if (line)
	{
		gboolean paused = marker == SHELL_PAUSED_MARKER;
		gint color = paused ? 0x55ae68 : 0x275cdb;
		SSM(sci, SCI_MARKERDEFINE, marker, paused ? SC_MARK_BACKGROUND : SC_MARK_SMALLRECT);
		SSM(sci, SCI_MARKERSETBACK, marker, color);
		SSM(sci, SCI_MARKERSETFORE, marker, color);
		if (paused)
			SSM(sci, SCI_MARKERSETALPHA, marker, 64);
		SSM(sci, SCI_MARKERADD, line - 1, marker);
	}
}

/* EN: Clear transient markers on the unmodified source linked to view.
 * RU: Снимает временные метки на неизменённом исходнике, связанном с view. */
static void shell_clear_source(ShellView *view)
{
	shell_source_marker(view, SHELL_PAUSED_MARKER, 0);
	shell_source_marker(view, SHELL_ERROR_MARKER, 0);
}

/* EN: Mark a native syntax error from line for the view in data, clamping EOF to the visible buffer.
 * RU: Отмечает ошибку синтаксиса из line в окне data, ограничивая позицию EOF видимым буфером. */
static void shell_diagnostic(guint line, gpointer data)
{
	ShellView *view = data;
	if (view->stopping || !view->document)
		return;
	view->line = MIN(line, view->lines);
	shell_source_marker(view, SHELL_ERROR_MARKER, view->line);
	update_shell_controls(view);
}
