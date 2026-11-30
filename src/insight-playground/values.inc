/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Displays and invalidates Playground-owned Scintilla annotations.
 * RU: Показывает и сбрасывает принадлежащие Playground аннотации Scintilla. */

#define PLAYGROUND_INLINE_KEY "insight-playground-values"
#define PLAYGROUND_VALUE_COUNT "insight-playground-value-count"
#define PLAYGROUND_INLINE_STYLE 240
#define PLAYGROUND_SCI(sci, message, wparam, lparam) scintilla_send_message(sci, message, wparam, lparam)

static void update_buttons(PlaygroundView *view);

/* EN: Clear annotations owned by view in sci, leaving other annotations intact.
 * RU: Удаляет аннотации view из sci, сохраняя остальные аннотации. */
static void clear_inline_values(PlaygroundView *view, ScintillaObject *sci)
{
	if (g_object_get_data(G_OBJECT(sci), PLAYGROUND_INLINE_KEY) != view)
		return;
	g_object_set_data(G_OBJECT(sci), PLAYGROUND_INLINE_KEY, NULL);
	g_object_set_data(G_OBJECT(sci), PLAYGROUND_VALUE_COUNT, NULL);
	gint total = sci_get_line_count(sci);
	for (gint line = 0; line < total; line++)
	{
		if (PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETSTYLE, line, 0) == PLAYGROUND_INLINE_STYLE)
			PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONSETTEXT, line, 0);
	}
}

/* EN: Clear view's values in sci between first and last, preserving neighboring cells.
 * RU: Удаляет значения view из sci между first и last, сохраняя соседние ячейки. */
static void clear_value_lines(PlaygroundView *view, ScintillaObject *sci, gint first, gint last)
{
	if (g_object_get_data(G_OBJECT(sci), PLAYGROUND_INLINE_KEY) != view)
		return;
	guint count = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(sci), PLAYGROUND_VALUE_COUNT));
	for (gint line = first; line <= last && count; line++)
	{
		if (PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETSTYLE, line, 0) == PLAYGROUND_INLINE_STYLE &&
			PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETTEXT, line, 0) > 0)
		{
			PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONSETTEXT, line, 0);
			count--;
		}
	}
	g_object_set_data(G_OBJECT(sci), PLAYGROUND_VALUE_COUNT, GUINT_TO_POINTER(count));
	if (!count)
		g_object_set_data(G_OBJECT(sci), PLAYGROUND_INLINE_KEY, NULL);
}

/* EN: Invalidate view's annotations and queued values for doc without changing its text or undo history.
 * RU: Сбрасывает аннотации view и ожидающие значения doc без изменения текста или истории отмены. */
static void invalidate_values(PlaygroundView *view, GeanyDocument *doc)
{
	if (!DOC_VALID(doc))
		return;
	if (doc->id == view->value_document)
		view->value_document = 0;
	if (g_object_get_data(G_OBJECT(doc->editor->sci), PLAYGROUND_INLINE_KEY) == view)
	{
		clear_inline_values(view, doc->editor->sci);
		if (doc == document_get_current())
			update_buttons(view);
	}
}

/* EN: Invalidate panel data's snapshot when notice reports text edits in editor.
 * Update selection availability after selection changes. object is unused.
 * RU: Сбрасывает снимок панели из data при изменениях editor по notice.
 * Обновляет доступность запуска выделения. object не используется. */
static gboolean editor_notice(GObject *object, GeanyEditor *editor, SCNotification *notice, gpointer data)
{
	(void)object;
	PlaygroundView *view = data;
	if (notice->nmhdr.code == SCN_MODIFIED && (notice->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)))
	{
		invalidate_values(view, editor->document);
		invalidate_error(view, editor->document);
	}
	else if (view->selection_button && notice->nmhdr.code == SCN_UPDATEUI &&
		(notice->updated & SC_UPDATE_SELECTION) && editor->document == document_get_current())
		update_buttons(view);
	return FALSE;
}

