/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Lists cell markers in the active script and jumps from the chooser to the editor.
 * RU: Показывает маркеры ячеек активного скрипта и переходит из списка в редактор. */

#define CELL_LIST_LIMIT 4096

enum { CELL_LIST_LINE, CELL_LIST_TITLE, CELL_LIST_POSITION, CELL_LIST_COLUMNS };

typedef struct
{
	GtkListStore *store;
	gint caret;
	gint current;
	gint count;
	gboolean truncated;
} CellList;

/* EN: Add a marker at line and position with title of length bytes to list.
 * RU: Добавляет в list маркер со строкой line, позицией position и заголовком title длиной length. */
static gboolean add_cell_row(CellList *list, gint line, gint position, const gchar *title, gsize length)
{
	if (list->count == CELL_LIST_LIMIT)
	{
		list->truncated = TRUE;
		return FALSE;
	}
	gchar *label = cell_title(title, length);
	gtk_list_store_insert_with_values(list->store, NULL, -1, CELL_LIST_LINE, line + 1,
		CELL_LIST_TITLE, *label ? label : insight_tr("Untitled cell"), CELL_LIST_POSITION, position, -1);
	g_free(label);
	if (line <= list->caret)
		list->current = list->count;
	list->count++;
	return TRUE;
}

/* EN: Visit the marker at line and position, with title of length bytes.
 * following is unused. Include the implicit leading cell where applicable.
 * RU: Добавляет маркер на строке line, в позиции position, с title длиной length.
 * following не используется. При необходимости добавляет начальную ячейку. */
static gboolean visit_list_cell(gint line, gint position, gint following,
	const gchar *title, gsize length, gpointer data)
{
	(void)following;
	CellList *list = data;
	if (!list->count && line > 0)
	{
		const gchar *leading = insight_tr("Before the first marker");
		add_cell_row(list, 0, 0, leading, strlen(leading));
	}
	return add_cell_row(list, line, position, title, length);
}

/* EN: Accept the selected path in tree on activation. column and path are unused.
 * RU: Подтверждает выбранную строку tree. column и path не используются. */
static void cell_row_activated(GtkTreeView *tree, GtkTreePath *path, GtkTreeViewColumn *column, gpointer data)
{
	(void)tree;
	(void)path;
	(void)column;
	gtk_dialog_response(GTK_DIALOG(data), GTK_RESPONSE_ACCEPT);
}

/* EN: Open a searchable cell list for language in doc. Jump only if view's
 * editor snapshot still matches after the choice.
 * RU: Открывает список ячеек language в doc с поиском. Переходит к выбранной
 * строке, пока снимок редактора view актуален. */
static void pick_cell(PlaygroundView *view, GeanyDocument *doc, InsightPlaygroundLanguage language)
{
	ScintillaObject *sci = doc->editor->sci;
	CellList list = {
		.store = gtk_list_store_new(CELL_LIST_COLUMNS, G_TYPE_INT, G_TYPE_STRING, G_TYPE_INT),
		.caret = sci_get_line_from_position(sci, sci_get_current_position(sci)),
		.current = 0,
	};
	scan_cells(sci, language, visit_list_cell, &list);
	if (!list.count)
	{
		const gchar *label = insight_tr("Whole buffer");
		add_cell_row(&list, 0, 0, label, strlen(label));
	}
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Go to Cell"), GTK_WINDOW(main_widgets.window),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Go to"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-playground-cell-picker");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 520, 340);
	gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(list.store));
	g_object_unref(list.store);
	gtk_widget_set_name(tree, "insight-playground-cell-list");
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Line"),
		gtk_cell_renderer_text_new(), "text", CELL_LIST_LINE, NULL);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Cell"),
		gtk_cell_renderer_text_new(), "text", CELL_LIST_TITLE, NULL);
	gtk_tree_view_set_search_column(GTK_TREE_VIEW(tree), CELL_LIST_TITLE);
	g_signal_connect(tree, "row-activated", G_CALLBACK(cell_row_activated), dialog);
	GtkWidget *area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), tree);
	gtk_box_pack_start(GTK_BOX(area), scroll, TRUE, TRUE, 0);
	if (list.truncated)
		gtk_box_pack_start(GTK_BOX(area), gtk_label_new(insight_tr("Showing the first 4096 Playground cells")), FALSE, FALSE, 4);
	gtk_widget_show_all(area);
	GtkTreePath *current = gtk_tree_path_new_from_indices(list.current, -1);
	gtk_tree_view_set_cursor(GTK_TREE_VIEW(tree), current, NULL, FALSE);
	gtk_tree_path_free(current);
	gtk_widget_grab_focus(tree);

	guint document_id = doc->id;
	guint64 revision = view->cell_revision;
	gint position = -1;
	g_object_ref(dialog);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		GtkTreeModel *model;
		GtkTreeIter iter;
		if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), &model, &iter))
			gtk_tree_model_get(model, &iter, CELL_LIST_POSITION, &position, -1);
	}
	gtk_widget_destroy(dialog);
	g_object_unref(dialog);
	doc = document_get_current();
	if (position >= 0 && DOC_VALID(doc) && doc->id == document_id && view->cell_revision == revision)
	{
		navqueue_goto_position(doc, doc, position);
		document_grab_focus(doc);
	}
}
