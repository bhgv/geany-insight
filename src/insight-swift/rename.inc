/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Prepares a Swift symbol rename and reviews the workspace edit in a native dialog.
 * RU: Подготавливает переименование символа Swift и показывает правки проекта в диалоге. */

enum
{
	SWIFT_RENAME_FILE,
	SWIFT_RENAME_LINE,
	SWIFT_RENAME_COLUMN,
	SWIFT_RENAME_BEFORE,
	SWIFT_RENAME_AFTER,
	SWIFT_RENAME_COLUMNS
};

enum
{
	SWIFT_RENAME_PREVIEW = 1,
	SWIFT_RENAME_APPLY
};

typedef struct
{
	GtkWidget *dialog;
	GtkWidget *entry;
	GtkWidget *original;
	GtkWidget *status;
	GtkListStore *store;
	SwiftRenamePlan *plan;
	gchar *symbol;
	guint origin;
	gint position;
	guint64 revision;
	gint pending;
	gboolean preparing;
	gboolean applying;
	gboolean stale;
	gboolean closed;
} SwiftRenameView;

static SwiftRenameView *swift_rename;

/* EN: Show localized key in view, substituting value when present.
 * RU: Показывает в view локализованный key с подстановкой value при наличии. */
static void swift_rename_status(SwiftRenameView *view, const gchar *key, const gchar *value)
{
	if (value)
		insight_i18n_text(G_OBJECT(view->status), "label", key, value);
	else
		insight_i18n_key(G_OBJECT(view->status), "label", key);
}

/* EN: Refresh view's enabled actions based on captured symbol, preview and pending work.
 * RU: Обновляет доступность команд view по символу, предпросмотру и текущей операции. */
static void swift_rename_controls(SwiftRenameView *view)
{
	if (view->closed)
		return;
	gboolean editable = view->symbol && !view->pending && !view->stale && !view->applying;
	const gchar *name = gtk_entry_get_text(GTK_ENTRY(view->entry));
	gtk_widget_set_sensitive(view->entry, editable);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(view->dialog), SWIFT_RENAME_PREVIEW,
		editable && *name && g_strcmp0(name, view->symbol) != 0);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(view->dialog), SWIFT_RENAME_APPLY,
		editable && view->plan && view->plan->edits > 0);
}

/* EN: Disable an outdated rename dialog when the captured workspace changes.
 * RU: Блокирует устаревший диалог переименования при изменении снимка проекта. */
static void swift_rename_workspace_changed(void)
{
	SwiftRenameView *view = swift_rename;
	if (!view || view->stale || view->applying || view->revision == swift.revision)
		return;
	view->stale = TRUE;
	view->pending = 0;
	g_clear_pointer(&view->plan, swift_rename_plan_free);
	swift_rename_status(view, "Swift source changed. Open Rename Swift Symbol again.", NULL);
	swift_rename_controls(view);
}

/* EN: Drop the old plan when entry changes. data is the rename view.
 * RU: Удаляет прежний план при изменении entry. data содержит диалог переименования. */
static void swift_rename_name_changed(GtkEditable *entry, gpointer data)
{
	(void)entry;
	SwiftRenameView *view = data;
	if (view->pending || view->stale)
		return;
	g_clear_pointer(&view->plan, swift_rename_plan_free);
	gtk_list_store_clear(view->store);
	swift_rename_status(view, "Preview the Swift rename before applying", NULL);
	swift_rename_controls(view);
}

/* EN: Request server edits for view's name at the captured symbol position.
 * RU: Запрашивает правки для имени из view в сохранённой позиции символа. */
static void swift_rename_preview(SwiftRenameView *view)
{
	swift_rename_workspace_changed();
	if (view->pending || view->stale || !view->symbol || view->applying)
		return;
	const gchar *name = gtk_entry_get_text(GTK_ENTRY(view->entry));
	if (!*name || g_str_equal(name, view->symbol))
		return;
	GeanyDocument *origin = document_find_by_id(view->origin);
	gchar *encoded = g_base64_encode((const guchar *)name, strlen(name));
	g_clear_pointer(&view->plan, swift_rename_plan_free);
	gtk_list_store_clear(view->store);
	gint identifier = ++swift.next_request;
	if (swift_source_request("rename", origin, view->position, identifier, encoded))
	{
		view->pending = identifier;
		view->plan = swift_rename_plan_new();
		swift_rename_status(view, "Preparing Swift rename…", NULL);
	}
	else
		swift_rename_status(view, "Could not request Swift rename", NULL);
	g_free(encoded);
	swift_rename_controls(view);
}

