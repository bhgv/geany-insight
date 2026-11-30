/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Converts between Scintilla byte offsets and LSP UTF-16 positions.
 * RU: Преобразует байтовые позиции Scintilla в координаты LSP UTF-16 и обратно. */

/* EN: Return the number of UTF-16 code units in length bytes of text, or -1
 * when the buffer ends within a UTF-8 sequence or contains invalid text.
 * RU: Возвращает число единиц UTF-16 в length байтах text либо -1, если
 * буфер обрывается в последовательности UTF-8 или содержит неверный текст. */
static gint swift_utf16_length(const gchar *text, gsize length)
{
	if (!g_utf8_validate(text, length, NULL))
		return -1;
	gint units = 0;
	for (const gchar *character = text; character < text + length; character = g_utf8_next_char(character))
		units += g_utf8_get_char(character) > 0xffff ? 2 : 1;
	return units;
}

/* EN: Convert position in sci to a zero-based line and UTF-16 column.
 * Return false for invalid offsets or an offset within a character or EOL.
 * RU: Преобразует position в sci в строку от нуля и столбец UTF-16.
 * Возвращает false для неверной позиции, середины символа или EOL. */
static gboolean swift_lsp_point(ScintillaObject *sci, gint position, gint *line, gint *column)
{
	if (position < 0 || position > sci_get_length(sci))
		return FALSE;
	*line = sci_get_line_from_position(sci, position);
	gint start = sci_get_position_from_line(sci, *line);
	if (start == position)
	{
		*column = 0;
		return TRUE;
	}
	if (position > sci_get_line_end_position(sci, *line))
		return FALSE;
	gchar *text = sci_get_contents_range(sci, start, position);
	*column = swift_utf16_length(text, position - start);
	g_free(text);
	return *column >= 0;
}

/* EN: Return the byte offset in sci for line and UTF-16 column, or -1 when
 * the position is invalid or points between surrogate halves.
 * RU: Возвращает байтовое смещение в sci для line и столбца UTF-16 column
 * либо -1 при неверной позиции или между половинами суррогатной пары. */
static gint swift_editor_point(ScintillaObject *sci, gint line, gint column)
{
	if (line < 0 || line >= sci_get_line_count(sci) || column < 0)
		return -1;
	gint start = sci_get_position_from_line(sci, line);
	if (column == 0)
		return start;
	gint end = sci_get_line_end_position(sci, line);
	if (end == start)
		return -1;
	gchar *text = sci_get_contents_range(sci, start, end);
	gint answer = -1;
	if (g_utf8_validate(text, end - start, NULL))
	{
		const gchar *character = text;
		while (*character && column > 0)
		{
			column -= g_utf8_get_char(character) > 0xffff ? 2 : 1;
			character = g_utf8_next_char(character);
		}
		if (column == 0)
			answer = start + (character - text);
	}
	g_free(text);
	return answer;
}

/* EN: Parse a protocol number in text from minimum to G_MAXINT into value.
 * RU: Разбирает число протокола из text от minimum до G_MAXINT, записывая value. */
static gboolean swift_read_number(const gchar *text, gint minimum, gint *value)
{
	gint64 number = 0;
	if (!g_ascii_string_to_signed(text, 10, minimum, G_MAXINT, &number, NULL))
		return FALSE;
	*value = (gint)number;
	return TRUE;
}

/* EN: Decode one encoded editor field as UTF-8. Return NULL on invalid text.
 * RU: Декодирует одно поле encoded редактора в UTF-8. При ошибке возвращает NULL. */
static gchar *swift_decode(const gchar *encoded)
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
