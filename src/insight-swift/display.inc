/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Renders Swift diagnostics, source results and the language service panel.
 * RU: Показывает диагностику Swift, результаты переходов и языковую панель. */

enum
{
	SWIFT_ROW_FILE,
	SWIFT_ROW_LINE,
	SWIFT_ROW_SEVERITY,
	SWIFT_ROW_MESSAGE,
	SWIFT_ROW_URI,
	SWIFT_ROW_COLUMN,
	SWIFT_ROW_COUNT
};

static void swift_stop_clicked(GtkWidget *widget, gpointer data);
static GtkWidget *swift_calls_panel(void);

/* EN: Open the file at uri and jump from the active buffer to span in UTF-16.
 * Return false when the source or position is unavailable.
 * RU: Открывает файл uri и переходит из текущего буфера к span в UTF-16.
 * Возвращает false, если исходник или позиция недоступны. */
static gboolean swift_jump(const gchar *uri, const SwiftSpan *span)
{
	gchar *path = g_filename_from_uri(uri, NULL, NULL);
	if (!path)
		return FALSE;
	GeanyDocument *origin = document_get_current();
	GeanyDocument *destination = document_open_file(path, FALSE, NULL, NULL);
	g_free(path);
	if (!DOC_VALID(destination))
		return FALSE;
	gint offset = swift_editor_point(destination->editor->sci, span->line, span->column);
	if (offset < 0)
		return FALSE;
	navqueue_goto_position(origin, destination, offset);
	document_grab_focus(destination);
	return TRUE;
}

/* EN: Jump to the source stored at path in tree. column and data are unused.
 * RU: Переходит к исходнику записи path в tree. column и data не используются. */
static void swift_activate_row(GtkTreeView *tree, GtkTreePath *path, GtkTreeViewColumn *column, gpointer data)
{
	(void)column;
	(void)data;
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter iter;
	if (!gtk_tree_model_get_iter(model, &iter, path))
		return;
	gchar *uri = NULL;
	SwiftSpan span = {0};
	gtk_tree_model_get(model, &iter, SWIFT_ROW_URI, &uri, SWIFT_ROW_LINE, &span.line,
		SWIFT_ROW_COLUMN, &span.column, -1);
	span.line--;
	if (!swift_jump(uri, &span))
		ui_set_statusbar(TRUE, "%s", insight_tr("Swift source location is unavailable"));
	g_free(uri);
}

/* EN: Return an owned workspace-relative display path for uri, or NULL for non-local URIs.
 * RU: Возвращает отображаемый путь uri относительно проекта либо NULL для нелокальных URI. */
static gchar *swift_display_path(const gchar *uri)
{
	gchar *native = g_filename_from_uri(uri, NULL, NULL);
	if (!native)
		return NULL;
	GFile *document = g_file_new_for_path(native);
	GFile *root = g_file_new_for_path(swift.root);
	gchar *relative = g_file_get_relative_path(root, document);
	gchar *name = g_filename_display_name(relative ? relative : native);
	g_free(relative);
	g_free(native);
	g_object_unref(document);
	g_object_unref(root);
	return name;
}

/* EN: Append span at uri to store, with optional severity and message.
 * RU: Добавляет span для uri в store с необязательными severity и message. */
static void swift_add_row(GtkListStore *store, const gchar *uri, const SwiftSpan *span,
	const gchar *severity, const gchar *message)
{
	gchar *name = swift_display_path(uri);
	if (!name)
		return;
	GtkTreeIter iter;
	gtk_list_store_append(store, &iter);
	gtk_list_store_set(store, &iter, SWIFT_ROW_FILE, name, SWIFT_ROW_LINE, span->line + 1,
		SWIFT_ROW_SEVERITY, severity, SWIFT_ROW_MESSAGE, message, SWIFT_ROW_URI, uri,
		SWIFT_ROW_COLUMN, span->column, -1);
	g_free(name);
}