/* EN: Commit the staged view edits to buffers after preflight, retaining the
 * dialog across document callbacks. Each changed buffer has a single Undo step.
 * RU: Применяет правки view в буферы после проверок, удерживая диалог в
 * обработчиках документов. Для каждого буфера создаётся один шаг Undo. */
static void swift_rename_apply(SwiftRenameView *view)
{
	swift_rename_workspace_changed();
	if (view->pending || view->stale || view->applying || !view->plan || !view->plan->edits)
		return;
	GtkWidget *dialog = g_object_ref(view->dialog);
	GeanyDocument *active = document_get_current();
	guint previous = DOC_VALID(active) ? active->id : 0;
	guint total = view->plan->files->len;
	guint applied = 0;
	view->applying = TRUE;
	swift_rename_controls(view);
	if (swift_rename_preflight(view->plan, &view->closed))
	{
		for (guint i = 0; i < total && !view->closed; i++)
		{
			SwiftRenameFile *file = g_ptr_array_index(view->plan->files, i);
			if (!swift_rename_apply_file(file))
				break;
			applied++;
		}
	}

	active = previous ? document_find_by_id(previous) : NULL;
	if (DOC_VALID(active) && !view->closed)
		document_show_tab(active);
	if (!view->closed)
	{
		if (!applied)
			swift_rename_status(view, "Swift rename sources changed or could not be opened. Preview again.", NULL);
		else
		{
			gchar *message = insight_i18n_printf(
				"Renamed in %u of %u buffers. Use Undo in each buffer.", applied, total);
			swift_rename_status(view, "{value}", message);
			g_free(message);
		}
		view->stale = applied > 0 || view->revision != swift.revision;
		g_clear_pointer(&view->plan, swift_rename_plan_free);
		view->applying = FALSE;
		swift_rename_controls(view);
	}
	g_object_unref(dialog);
}

/* EN: Handle response from dialog. data is the view. Close cancels requests.
 * RU: Обрабатывает response из dialog. data содержит диалог; закрытие отменяет запросы. */
static void swift_rename_response(GtkDialog *dialog, gint response, gpointer data)
{
	SwiftRenameView *view = data;
	if (response == SWIFT_RENAME_PREVIEW)
		swift_rename_preview(view);
	else if (response == SWIFT_RENAME_APPLY)
		swift_rename_apply(view);
	else
		gtk_widget_destroy(GTK_WIDGET(dialog));
}

/* EN: Detach dialog and mark its view in data closed, including during apply.
 * RU: Отсоединяет dialog и отмечает диалог из data закрытым, в том числе при применении. */
static void swift_rename_destroy(GtkWidget *dialog, gpointer data)
{
	(void)dialog;
	SwiftRenameView *view = data;
	view->closed = TRUE;
	if (swift_rename == view)
		swift_rename = NULL;
}

/* EN: Free the rename view in data when the dialog has been released.
 * RU: Освобождает состояние диалога из data после уничтожения диалога. */
static void swift_rename_view_free(gpointer data)
{
	SwiftRenameView *view = data;
	g_clear_pointer(&view->plan, swift_rename_plan_free);
	g_free(view->symbol);
	g_free(view);
}

/* EN: Build an owned rename view and its modeless dialog for doc at position.
 * RU: Создаёт состояние и немодальный диалог переименования для doc в позиции position. */
