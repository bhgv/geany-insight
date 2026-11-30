/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Runs one SourceKit-LSP workspace and synchronizes editor lifecycle events.
 * RU: Запускает один проект SourceKit-LSP и синхронизирует события редактора. */

/* EN: Stop the service and clear its markers, pending requests and refactoring views.
 * RU: Останавливает службу и очищает маркеры, ожидающие запросы и окна рефакторинга. */
static void swift_stop(void)
{
	if (swift_rename)
		gtk_widget_destroy(swift_rename->dialog);
	swift_calls_clear("Open Swift Call Hierarchy on a symbol");
	g_clear_handle_id(&swift.sync_timer, g_source_remove);
	g_clear_handle_id(&swift.completion_timer, g_source_remove);
	g_clear_pointer(&swift.completion, swift_request_free);
	for (guint i = 0; i < SWIFT_ACTION_COUNT; i++)
		g_clear_pointer(&swift.requests[i], swift_request_free);
	g_clear_pointer(&swift.transport, insight_swift_lsp_close);
	if (swift.buffers)
	{
		GHashTableIter iterator;
		gpointer buffer;
		g_hash_table_iter_init(&iterator, swift.buffers);
		while (g_hash_table_iter_next(&iterator, NULL, &buffer))
			swift_clear_diagnostics(buffer);
		g_clear_pointer(&swift.buffers, g_hash_table_unref);
	}
	g_clear_pointer(&swift.root, g_free);
	swift.ready = FALSE;
	if (swift.stop)
		gtk_widget_set_sensitive(swift.stop, FALSE);
	if (swift.workspace)
		insight_i18n_text(G_OBJECT(swift.workspace), "label", "{value}", "");
	if (swift.locations)
		gtk_list_store_clear(swift.locations);
	swift_status("Swift language server stopped");
}

/* EN: Stop the language session from widget. data is unused.
 * RU: Останавливает языковой сеанс из widget. data не используется. */
static void swift_stop_clicked(GtkWidget *widget, gpointer data)
{
	(void)widget;
	(void)data;
	swift_stop();
}

/* EN: Drop the failed session and display valid UTF-8 message. data is unused.
 * RU: Закрывает отказавший сеанс и показывает message в UTF-8. data не используется. */
static void swift_failed(const gchar *message, gpointer data)
{
	(void)data;
	swift_stop();
	gchar *valid = g_utf8_make_valid(message, -1);
	if (swift.status)
		insight_i18n_text(G_OBJECT(swift.status), "label", "SourceKit-LSP failed · {value}", valid);
	ui_set_statusbar(TRUE, "%s", valid);
	g_free(valid);
}

/* EN: Return the active buffer matching uri, or NULL if it has been closed.
 * RU: Возвращает активный буфер для uri либо NULL, если он закрыт. */
static SwiftBuffer *swift_buffer_by_uri(const gchar *uri)
{
	GHashTableIter iterator;
	gpointer value;
	g_hash_table_iter_init(&iterator, swift.buffers);
	while (g_hash_table_iter_next(&iterator, NULL, &value))
	{
		SwiftBuffer *buffer = value;
		if (g_str_equal(buffer->uri, uri))
			return buffer;
	}
	return NULL;
}

/* EN: Show diagnostics from fields of size count only if their version is
 * still current. Empty reports clear the previous diagnostics.
 * RU: Показывает диагностику fields из count полей для актуальной версии.
 * Пустой отчёт удаляет предыдущие сообщения. */
