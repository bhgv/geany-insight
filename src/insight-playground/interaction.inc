/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Connects the script panel to stdin and navigates back to snapshot errors.
 * RU: Подключает панель скриптов к stdin и возвращается к строкам ошибок снимка. */

/* EN: Invalidate view's cell catalog and any error jump into an outdated doc snapshot.
 * RU: Сбрасывает список ячеек view и переход к ошибке в устаревшем снимке doc. */
static void invalidate_error(PlaygroundView *view, const GeanyDocument *doc)
{
	view->cell_revision++;
	if (DOC_VALID(doc) && doc->id == view->source_document)
	{
		view->source_document = 0;
		view->error_line = 0;
		gtk_widget_set_sensitive(view->goto_error, FALSE);
	}
}

/* EN: Accept the one-based error line from the runner for panel data.
 * RU: Принимает номер строки ошибки line от единицы для панели из data. */
static void remember_error(guint line, gpointer data)
{
	PlaygroundView *view = data;
	if (view->source_document && line >= view->source_first && line <= view->source_last + 1)
		view->error_line = MIN(line, view->source_last);
}

/* EN: Jump to the recorded source line for panel data. widget is unused.
 * RU: Переходит к записанной строке исходника в панели из data. widget не используется. */
static void goto_error_clicked(GtkWidget *widget, gpointer data)
{
	(void)widget;
	PlaygroundView *view = data;
	GeanyDocument *doc = document_find_by_id(view->source_document);
	if (!view->error_line || !DOC_VALID(doc))
		return;
	ScintillaObject *sci = doc->editor->sci;
	gint position = sci_get_position_from_line(sci, view->error_line - 1);
	navqueue_goto_position(document_get_current(), doc, position);
	document_grab_focus(doc);
}

/* EN: Refresh the input controls in panel data and report any input error.
 * RU: Обновляет элементы ввода панели из data и сообщает ошибку error при наличии. */
static void input_changed(const gchar *error, gpointer data)
{
	PlaygroundView *view = data;
	gboolean available = !view->stopping && insight_playground_run_can_input(view->run);
	gtk_widget_set_sensitive(view->stdin_entry, !view->stopping && insight_playground_run_has_input(view->run));
	gtk_widget_set_sensitive(view->send_input, available);
	gtk_widget_set_sensitive(view->send_eof, available);
	if (error)
		ui_set_statusbar(TRUE, "%s", error);
}

/* EN: Send the entry from panel data when widget is activated, then clear it.
 * RU: Отправляет текст поля панели из data при активации widget и очищает его. */
static void send_clicked(GtkWidget *widget, gpointer data)
{
	(void)widget;
	PlaygroundView *view = data;
	GtkEntry *entry = GTK_ENTRY(view->stdin_entry);
	if (insight_playground_run_send(view->run, gtk_entry_get_text(entry)))
		gtk_entry_set_text(entry, "");
}

/* EN: Close the standard input of the process in panel data. widget is unused.
 * RU: Закрывает стандартный ввод процесса панели из data. widget не используется. */
static void eof_clicked(GtkWidget *widget, gpointer data)
{
	(void)widget;
	PlaygroundView *view = data;
	insight_playground_run_end_input(view->run);
}