/* EN: Clear panel data's stored results for doc when object reports close or reload.
 * RU: Сбрасывает сохранённые результаты doc в панели из data при закрытии или перезагрузке от object. */
static void snapshot_document_changed(GObject *object, GeanyDocument *doc, gpointer data)
{
	(void)object;
	PlaygroundView *view = data;
	invalidate_values(view, doc);
	invalidate_error(view, doc);
}

/* EN: Clear the active buffer's annotations in panel data. widget is unused.
 * RU: Сбрасывает аннотации активного буфера в панели из data. widget не используется. */
static void clear_values_clicked(GtkWidget *widget, gpointer data)
{
	(void)widget;
	invalidate_values(data, document_get_current());
}

/* EN: Set the style in sci for the first annotation owned by view. Return false
 * if another tool has claimed Scintilla's annotation style offset.
 * RU: Настраивает стиль первой аннотации view в sci. Возвращает false, если
 * другой инструмент установил смещение стилей аннотаций Scintilla. */
static gboolean prepare_annotation(PlaygroundView *view, ScintillaObject *sci)
{
	if (PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETSTYLEOFFSET, 0, 0) != 0)
		return FALSE;
	gint background = PLAYGROUND_SCI(sci, SCI_STYLEGETBACK, STYLE_DEFAULT, 0);
	gint brightness = (background & 0xff) + ((background >> 8) & 0xff) + ((background >> 16) & 0xff);
	PLAYGROUND_SCI(sci, SCI_STYLESETFORE, PLAYGROUND_INLINE_STYLE, brightness < 380 ? 0xffd49d : 0x77451e);
	PLAYGROUND_SCI(sci, SCI_STYLESETBACK, PLAYGROUND_INLINE_STYLE, brightness < 380 ? 0x53402f : 0xf9ede1);
	if (PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETVISIBLE, 0, 0) == EOLANNOTATION_HIDDEN)
		PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONSETVISIBLE, EOLANNOTATION_BOXED, 0);
	g_object_set_data(G_OBJECT(sci), PLAYGROUND_INLINE_KEY, view);
	return TRUE;
}

/* EN: Display value with optional name on one-based line inside panel data's unchanged run range.
 * RU: Показывает value с необязательным name на строке line от единицы в неизменённом диапазоне запуска панели data. */
static void show_inline_value(guint line, const gchar *name, const gchar *value, gpointer data)
{
	PlaygroundView *view = data;
	if (!view->value_document)
		return;
	GeanyDocument *doc = document_find_by_id(view->value_document);
	if (!DOC_VALID(doc))
		return;
	ScintillaObject *sci = doc->editor->sci;
	if (!line || line > (guint)sci_get_line_count(sci))
		return;
	if (!view->swift && (line < view->source_first || line > view->source_last))
		return;
	guint index = line - 1;
	gboolean existing = PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETTEXT, index, 0) > 0;
	if (existing &&
		PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONGETSTYLE, index, 0) != PLAYGROUND_INLINE_STYLE)
		return;
	gboolean first = g_object_get_data(G_OBJECT(sci), PLAYGROUND_INLINE_KEY) != view;
	if (first && !prepare_annotation(view, sci))
		return;

	gchar *text = *name ? g_strdup_printf(" %s = %s ", name, value) : g_strdup_printf(" %s ", value);
	g_strdelimit(text, "\t\r\n", ' ');
	PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONSETTEXT, index, (sptr_t)text);
	PLAYGROUND_SCI(sci, SCI_EOLANNOTATIONSETSTYLE, index, PLAYGROUND_INLINE_STYLE);
	g_free(text);
	if (!existing)
	{
		guint count = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(sci), PLAYGROUND_VALUE_COUNT));
		g_object_set_data(G_OBJECT(sci), PLAYGROUND_VALUE_COUNT, GUINT_TO_POINTER(count + 1));
	}
	if (first && doc == document_get_current())
		update_buttons(view);
}