static void swift_receive_diagnostics(gchar **fields, guint count)
{
	gint version;
	if (count < 3 || (count - 3) % 6 != 0 || !swift_read_number(fields[2], 1, &version))
		return;
	gchar *uri = swift_decode(fields[1]);
	SwiftBuffer *buffer = uri ? swift_buffer_by_uri(uri) : NULL;
	g_free(uri);
	if (!buffer || buffer->version != version || buffer->sent != version)
		return;
	GeanyDocument *doc = document_find_by_id(buffer->id);
	if (!DOC_VALID(doc))
		return;
	swift_clear_diagnostics(buffer);
	static const gchar *const levels[] = {"Error", "Warning", "Information", "Hint"};
	for (guint i = 3; i < count; i += 6)
	{
		gint severity;
		SwiftSpan span;
		if (!swift_read_number(fields[i], 1, &severity) || severity > 4 ||
			!swift_span(fields + i + 1, 0, &span))
			continue;
		gchar *message = swift_decode(fields[i + 5]);
		if (!message)
			continue;
		swift_add_row(swift.diagnostics, buffer->uri, &span, insight_tr(levels[severity - 1]), message);
		swift_underline(doc, &span, severity);
		g_free(message);
	}
}

/* EN: Route line from the active language bridge. data is unused.
 * RU: Маршрутизирует line из активного языкового моста. data не используется. */
static void swift_receive(const gchar *line, gpointer data)
{
	(void)data;
	gchar **fields = g_strsplit(line, "\t", -1);
	guint count = g_strv_length(fields);
	if (g_strcmp0(fields[0], "ready") == 0)
	{
		swift.ready = TRUE;
		swift_status("SourceKit-LSP ready");
	}
	else if (count == 2 && g_str_equal(fields[0], "failure"))
	{
		gchar *message = swift_decode(fields[1]);
		swift_failed(message ? message : "Swift language server failed", NULL);
		g_free(message);
	}
	else if (g_strcmp0(fields[0], "diagnostics") == 0)
		swift_receive_diagnostics(fields, count);
	else if (count >= 3 && g_str_has_prefix(fields[0], "rename-"))
		swift_rename_receive(fields, count);
	else if (count >= 3 && g_str_has_prefix(fields[0], "calls-"))
		swift_calls_receive(fields, count);
	else
		swift_receive_result(fields, count);
	g_strfreev(fields);
}

/* EN: Start or reuse a SourceKit-LSP session for doc. report requests feedback
 * if the local Swift file or optional runtime commands are unavailable.
 * RU: Запускает или переиспользует SourceKit-LSP для doc. report включает
 * сообщение при отсутствии локального файла Swift или команд исполнения. */
static gboolean swift_start(GeanyDocument *doc, gboolean report)
{
	if (!swift_named_document(doc))
	{
		if (report)
			ui_set_statusbar(TRUE, "%s", insight_tr("Open a saved Swift file to start SourceKit-LSP"));
		return FALSE;
	}
	gchar *root = swift_workspace_root(doc->real_path);
	if (swift.transport && g_str_equal(swift.root, root))
	{
		g_free(root);
		return TRUE;
	}
	gchar *uri = g_filename_to_uri(root, NULL, NULL);
	gchar *server = g_find_program_in_path("sourcekit-lsp");
	gchar *python = g_find_program_in_path("python3");
	if (!python)
		python = g_find_program_in_path("python");
	gchar *helper = g_build_filename(app->datadir, "insight", "tools", "swift_lsp.py", NULL);
	InsightSwiftLspTransport *transport = NULL;
	GError *error = NULL;
	if (uri && server && python && g_file_test(helper, G_FILE_TEST_IS_REGULAR))
		transport = insight_swift_lsp_open(python, helper, server, uri,
			swift_receive, swift_failed, NULL, &error);
	g_free(helper);
	g_free(python);
	g_free(server);
	g_free(uri);
	if (!transport)
	{
		if (report)
		{
			const gchar *message = error ? error->message : insight_tr("SourceKit-LSP and Python 3 are required");
			ui_set_statusbar(TRUE, "%s", message);
		}
		g_clear_error(&error);
		g_free(root);
		return FALSE;
	}

	swift_stop();
	swift.transport = transport;
	swift.root = root;
	swift.buffers = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, swift_buffer_free);
	swift_create_panel();
	gchar *display = g_filename_display_name(root);
	insight_i18n_text(G_OBJECT(swift.workspace), "label", "{value}", display);
	g_free(display);
	gtk_widget_set_sensitive(swift.stop, TRUE);
	swift_status("Starting SourceKit-LSP…");
	swift_remember(doc);
	guint iterator;
	foreach_document(iterator)
		swift_remember(documents[iterator]);
	swift_sync_all();
	return TRUE;
}

