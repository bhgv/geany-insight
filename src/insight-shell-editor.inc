/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Connects the Bash and ash tools to editor gestures and document lifecycle signals.
 * RU: Связывает инструменты Bash и ash с жестами редактора и сигналами документов. */

static gboolean shell_hooks_connected;

/* EN: Restore doc's breakpoints on first access to its path. A reload replaces in-memory markers.
 * RU: Восстанавливает точки doc при первом обращении к пути. При reload заменяет метки в памяти. */
static void shell_attach_breakpoints(GeanyDocument *doc, gboolean reload)
{
	if (!doc->real_path)
		return;
	ScintillaObject *sci = doc->editor->sci;
	const gchar *loaded = g_object_get_data(G_OBJECT(sci), SHELL_BREAKPOINT_PATH);
	if (!reload && g_strcmp0(loaded, doc->real_path) == 0)
		return;
	if (reload)
		SSM(sci, SCI_MARKERDELETEALL, SHELL_BREAKPOINT_MARKER, 0);
	g_object_set_data_full(G_OBJECT(sci), SHELL_BREAKPOINT_PATH, g_strdup(doc->real_path), g_free);
	shell_restore_breakpoints(doc);
}

/* EN: Load breakpoint state when shell doc opens or activates. object and data are unused.
 * RU: Загружает точки при открытии или активации скрипта doc. object и data не используются. */
static void shell_document_opened(G_GNUC_UNUSED GObject *object, GeanyDocument *doc,
	G_GNUC_UNUSED gpointer data)
{
	if (shell_document(doc))
		shell_attach_breakpoints(doc, FALSE);
}

/* EN: Reload doc's markers against its new text. object and data are unused.
 * RU: Переносит метки doc на заново загруженный текст. object и data не используются. */
static void shell_document_reloaded(G_GNUC_UNUSED GObject *object, GeanyDocument *doc,
	G_GNUC_UNUSED gpointer data)
{
	if (shell_document(doc))
		shell_attach_breakpoints(doc, TRUE);
}

/* EN: Save marker positions and carry an opted-in profile to doc's new path. object and data are unused.
 * RU: Сохраняет позиции меток и при включённой опции переносит настройки на новый путь doc.
 * object и data не используются. */
static void shell_document_saved(G_GNUC_UNUSED GObject *object, GeanyDocument *doc,
	G_GNUC_UNUSED gpointer data)
{
	if (!shell_document(doc) || !doc->real_path)
		return;
	GObject *editor = G_OBJECT(doc->editor->sci);
	g_object_set_data_full(editor, SHELL_BREAKPOINT_PATH, g_strdup(doc->real_path), g_free);
	shell_store_breakpoints(doc);

	ShellSettings *settings = g_object_get_data(editor, SHELL_SETTINGS_KEY);
	if (settings && settings->remember && g_strcmp0(settings->stored_path, doc->real_path))
	{
		GError *error = NULL;
		if (!shell_settings_store(doc, settings, &error))
		{
			ui_set_statusbar(FALSE, "%s %s", insight_tr("Could not save shell run settings."), error->message);
			g_error_free(error);
		}
	}
}

/* EN: Handle Shift-click on editor's marker margin from notice. Return true only for a shell breakpoint.
 * object and data are unused.
 * RU: Обрабатывает Shift-щелчок по полю меток editor из notice. Возвращает true для точки оболочки.
 * object и data не используются. */
static gboolean shell_margin_click(G_GNUC_UNUSED GObject *object, GeanyEditor *editor,
	SCNotification *notice, G_GNUC_UNUSED gpointer data)
{
	if (notice->nmhdr.code != SCN_MARGINCLICK || notice->margin != 0 ||
		notice->modifiers != SCMOD_SHIFT || !shell_document(editor->document))
		return FALSE;
	shell_attach_breakpoints(editor->document, FALSE);
	shell_change_breakpoints(editor->document, sci_get_line_from_position(editor->sci, notice->position));
	return TRUE;
}

/* EN: Go to the next shell breakpoint in doc, wrapping at the end of the buffer.
 * RU: Переходит к следующей точке оболочки в doc с возвратом к началу буфера. */
static void shell_next_breakpoint(GeanyDocument *doc)
{
	ScintillaObject *sci = doc->editor->sci;
	gint from = sci_get_line_from_position(sci, sci_get_current_position(sci));
	gint line = SSM(sci, SCI_MARKERNEXT, from + 1, SHELL_BREAKPOINT_MASK);
	if (line < 0)
		line = SSM(sci, SCI_MARKERNEXT, 0, SHELL_BREAKPOINT_MASK);
	if (line >= 0)
	{
		navqueue_goto_position(doc, doc, sci_get_position_from_line(sci, line));
		document_grab_focus(doc);
	}
	else
		ui_set_statusbar(FALSE, "%s", insight_tr("No shell breakpoints in this buffer"));
}

/* EN: Install shell editor handlers once and restore markers in documents already open.
 * RU: Однократно подключает обработчики оболочки и восстанавливает точки в открытых документах. */
static void shell_connect_editor(void)
{
	if (shell_hooks_connected)
		return;
	shell_hooks_connected = TRUE;
	g_signal_connect(geany_object, "document-open", G_CALLBACK(shell_document_opened), &shell_hooks_connected);
	g_signal_connect(geany_object, "document-activate", G_CALLBACK(shell_document_opened), &shell_hooks_connected);
	g_signal_connect(geany_object, "document-reload", G_CALLBACK(shell_document_reloaded), &shell_hooks_connected);
	g_signal_connect(geany_object, "document-save", G_CALLBACK(shell_document_saved), &shell_hooks_connected);
	g_signal_connect(geany_object, "editor-notify", G_CALLBACK(shell_margin_click), &shell_hooks_connected);
	guint i;
	foreach_document(i)
		shell_document_opened(NULL, documents[i], NULL);
}
