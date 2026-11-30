/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Captures Playground source ranges with the original buffer's line numbers.
 * RU: Снимает диапазоны Playground с исходными номерами строк буфера. */

#define SCRIPT_PLAYGROUND_LIMIT (4 * 1024 * 1024)

typedef enum
{
	PLAYGROUND_NEW,
	PLAYGROUND_BUFFER,
	PLAYGROUND_TO_CURSOR,
	PLAYGROUND_SELECTION,
	PLAYGROUND_CELL,
	PLAYGROUND_CELL_ADVANCE,
	PLAYGROUND_THROUGH_CELL,
	PLAYGROUND_PICK_CELL
} PlaygroundAction;

typedef struct
{
	gint start;
	gint end;
	gint first;
	gint last;
} PlaygroundSpan;

/* EN: Return true if sci contains one nonempty stream or line selection.
 * RU: Проверяет, есть ли в sci одно непустое потоковое или построчное выделение. */
static gboolean has_run_selection(ScintillaObject *sci)
{
	gint mode = sci_get_selection_mode(sci);
	return (mode == SC_SEL_STREAM || mode == SC_SEL_LINES) &&
		scintilla_send_message(sci, SCI_GETSELECTIONS, 0, 0) == 1 && sci_has_selection(sci);
}

/* EN: Return the byte range and zero-based source lines for action in sci.
 * RU: Возвращает байтовый диапазон и номера строк от нуля для action в sci. */
static PlaygroundSpan snapshot_span(ScintillaObject *sci, PlaygroundAction action)
{
	PlaygroundSpan span = {0, sci_get_length(sci), 0, sci_get_line_count(sci) - 1};
	if (action == PLAYGROUND_TO_CURSOR)
	{
		span.last = sci_get_line_from_position(sci, sci_get_current_position(sci));
		if (span.last + 1 < sci_get_line_count(sci))
			span.end = sci_get_position_from_line(sci, span.last + 1);
	}
	else if (action == PLAYGROUND_SELECTION)
	{
		span.start = sci_get_selection_start(sci);
		span.end = sci_get_selection_end(sci);
		span.first = sci_get_line_from_position(sci, span.start);
		span.last = sci_get_line_from_position(sci, span.end - 1);
	}
	return span;
}

/* EN: Return the start of span's original first-line indentation in sci
 * when the selection skipped only whitespace. Otherwise return span's start.
 * RU: Возвращает начало исходного отступа span в sci, если выделение пропустило
 * только пробельные символы. Иначе возвращает начало span. */
static gint selection_indent(ScintillaObject *sci, const PlaygroundSpan *span)
{
	gint start = sci_get_position_from_line(sci, span->first);
	if (start == span->start || span->start - start > SCRIPT_PLAYGROUND_LIMIT)
		return span->start;
	gchar *prefix = sci_get_contents_range(sci, start, span->start);
	gboolean indentation = strspn(prefix, " \t\f") == (gsize)(span->start - start);
	g_free(prefix);
	return indentation ? start : span->start;
}

/* EN: Copy span from sci for language and action. Pad the selection with
 * blank lines so annotations and diagnostics retain their source positions.
 * Write the byte count to size. Return NULL and set failure for invalid or oversized script text.
 * RU: Копирует span из sci для language и action. Добавляет пустые строки,
 * сохраняя позиции значений и ошибок. Записывает размер в size, при ошибке задаёт failure. */
static gchar *snapshot_text(ScintillaObject *sci, const PlaygroundSpan *span,
	InsightPlaygroundLanguage language, PlaygroundAction action, gsize *size, const gchar **failure)
{
	gint start = span->start;
	if (action == PLAYGROUND_SELECTION && language == INSIGHT_PLAYGROUND_PYTHON)
		start = selection_indent(sci, span);
	gsize length = span->end - start;
	gsize total = length + span->first;
	if (language != INSIGHT_PLAYGROUND_SWIFT && total > SCRIPT_PLAYGROUND_LIMIT)
	{
		*failure = "Playground script exceeds 4 MiB";
		return NULL;
	}
	gchar *text = length ? sci_get_contents_range(sci, start, span->end) : g_strdup("");
	if (language != INSIGHT_PLAYGROUND_SWIFT && !g_utf8_validate(text, length, NULL))
	{
		*failure = "Playground requires UTF-8 source without NUL bytes";
		g_free(text);
		return NULL;
	}
	*size = total;
	if (span->first == 0)
		return text;
	gchar *snapshot = g_malloc(total + 1);
	memset(snapshot, '\n', span->first);
	memcpy(snapshot + span->first, text, length + 1);
	g_free(text);
	return snapshot;
}
