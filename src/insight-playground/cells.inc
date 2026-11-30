/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Finds runnable notebook cells in Python and Lua editor buffers.
 * RU: Находит исполняемые ячейки в буферах редактора Python и Lua. */

/* EN: Return the title offset after a column-one marker for language, or zero.
 * text through end is one line without its terminator. Check the lexer to
 * distinguish line comments from the same spelling in multiline strings.
 * RU: Возвращает смещение заголовка после маркера language в первой колонке либо ноль.
 * text до end — одна строка без перевода. Лексер отличает комментарий от текста в строке. */
static gsize cell_marker(ScintillaObject *sci, InsightPlaygroundLanguage language,
	const gchar *text, const gchar *end, gint position)
{
	gboolean python = language == INSIGHT_PLAYGROUND_PYTHON;
	const gchar *prefix = python ? "#" : "--";
	gsize length = python ? 1 : 2;
	if (end - text < (gssize)length || memcmp(text, prefix, length))
		return 0;
	const gchar *cursor = text + length;
	while (cursor < end && (*cursor == ' ' || *cursor == '\t'))
		cursor++;
	if (end - cursor < 2 || cursor[0] != '%' || cursor[1] != '%')
		return 0;
	cursor += 2;
	if (cursor < end && *cursor != ' ' && *cursor != '\t')
		return 0;
	gint style = python ? SCE_P_COMMENTLINE : SCE_LUA_COMMENTLINE;
	if (sci_get_style_at(sci, position) != style)
		return 0;
	while (cursor < end && (*cursor == ' ' || *cursor == '\t'))
		cursor++;
	return cursor - text;
}

/* EN: Return the body around sci's caret for language. next is the offset of
 * the next marker, or -1. title receives the optional owned label.
 * The caller has checked the script size.
 * RU: Возвращает содержимое ячейки у курсора sci для language. next получает
 * смещение следующего маркера либо -1. title получает необязательный заголовок.
 * Вызывающий проверяет размер скрипта. */
static PlaygroundSpan cell_at_caret(ScintillaObject *sci, InsightPlaygroundLanguage language,
	gint *next, gchar **title)
{
	gint length = sci_get_length(sci);
	gint last = sci_get_line_count(sci) - 1;
	PlaygroundSpan span = {0, length, 0, last};
	gint caret = sci_get_line_from_position(sci, sci_get_current_position(sci));
	*next = -1;
	*title = NULL;
	if (sci_get_end_styled(sci) < length)
		scintilla_send_message(sci, SCI_COLOURISE, 0, length);

	gchar *text = sci_get_contents(sci, length + 1);
	const gchar *line = text;
	for (gint number = 0; number <= last; number++)
	{
		gint position = line - text;
		const gchar *end = line;
		while (end < text + length && *end != '\r' && *end != '\n')
			end++;
		const gchar *following = end;
		if (*following == '\r')
			following++;
		if (*following == '\n')
			following++;
		gsize marker = cell_marker(sci, language, line, end, position);
		if (marker)
		{
			if (number > caret)
			{
				*next = position;
				span.end = position;
				span.last = number - 1;
				break;
			}
			span.start = following - text;
			span.first = MIN(number + 1, last);
			g_free(*title);
			*title = g_utf8_make_valid(line + marker, MIN(end - line - marker, 160));
			g_strstrip(*title);
		}
		line = following;
	}
	g_free(text);
	return span;
}

/* EN: Advance view's successful run if the original editor and caret still match.
 * RU: Переводит курсор после успешного запуска view, если редактор и позиция не изменились. */
static void advance_cell(PlaygroundView *view)
{
	if (!view->source_document || view->next_cell < 0)
		return;
	GeanyDocument *doc = document_get_current();
	if (!DOC_VALID(doc) || doc->id != view->source_document)
		return;
	ScintillaObject *sci = doc->editor->sci;
	if (sci_get_current_position(sci) == view->initial_caret &&
		scintilla_send_message(sci, SCI_GETANCHOR, 0, 0) == view->initial_anchor)
	{
		navqueue_goto_position(doc, doc, view->next_cell);
		document_grab_focus(doc);
	}
}