/* EN: Make a source list and return its scroller, publishing store for updates.
 * id names the tree. diagnostics selects severity and message columns.
 * RU: Создаёт список с прокруткой и передаёт store для обновлений.
 * id задаёт имя списка. diagnostics включает столбцы важности и сообщения. */
static GtkWidget *swift_result_view(const gchar *id, GtkListStore **store, gboolean diagnostics)
{
	*store = gtk_list_store_new(SWIFT_ROW_COUNT, G_TYPE_STRING, G_TYPE_INT, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT);
	GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(*store));
	g_object_unref(*store);
	gtk_widget_set_name(tree, id);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("File"),
		gtk_cell_renderer_text_new(), "text", SWIFT_ROW_FILE, NULL);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Line"),
		gtk_cell_renderer_text_new(), "text", SWIFT_ROW_LINE, NULL);
	if (diagnostics)
	{
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Severity"),
			gtk_cell_renderer_text_new(), "text", SWIFT_ROW_SEVERITY, NULL);
		GtkCellRenderer *message = gtk_cell_renderer_text_new();
		g_object_set(message, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Message"),
			message, "text", SWIFT_ROW_MESSAGE, NULL);
		gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(tree), SWIFT_ROW_MESSAGE);
	}
	g_signal_connect(tree, "row-activated", G_CALLBACK(swift_activate_row), NULL);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), tree);
	return scroll;
}

/* EN: Create the Swift page lazily with diagnostics, locations and call hierarchy tabs.
 * RU: Создаёт по требованию панель Swift со вкладками диагностики, переходов и иерархии вызовов. */
static void swift_create_panel(void)
{
	if (swift.page)
		return;
	swift.page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	swift.tabs = gtk_notebook_new();
	swift.status = gtk_label_new(NULL);
	swift.workspace = gtk_label_new(NULL);
	swift.stop = gtk_button_new();
	gtk_widget_set_name(swift.page, "insight-swift-language");
	g_object_set_data(G_OBJECT(swift.page), "insight-message-keep-active", GINT_TO_POINTER(1));
	gtk_widget_set_name(swift.status, "insight-swift-language-status");
	gtk_widget_set_name(swift.stop, "insight-swift-language-stop-button");
	gtk_label_set_ellipsize(GTK_LABEL(swift.workspace), PANGO_ELLIPSIZE_START);
	gtk_label_set_ellipsize(GTK_LABEL(swift.status), PANGO_ELLIPSIZE_END);
	gtk_label_set_xalign(GTK_LABEL(swift.workspace), 0);
	insight_i18n_key(G_OBJECT(swift.status), "label", "Swift language server stopped");
	insight_i18n_key(G_OBJECT(swift.stop), "label", "Stop");
	gtk_widget_set_sensitive(swift.stop, FALSE);
	g_signal_connect(swift.stop, "clicked", G_CALLBACK(swift_stop_clicked), NULL);
	GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(header), swift.stop, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(header), swift.workspace, TRUE, TRUE, 0);
	gtk_box_pack_end(GTK_BOX(header), insight_panel_help_button("swift-playground.md"), FALSE, FALSE, 0);
	gtk_box_pack_end(GTK_BOX(header), swift.status, FALSE, FALSE, 0);
	GtkWidget *label = gtk_label_new(NULL);
	insight_i18n_key(G_OBJECT(label), "label", "Swift Diagnostics");
	gtk_notebook_append_page(GTK_NOTEBOOK(swift.tabs),
		swift_result_view("insight-swift-diagnostics", &swift.diagnostics, TRUE), label);
	label = gtk_label_new(NULL);
	insight_i18n_key(G_OBJECT(label), "label", "Swift Locations");
	gtk_notebook_append_page(GTK_NOTEBOOK(swift.tabs),
		swift_result_view("insight-swift-locations", &swift.locations, FALSE), label);
	label = gtk_label_new(NULL);
	insight_i18n_key(G_OBJECT(label), "label", "Call Hierarchy");
	gtk_notebook_append_page(GTK_NOTEBOOK(swift.tabs), swift_calls_panel(), label);
	gtk_box_pack_start(GTK_BOX(swift.page), header, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(swift.page), swift.tabs, TRUE, TRUE, 0);
	label = gtk_label_new(NULL);
	insight_i18n_key(G_OBJECT(label), "label", "Swift Language");
	gtk_notebook_append_page(GTK_NOTEBOOK(main_widgets.message_window_notebook), swift.page, label);
	gtk_widget_show(label);
	gtk_widget_show_all(swift.page);
}