static SwiftRenameView *swift_rename_dialog(GeanyDocument *doc, gint position)
{
	SwiftRenameView *view = g_new0(SwiftRenameView, 1);
	view->origin = doc->id;
	view->position = position;
	view->revision = swift.revision;
	view->dialog = gtk_dialog_new_with_buttons(NULL, GTK_WINDOW(main_widgets.window),
		GTK_DIALOG_DESTROY_WITH_PARENT, NULL, NULL);
	gtk_widget_set_name(view->dialog, "insight-swift-rename-dialog");
	gtk_window_set_default_size(GTK_WINDOW(view->dialog), 820, 360);
	insight_i18n_key(G_OBJECT(view->dialog), "title", "Rename Swift Symbol");
	GtkWidget *close = gtk_dialog_add_button(GTK_DIALOG(view->dialog), "", GTK_RESPONSE_CLOSE);
	GtkWidget *preview = gtk_dialog_add_button(GTK_DIALOG(view->dialog), "", SWIFT_RENAME_PREVIEW);
	GtkWidget *apply = gtk_dialog_add_button(GTK_DIALOG(view->dialog), "", SWIFT_RENAME_APPLY);
	gtk_widget_set_name(preview, "insight-swift-rename-preview");
	gtk_widget_set_name(apply, "insight-swift-rename-apply");
	insight_i18n_key(G_OBJECT(close), "label", "Close");
	insight_i18n_key(G_OBJECT(preview), "label", "Preview");
	insight_i18n_key(G_OBJECT(apply), "label", "Apply to Buffers");
	gtk_dialog_set_default_response(GTK_DIALOG(view->dialog), SWIFT_RENAME_PREVIEW);
	GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(view->dialog));
	gtk_container_set_border_width(GTK_CONTAINER(content), 12);
	gtk_box_set_spacing(GTK_BOX(content), 8);

	view->entry = gtk_entry_new();
	view->original = gtk_label_new(NULL);
	view->status = gtk_label_new(NULL);
	gtk_widget_set_name(view->entry, "insight-swift-rename-name");
	gtk_widget_set_name(view->status, "insight-swift-rename-status");
	gtk_entry_set_activates_default(GTK_ENTRY(view->entry), TRUE);
	gtk_entry_set_max_length(GTK_ENTRY(view->entry), 1024);
	gtk_label_set_xalign(GTK_LABEL(view->original), 0);
	gtk_label_set_ellipsize(GTK_LABEL(view->original), PANGO_ELLIPSIZE_END);
	gtk_label_set_xalign(GTK_LABEL(view->status), 0);
	gtk_label_set_line_wrap(GTK_LABEL(view->status), TRUE);
	GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	GtkWidget *label = gtk_label_new(NULL);
	insight_i18n_key(G_OBJECT(label), "label", "New Name");
	gtk_label_set_mnemonic_widget(GTK_LABEL(label), view->entry);
	gtk_box_pack_start(GTK_BOX(row), label, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), view->entry, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(content), view->original, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(content), row, FALSE, FALSE, 0);

	view->store = gtk_list_store_new(SWIFT_RENAME_COLUMNS, G_TYPE_STRING, G_TYPE_UINT,
		G_TYPE_UINT, G_TYPE_STRING, G_TYPE_STRING);
	GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view->store));
	g_object_unref(view->store);
	gtk_widget_set_name(tree, "insight-swift-rename-edits");
	static const gchar *const titles[] = {"File", "Line", "Column", "Before", "After"};
	for (guint i = 0; i < G_N_ELEMENTS(titles); i++)
	{
		GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(insight_tr(titles[i]),
			gtk_cell_renderer_text_new(), "text", i, NULL);
		gtk_tree_view_column_set_resizable(column, TRUE);
		insight_i18n_key(G_OBJECT(column), "title", titles[i]);
		gtk_tree_view_append_column(GTK_TREE_VIEW(tree), column);
	}
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), tree);
	gtk_box_pack_start(GTK_BOX(content), scroll, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(content), view->status, FALSE, FALSE, 0);
	g_signal_connect(view->entry, "changed", G_CALLBACK(swift_rename_name_changed), view);
	g_signal_connect(view->dialog, "response", G_CALLBACK(swift_rename_response), view);
	g_signal_connect(view->dialog, "destroy", G_CALLBACK(swift_rename_destroy), view);
	g_object_set_data_full(G_OBJECT(view->dialog), "insight-swift-rename", view, swift_rename_view_free);
	return view;
}

/* EN: Prepare a rename at the current Swift caret. widget and data are unused.
 * RU: Подготавливает переименование в позиции курсора Swift. widget и data не используются. */
static void swift_rename_open(GtkWidget *widget, gpointer data)
{
	(void)widget;
	(void)data;
	GeanyDocument *doc = document_get_current();
	if (!swift_start(doc, TRUE))
		return;
	if (swift_rename)
		gtk_widget_destroy(swift_rename->dialog);
	swift_remember(doc);

	gint position = sci_get_current_position(doc->editor->sci);
	SwiftRenameView *view = swift_rename_dialog(doc, position);
	swift_rename = view;
	gint identifier = ++swift.next_request;
	if (swift_source_request("prepare", doc, position, identifier, NULL))
	{
		view->pending = identifier;
		view->preparing = TRUE;
		swift_rename_status(view, "Preparing Swift rename…", NULL);
	}
	else
		swift_rename_status(view, "Could not request Swift rename", NULL);
	swift_rename_controls(view);
	gtk_widget_show_all(view->dialog);
}

/* EN: Show the exact staged edits in view with file and line labels.
 * RU: Показывает точные подготовленные правки в view с файлами и номерами строк. */
