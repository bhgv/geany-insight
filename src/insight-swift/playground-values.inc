/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Draws Swift results as Scintilla end-of-line annotations for a run's buffer.
 * RU: Показывает результаты Swift в аннотациях Scintilla на строках буфера запуска. */

#define SWIFT_INLINE_KEY "insight-swift-playground-values"
#define SWIFT_INLINE_STYLE 240
#define PLAYGROUND_SCI(sci, message, wparam, lparam) scintilla_send_message(sci, message, wparam, lparam)

static void update_buttons(void);

/* EN: Clear Playground-owned annotations in sci and preserve annotations of other tools.
 * RU: Удаляет из sci аннотации Playground, сохраняя аннотации других инструментов. */
static void clear_inline_values(ScintillaObject *sci)
{
	if (!g_object_get_data(G_OBJECT(sci), SWIFT_INLINE_KEY))
		return;
	g_object_set_data(G_OBJECT(sci), SWIFT_INLINE_KEY, NULL);
	gint total = sci_get_line_count(sci);
	for (gint line = 0; line < total; line++)
	{
		if (PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETSTYLE, line, 0) == SWIFT_INLINE_STYLE)
			PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONSETTEXT, line, 0);
	}
}

/* EN: Invalidate annotations and any queued values for edited doc. Text,
 * selection and the editor's undo history are preserved.
 * RU: Удаляет аннотации и ожидающие значения изменённого doc. Текст,
 * выделение и история отмены редактора сохраняются. */
void insight_swift_playground_text_changed(GeanyDocument *doc)
{
	if (!DOC_VALID(doc))
		return;
	if (doc->id == playground.value_document)
		playground.value_document = 0;
	if (g_object_get_data(G_OBJECT(doc->editor->sci), SWIFT_INLINE_KEY))
	{
		clear_inline_values(doc->editor->sci);
		if (playground.page && doc == document_get_current())
			update_buttons();
	}
}

/* EN: Clear values for the active buffer from widget. data is unused.
 * RU: Очищает значения активного буфера по widget. data не используется. */
static void clear_values_clicked(GtkWidget *widget, gpointer data)
{
	(void)widget;
	(void)data;
	insight_swift_playground_text_changed(document_get_current());
}

/* EN: Attach value and optional name to 1-based line in the unchanged run
 * buffer. data is unused, and closed or changed buffers receive nothing.
 * RU: Показывает value и необязательное name на строке line от 1 в исходном
 * буфере запуска. data не используется, закрытые и изменённые буферы пропускаются. */
static void show_inline_value(guint line, const gchar *name, const gchar *value, gpointer data)
{
	(void)data;
	if (!playground.value_document)
		return;
	GeanyDocument *doc = document_find_by_id(playground.value_document);
	if (!DOC_VALID(doc))
		return;
	ScintillaObject *sci = doc->editor->sci;
	if (!line || line > (guint)sci_get_line_count(sci))
		return;
	guint index = line - 1;
	if (PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETTEXT, index, 0) > 0 &&
		PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETSTYLE, index, 0) != SWIFT_INLINE_STYLE)
		return;
	gboolean first_value = !g_object_get_data(G_OBJECT(sci), SWIFT_INLINE_KEY);
	if (first_value)
	{
		gint offset = PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETSTYLEOFFSET, 0, 0);
		if (offset != 0)
			return;
		gint background = PLAYGROUND_SCI(sci, SCI_STYLEGETBACK, STYLE_DEFAULT, 0);
		gint brightness = (background & 0xff) + ((background >> 8) & 0xff) + ((background >> 16) & 0xff);
		PLAYGROUND_SCI(sci, SCI_STYLESETFORE, SWIFT_INLINE_STYLE, brightness < 380 ? 0xffd49d : 0x77451e);
		PLAYGROUND_SCI(sci, SCI_STYLESETBACK, SWIFT_INLINE_STYLE, brightness < 380 ? 0x53402f : 0xf9ede1);
		if (PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETVISIBLE, 0, 0) == EOLANNOTATION_HIDDEN)
			PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONSETVISIBLE, EOLANNOTATION_BOXED, 0);
		g_object_set_data(G_OBJECT(sci), SWIFT_INLINE_KEY, GINT_TO_POINTER(1));
	}
	gchar *text = *name ? g_strdup_printf(" %s = %s ", name, value) : g_strdup_printf(" %s ", value);
	g_strdelimit(text, "\t\r\n", ' ');
	PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONSETTEXT, index, (sptr_t)text);
	PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONSETSTYLE, index, SWIFT_INLINE_STYLE);
	g_free(text);
	if (first_value && doc == document_get_current())
		update_buttons();
}