/* EN: Reveal the Swift message pane and select child tab, where zero is diagnostics.
 * RU: Показывает панель сообщений Swift и выбирает tab, ноль означает диагностику. */
static void swift_reveal(gint tab)
{
	swift_create_panel();
	GtkNotebook *notebook = GTK_NOTEBOOK(main_widgets.message_window_notebook);
	gtk_notebook_set_current_page(GTK_NOTEBOOK(swift.tabs), tab);
	msgwin_switch_tab(gtk_notebook_page_num(notebook, swift.page), TRUE);
}

/* EN: Set the per-session Swift status to key when the panel exists.
 * RU: Устанавливает состояние сеанса Swift по key, если панель создана. */
static void swift_status(const gchar *key)
{
	if (swift.status)
		insight_i18n_key(G_OBJECT(swift.status), "label", key);
}

/* EN: Clear only Swift diagnostics for buffer from the editor and message model.
 * RU: Удаляет из редактора и списка сообщений только диагностику Swift для buffer. */
static void swift_clear_diagnostics(const SwiftBuffer *buffer)
{
	GeanyDocument *doc = document_find_by_id(buffer->id);
	if (DOC_VALID(doc))
	{
		editor_indicator_clear(doc->editor, SWIFT_DIAGNOSTIC_ERROR);
		editor_indicator_clear(doc->editor, SWIFT_DIAGNOSTIC_WARNING);
	}
	if (!swift.diagnostics)
		return;
	GtkTreeModel *model = GTK_TREE_MODEL(swift.diagnostics);
	GtkTreeIter iter;
	gboolean more = gtk_tree_model_get_iter_first(model, &iter);
	while (more)
	{
		gchar *uri = NULL;
		gtk_tree_model_get(model, &iter, SWIFT_ROW_URI, &uri, -1);
		gboolean match = g_str_equal(uri, buffer->uri);
		g_free(uri);
		more = match ? gtk_list_store_remove(swift.diagnostics, &iter) : gtk_tree_model_iter_next(model, &iter);
	}
}

/* EN: Underline span in doc with the given diagnostic severity. Hint and
 * information messages appear only in the list.
 * RU: Подчёркивает span в doc по важности severity. Подсказки и информация
 * отображаются в списке. */
static void swift_underline(GeanyDocument *doc, const SwiftSpan *span, gint severity)
{
	if (severity > 2)
		return;
	ScintillaObject *sci = doc->editor->sci;
	gint start = swift_editor_point(sci, span->line, span->column);
	gint end = swift_editor_point(sci, span->end_line, span->end_column);
	if (start < 0 || end < start)
		return;
	if (end == start)
		end = SWIFT_SCI(sci, SCI_POSITIONAFTER, end, 0);
	gint indicator = severity == 1 ? SWIFT_DIAGNOSTIC_ERROR : SWIFT_DIAGNOSTIC_WARNING;
	SWIFT_SCI(sci, SCI_INDICSETSTYLE, indicator, INDIC_SQUIGGLEPIXMAP);
	SWIFT_SCI(sci, SCI_INDICSETFORE, indicator, severity == 1 ? 0x3e46d1 : 0x0078aa);
	editor_indicator_set_on_range(doc->editor, indicator, start, end);
}
