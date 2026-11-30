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

typedef gboolean (*CellVisitor)(gint line, gint position, gint following,
	const gchar *title, gsize title_length, gpointer data);

/* EN: Scan styled markers in sci for language, calling visit with data until it stops.
 * RU: Просматривает размеченные маркеры language в sci, вызывая visit с data до остановки. */
static void scan_cells(ScintillaObject *sci, InsightPlaygroundLanguage language,
	CellVisitor visit, gpointer data)
{
	gint length = sci_get_length(sci);
	if (sci_get_end_styled(sci) < length)
		scintilla_send_message(sci, SCI_COLOURISE, 0, length);

	gchar *text = sci_get_contents(sci, length + 1);
	const gchar *limit = text + length;
	const gchar *line = text;
	for (gint number = 0; line < limit; number++)
	{
		gint position = line - text;
		const gchar *end = line;
		while (end < limit && *end != '\r' && *end != '\n')
			end++;
		const gchar *following = end;
		if (*following == '\r')
			following++;
		if (*following == '\n')
			following++;
		gsize marker = cell_marker(sci, language, line, end, position);
		if (marker && !visit(number, position, following - text, line + marker,
			end - line - marker, data))
			break;
		line = following;
	}
	g_free(text);
}

/* EN: Return an owned, display-safe copy of title up to length bytes.
 * RU: Возвращает безопасную для отображения копию title длиной до length байтов. */
static gchar *cell_title(const gchar *title, gsize length)
{
	return g_strstrip(g_utf8_make_valid(title, MIN(length, 160)));
}

typedef struct
{
	PlaygroundSpan span;
	gint caret;
	gint next;
	gchar *title;
} CellAtCaret;

/* EN: Build the current range in data from the marker's line, position and
 * following byte. Keep title of title_length bytes. Stop at the next marker.
 * RU: Формирует диапазон в data по строке line, позиции position и следующему
 * байту following. Сохраняет title размером title_length. Останавливается на следующем маркере. */
static gboolean visit_current_cell(gint line, gint position, gint following,
	const gchar *title, gsize title_length, gpointer data)
{
	CellAtCaret *cell = data;
	if (line > cell->caret)
	{
		cell->next = position;
		cell->span.end = position;
		cell->span.last = line - 1;
		return FALSE;
	}
	cell->span.start = following;
	cell->span.first = MIN(line + 1, cell->span.last);
	g_free(cell->title);
	cell->title = cell_title(title, title_length);
	return TRUE;
}

/* EN: Return the cell around sci's caret for language, with its next marker or -1.
 * RU: Возвращает ячейку language у курсора sci со следующим маркером либо -1. */
static CellAtCaret cell_at_caret(ScintillaObject *sci, InsightPlaygroundLanguage language)
{
	CellAtCaret cell = {
		.span = {0, sci_get_length(sci), 0, sci_get_line_count(sci) - 1},
		.caret = sci_get_line_from_position(sci, sci_get_current_position(sci)),
		.next = -1,
	};
	scan_cells(sci, language, visit_current_cell, &cell);
	return cell;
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
