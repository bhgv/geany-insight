/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Shows and accepts exact SourceKit-LSP edits in the native completion list.
 * RU: Показывает и применяет точные правки SourceKit-LSP в списке дополнения редактора. */

/* EN: Apply c's selected Swift edit as one undo action. Return false for
 * another completion provider, or true after handling the Swift row.
 * RU: Применяет выбранную правку Swift из c одной отменяемой операцией.
 * Возвращает false для другого источника или true после обработки Swift. */
static gboolean accept_swift(Completion *c)
{
	if (!c->swift_exact)
		return FALSE;
	GtkTreeIter iter;
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(c->view));
	if (!gtk_tree_selection_get_selected(selection, NULL, &iter))
		return TRUE;
	gchar *text = NULL;
	gint start, end;
	gtk_tree_model_get(GTK_TREE_MODEL(c->store), &iter, SWIFT_INSERT, &text,
		SWIFT_START, &start, SWIFT_END, &end, -1);
	hide(c);
	if (text && start >= 0 && start <= c->end && end >= c->end && end <= sci_get_length(c->sci))
	{
		gsize length = strlen(text);
		c->accepting = TRUE;
		SEND(c->sci, SCI_BEGINUNDOACTION, 0, 0);
		SEND(c->sci, SCI_SETTARGETSTART, start, 0);
		SEND(c->sci, SCI_SETTARGETEND, end, 0);
		SEND(c->sci, SCI_REPLACETARGET, length, (sptr_t)text);
		sci_set_current_position(c->sci, start + (gint)length, FALSE);
		SEND(c->sci, SCI_ENDUNDOACTION, 0, 0);
		c->accepting = FALSE;
	}
	g_free(text);
	return TRUE;
}

/* EN: Publish SourceKit-LSP items for editor after prefix bytes. Return true
 * when the detailed popup accepts the result, false when native fallback is needed.
 * RU: Показывает items SourceKit-LSP в editor после prefix байтов. Возвращает
 * true при выводе детального списка, false для обычного дополнения. */
gboolean insight_completion_show_swift(GeanyEditor *editor, const GPtrArray *items, gsize prefix)
{
	load();
	if (!settings.detailed || !settings.semantic || !items->len)
		return FALSE;
	Completion *c = create(editor);
	c->end = sci_get_current_position(c->sci);
	c->start = c->end - (gint)prefix;
	g_free(c->prefix);
	c->prefix = prefix ? sci_get_contents_range(c->sci, c->start, c->end) : g_strdup("");
	gtk_list_store_clear(c->store);
	guint count = MIN(items->len, (guint)editor_prefs.autocompletion_max_entries);
	if (!count)
		return FALSE;
	for (guint i = 0; i < count; i++)
	{
		const InsightSwiftCompletion *item = g_ptr_array_index((GPtrArray *)items, i);
		gchar *markup = g_markup_printf_escaped("<b>%s</b>  %s", item->label, item->detail);
		GtkTreeIter row;
		gtk_list_store_append(c->store, &row);
		gtk_list_store_set(c->store, &row, NAME, item->label, MARKUP, markup, ICON, "text-x-generic",
			KIND, "Swift", SCOPE, item->detail, ORIGIN, "SourceKit-LSP", IDENTITY, item->label,
			SWIFT_INSERT, item->text, SWIFT_START, item->start, SWIFT_END, item->end, -1);
		g_free(markup);
	}
	c->swift_exact = TRUE;
	c->limited = FALSE;
	reveal_completion(c, count, NULL);
	return TRUE;
}

/* EN: Retry regular completion for editor at position with force, bypassing
 * Swift only for this synchronous call.
 * RU: Повторяет обычное дополнение editor в position с force, пропуская Swift
 * на время одного синхронного вызова. */
void insight_completion_swift_fallback(GeanyEditor *editor, gint position, gboolean force)
{
	Completion *c = create(editor);
	c->bypass = TRUE;
	editor_start_auto_complete(editor, position, force);
	c->bypass = FALSE;
}