static void swift_rename_show(SwiftRenameView *view)
{
	for (guint i = 0; i < view->plan->files->len; i++)
	{
		SwiftRenameFile *file = g_ptr_array_index(view->plan->files, i);
		gchar *name = swift_display_path(file->uri);
		for (guint j = 0; j < file->plan->hits->len; j++)
		{
			InsightReplaceHit *hit = g_ptr_array_index(file->plan->hits, j);
			gchar *before = g_strndup(file->plan->before + hit->begin, hit->end - hit->begin);
			gtk_list_store_insert_with_values(view->store, NULL, -1,
				SWIFT_RENAME_FILE, name, SWIFT_RENAME_LINE, hit->line, SWIFT_RENAME_COLUMN, hit->column,
				SWIFT_RENAME_BEFORE, before, SWIFT_RENAME_AFTER, hit->replacement, -1);
			g_free(before);
		}
		g_free(name);
	}
	gchar *summary = insight_i18n_printf("%u edits in %u files. Apply changes the editor buffers.",
		view->plan->edits, view->plan->files->len);
	swift_rename_status(view, "{value}", summary);
	g_free(summary);
}

/* EN: Read the prepared range and placeholder in fields against view's origin.
 * Update the symbol and select its base name for editing.
 * RU: Читает подготовленный диапазон и имя из fields для исходника view.
 * Обновляет символ и выделяет базовое имя для редактирования. */
static void swift_rename_prepared(SwiftRenameView *view, gchar **fields)
{
	GeanyDocument *doc = document_find_by_id(view->origin);
	SwiftSpan span;
	if (!swift_buffer(doc) || !swift_span(fields + 2, 0, &span))
		return;
	ScintillaObject *sci = doc->editor->sci;
	gint begin = swift_editor_point(sci, span.line, span.column);
	gint end = swift_editor_point(sci, span.end_line, span.end_column);
	if (begin < 0 || end <= begin)
		return;
	gchar *symbol = swift_decode(fields[6]);
	if (!symbol)
		return;
	if (!*symbol)
	{
		g_free(symbol);
		symbol = sci_get_contents_range(sci, begin, end);
	}
	g_free(view->symbol);
	view->symbol = symbol;
	gtk_entry_set_text(GTK_ENTRY(view->entry), symbol);
	insight_i18n_text(G_OBJECT(view->original), "label", "Swift symbol {value}", symbol);
}

/* EN: Finish view's prepare or preview request using encoded_error from the bridge.
 * RU: Завершает подготовку или предпросмотр view по encoded_error из моста. */
static void swift_rename_done(SwiftRenameView *view, const gchar *encoded_error)
{
	view->pending = 0;
	gchar *error = swift_decode(encoded_error);
	if (!error || *error)
	{
		g_clear_pointer(&view->plan, swift_rename_plan_free);
		if (view->preparing)
			g_clear_pointer(&view->symbol, g_free);
		swift_rename_status(view, "{value}", error ? insight_tr(error) : insight_tr("Could not request Swift rename"));
	}
	else if (view->preparing)
		swift_rename_status(view, view->symbol ? "Preview the Swift rename before applying" :
			"SourceKit-LSP found no renameable Swift symbol", NULL);
	else if (!view->plan || !swift_rename_render(view->plan))
	{
		g_clear_pointer(&view->plan, swift_rename_plan_free);
		swift_rename_status(view, "Could not validate every Swift rename edit", NULL);
	}
	else if (view->plan->edits)
		swift_rename_show(view);
	else
		swift_rename_status(view, "SourceKit-LSP returned no rename edits", NULL);
	g_free(error);
	swift_rename_controls(view);
	if (view->preparing && view->symbol)
	{
		const gchar *arguments = strchr(view->symbol, '(');
		gint length = arguments && arguments > view->symbol ?
			g_utf8_pointer_to_offset(view->symbol, arguments) : -1;
		gtk_widget_grab_focus(view->entry);
		gtk_editable_select_region(GTK_EDITABLE(view->entry), 0, length);
	}
	view->preparing = FALSE;
}

/* EN: Route fields (count columns) to the matching rename dialog and discard stale replies.
 * RU: Передаёт fields (count столбцов) нужному диалогу и отбрасывает устаревшие ответы. */
static void swift_rename_receive(gchar **fields, guint count)
{
	swift_rename_workspace_changed();
	SwiftRenameView *view = swift_rename;
	gint identifier;
	if (!view || !view->pending || count < 3 ||
		!swift_read_number(fields[1], 1, &identifier) || identifier != view->pending)
		return;
	if (count == 7 && view->preparing && g_str_equal(fields[0], "rename-prepared"))
		swift_rename_prepared(view, fields);
	else if (count == 9 && view->plan && g_str_equal(fields[0], "rename-edit"))
	{
		if (!swift_rename_add(view->plan, fields))
			g_clear_pointer(&view->plan, swift_rename_plan_free);
	}
	else if (count == 3 && g_str_equal(fields[0], "rename-done"))
		swift_rename_done(view, fields[2]);
}