/* EN: Register a newly opened doc with the current workspace. object and data
 * are unused. Notify any rename view of the changed set of open buffers.
 * RU: Регистрирует открытый doc в текущем проекте. object и data не используются.
 * Уведомляет диалог переименования об изменении состава открытых буферов. */
static void swift_opened(GObject *object, GeanyDocument *doc, gpointer data)
{
	(void)object;
	(void)data;
	SwiftBuffer *buffer = swift_remember(doc);
	if (buffer)
		swift_sync(buffer);
	swift_rename_workspace_changed();
}

/* EN: Forget doc and invalidate refactoring results when a Swift buffer closes.
 * object and data are unused.
 * RU: Удаляет doc и сбрасывает результаты рефакторинга при закрытии буфера Swift.
 * object и data не используются. */
static void swift_closed(GObject *object, GeanyDocument *doc, gpointer data)
{
	(void)object;
	(void)data;
	if (swift_buffer(doc) && doc->changed)
		swift_calls_source_changed();
	swift_forget(doc);
	swift_rename_workspace_changed();
}

/* EN: Reconcile doc and refactoring views after saving or renaming. object and data are unused.
 * RU: Синхронизирует doc и окна рефакторинга после сохранения. object и data не нужны. */
static void swift_saved(GObject *object, GeanyDocument *doc, gpointer data)
{
	(void)object;
	(void)data;
	SwiftBuffer *buffer = swift_buffer(doc);
	if (buffer)
	{
		gchar *uri = doc->real_path ? g_filename_to_uri(doc->real_path, NULL, NULL) : NULL;
		if (g_strcmp0(uri, buffer->uri))
		{
			swift_forget(doc);
			swift_calls_source_changed();
		}
		g_free(uri);
	}
	buffer = swift_remember(doc);
	if (buffer && swift_sync(buffer))
		insight_swift_lsp_send(swift.transport, g_strdup_printf("save\t%s\n", buffer->encoded_uri));
	swift_rename_workspace_changed();
}

/* EN: Refresh doc when object reports a new filetype. old_type and data are
 * unused. Clear Playground values and previous Swift results.
 * RU: Обновляет doc при смене типа файла от object. old_type и data не нужны.
 * Очищает значения Playground и прежние результаты Swift. */
static void swift_type_changed(GObject *object, GeanyDocument *doc, GeanyFiletype *old_type, gpointer data)
{
	(void)old_type;
	insight_swift_playground_text_changed(doc);
	if (swift_buffer(doc))
		swift_calls_source_changed();
	swift_forget(doc);
	swift_opened(object, doc, data);
}

/* EN: Invalidate old results on a text change of editor described by notice.
 * object and data are unused. Return false so normal notifications continue.
 * RU: Удаляет устаревшие результаты при изменении editor по notice.
 * object и data не нужны. Возвращает false для обычной обработки уведомлений. */
static gboolean swift_editor_notice(GObject *object, GeanyEditor *editor, SCNotification *notice, gpointer data)
{
	(void)object;
	(void)data;
	if (notice->nmhdr.code != SCN_MODIFIED ||
		!(notice->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)))
		return FALSE;
	GeanyDocument *doc = editor->document;
	insight_swift_playground_text_changed(doc);
	SwiftBuffer *buffer = swift_buffer(doc);
	if (buffer)
	{
		swift.revision++;
		swift.edit_revision++;
		buffer->version = ++swift.next_version;
		swift_clear_diagnostics(buffer);
		swift_calls_source_changed();
		swift_rename_workspace_changed();
		if (swift.locations)
			gtk_list_store_clear(swift.locations);
		g_clear_handle_id(&swift.sync_timer, g_source_remove);
		swift.sync_timer = g_timeout_add(160, swift_sync_idle, NULL);
	}
	return FALSE;
}

/* EN: Handle a Swift menu action. widget is unused, data identifies the action.
 * RU: Обрабатывает команду меню Swift. widget не нужен, data определяет действие. */
static void swift_menu_action(GtkWidget *widget, gpointer data)
{
	(void)widget;
	gint action = GPOINTER_TO_INT(data);
	GeanyDocument *doc = document_get_current();
	if (action == SWIFT_ACTION_COUNT + 1 && swift.transport && !swift_named_document(doc))
	{
		swift_reveal(0);
		return;
	}
	if (!swift_start(doc, TRUE))
		return;
	if (action >= SWIFT_ACTION_COUNT)
	{
		swift_reveal(0);
		return;
	}
	if (swift_remember(doc))
	{
		gint position = sci_get_current_position(doc->editor->sci);
		swift_submit(swift_request_new(action, doc->editor, position, 0, TRUE));
	}
}

/* EN: Add user-visible Swift service actions to menu.
 * RU: Добавляет в menu пользовательские команды языка Swift. */
void insight_swift_language_menu(GtkWidget *menu)
{
	static const struct
	{
		const gchar *label;
		const gchar *id;
		void (*activate)(GtkWidget *, gpointer);
		gint action;
	} items[] = {
		{"Start Swift Language Server", "insight-swift-start", swift_menu_action, SWIFT_ACTION_COUNT},
		{"Show Swift Diagnostics", "insight-swift-show-diagnostics", swift_menu_action, SWIFT_ACTION_COUNT + 1},
		{"Go to Swift Definition", "insight-swift-definition", swift_menu_action, SWIFT_DEFINITION},
		{"Find Swift References", "insight-swift-references", swift_menu_action, SWIFT_REFERENCES},
		{"Swift Symbol Information", "insight-swift-hover", swift_menu_action, SWIFT_HOVER},
		{"Rename Swift Symbol…", "insight-swift-rename-symbol", swift_rename_open, 0},
		{"Show Swift Call Hierarchy", "insight-swift-show-calls", swift_calls_open, 0},
	};
	for (guint i = 0; i < G_N_ELEMENTS(items); i++)
	{
		GtkWidget *item = gtk_menu_item_new();
		gtk_widget_set_name(item, items[i].id);
		insight_i18n_key(G_OBJECT(item), "label", items[i].label);
		g_signal_connect(item, "activate", G_CALLBACK(items[i].activate), GINT_TO_POINTER(items[i].action));
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
		gtk_widget_show(item);
	}
}

/* EN: Connect editor and document notifications for Swift while the workbench is alive.
 * RU: Подключает уведомления редактора и документов для Swift на время работы панели. */
void insight_swift_language_init(void)
{
	swift.handlers[0] = g_signal_connect(geany_object, "document-open", G_CALLBACK(swift_opened), NULL);
	swift.handlers[1] = g_signal_connect(geany_object, "document-close", G_CALLBACK(swift_closed), NULL);
	swift.handlers[2] = g_signal_connect(geany_object, "document-save", G_CALLBACK(swift_saved), NULL);
	swift.handlers[3] = g_signal_connect(geany_object, "document-filetype-set", G_CALLBACK(swift_type_changed), NULL);
	swift.handlers[4] = g_signal_connect(geany_object, "editor-notify", G_CALLBACK(swift_editor_notice), NULL);
}

/* EN: Disconnect editor signals and stop the Swift service before workbench shutdown.
 * RU: Отключает сигналы редактора и останавливает службу Swift до закрытия панели. */
void insight_swift_language_finalize(void)
{
	for (guint i = 0; i < G_N_ELEMENTS(swift.handlers); i++)
		g_signal_handler_disconnect(geany_object, swift.handlers[i]);
	swift_stop();
	if (swift.page)
		gtk_widget_destroy(swift.page);
	memset(&swift, 0, sizeof swift);
}
