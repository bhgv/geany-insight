/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Construct a native modeless rename review with explicit scope, complete occurrence list and read-only source previews.
 * RU: Создаёт нативное немодальное окно с явной областью, полным списком вхождений и неизменяемым предпросмотром исходников. */

/* EN: Add a named translated button to box and connect callback with view; returns the borrowed widget.
 * RU: Добавляет именованную переведённую кнопку в box и связывает callback с view; возвращает заимствованный виджет. */
static GtkWidget *rename_button(GtkWidget *box, const gchar *name, const gchar *label, GCallback callback, RenameView *view)
{
    GtkWidget *button = gtk_button_new_with_label(insight_tr(label));
    gtk_widget_set_name(button, name);
    gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
    g_signal_connect(button, "clicked", callback, view);
    return button;
}

/* EN: Create view's complete occurrence table and colored source panels inside box without touching source editor widgets.
 * RU: Создаёт полную таблицу вхождений view и подсвеченные панели внутри box, не меняя виджеты исходных редакторов. */
static void rename_review_widgets(RenameView *view, GtkWidget *box)
{
    view->model = gtk_list_store_new(RENAME_COLUMNS, G_TYPE_STRING, G_TYPE_UINT, G_TYPE_UINT, G_TYPE_UINT, G_TYPE_UINT);
    view->hits = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view->model));
    g_object_unref(view->model);
    gtk_widget_set_name(view->hits, "insight-rename-hits");
    const gchar *labels[] = {"File", "Line", "Column"};
    for (guint n = 0; n < G_N_ELEMENTS(labels); n++)
    {
        GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
        GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(insight_tr(labels[n]), renderer, "text", n, NULL);
        gtk_tree_view_column_set_resizable(column, TRUE);
        gtk_tree_view_append_column(GTK_TREE_VIEW(view->hits), column);
    }
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_size_request(scroll, 100, 120);
    gtk_container_add(GTK_CONTAINER(scroll), view->hits);
    GtkWidget *vertical = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    gtk_box_pack_start(GTK_BOX(box), vertical, TRUE, TRUE, 0);
    gtk_paned_pack1(GTK_PANED(vertical), scroll, FALSE, FALSE);
    GtkWidget *panes = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_pack2(GTK_PANED(vertical), panes, TRUE, FALSE);
    for (guint side = 0; side < 2; side++)
    {
        GtkWidget *column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
        gtk_box_pack_start(GTK_BOX(column), gtk_label_new(insight_tr(side ? "After — read only" : "Before — read only")), FALSE, FALSE, 0);
        view->code[side] = SCINTILLA(scintilla_new());
        gtk_widget_set_name(GTK_WIDGET(view->code[side]), side ? "insight-rename-after" : "insight-rename-before");
        SEND(view->code[side], SCI_SETCODEPAGE, SC_CP_UTF8, 0);
        sci_set_symbol_margin(view->code[side], FALSE);
        SEND(view->code[side], SCI_SETMARGINWIDTHN, 2, 0);
        gtk_widget_set_size_request(GTK_WIDGET(view->code[side]), 100, 160);
        gtk_box_pack_start(GTK_BOX(column), GTK_WIDGET(view->code[side]), TRUE, TRUE, 0);
        if (side)
            gtk_paned_pack2(GTK_PANED(panes), column, TRUE, FALSE);
        else
            gtk_paned_pack1(GTK_PANED(panes), column, TRUE, FALSE);
        rename_code(view, side, "", NULL);
    }
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->hits)), "changed", G_CALLBACK(rename_choose), view);
}

/* EN: Open a review for the current named C/C++ caret; widget/data are unused, unsupported origins show a native status message.
 * RU: Открывает предпросмотр для текущего именованного C/C++-исходника; widget/data не используются, неподдержанный вход сообщает статус. */
static void rename_open(GtkWidget *widget, gpointer data)
{
    (void)widget;
    (void)data;
    GeanyDocument *doc = document_get_current();
    if (!DOC_VALID(doc) || !doc->file_name || !rename_eligible(doc->file_name))
    {
        ui_set_statusbar(TRUE, "%s", insight_tr("Open a named C/C++ source file first."));
        return;
    }
    GError *error = NULL;
    gchar *text = rename_document_text(doc, &error);
    if (!text)
    {
        ui_set_statusbar(TRUE, "%s", error->message);
        g_clear_error(&error);
        return;
    }
    RenameView *view = g_new0(RenameView, 1);
    view->origin = g_strdup(doc->file_name);
    view->origin_text = text;
    view->origin_id = doc->id;
    view->offset = SEND(doc->editor->sci, SCI_GETCURRENTPOS, 0, 0);
    view->project_file = g_strdup(app->project ? app->project->file_name : NULL);
    view->dirty = TRUE;
    view->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(view->window), insight_tr("Rename C/C++ Symbol"));
    gtk_widget_set_name(view->window, "insight-rename-window");
    gtk_window_set_transient_for(GTK_WINDOW(view->window), GTK_WINDOW(main_widgets.window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(view->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(view->window), 1000, 650);
    g_object_set_data_full(G_OBJECT(view->window), RENAME_STATE, view, rename_view_free);
    g_signal_connect(view->window, "destroy", G_CALLBACK(rename_destroyed), NULL);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 8);
    gtk_container_add(GTK_CONTAINER(view->window), box);
    insight_panel_help_attach(box, "semantic-rename.md");
    gchar *scope = g_strdup_printf("%s: %s", insight_tr("Scope"),
        app->project ? app->project->name : insight_tr("Named open C/C++ files"));
    GtkWidget *label = gtk_label_new(scope);
    g_free(scope);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
    label = gtk_label_new(view->origin);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), gtk_label_new(insight_tr("New identifier")), FALSE, FALSE, 0);
    view->name = gtk_entry_new();
    gtk_widget_set_name(view->name, "insight-rename-name");
    gtk_entry_set_max_length(GTK_ENTRY(view->name), 1024);
    gtk_box_pack_start(GTK_BOX(bar), view->name, TRUE, TRUE, 0);
    view->preview = rename_button(bar, "insight-rename-preview", "Preview", G_CALLBACK(rename_preview), view);
    view->stop = rename_button(bar, "insight-rename-stop", "Stop", G_CALLBACK(rename_stop), view);
    view->apply = rename_button(bar, "insight-rename-apply", "Apply complete rename", G_CALLBACK(rename_apply), view);
    rename_review_widgets(view, box);
    view->status = gtk_label_new("");
    gtk_widget_set_name(view->status, "insight-rename-status");
    gtk_label_set_xalign(GTK_LABEL(view->status), 0);
    gtk_label_set_line_wrap(GTK_LABEL(view->status), TRUE);
    gtk_label_set_selectable(GTK_LABEL(view->status), TRUE);
    gtk_box_pack_start(GTK_BOX(box), view->status, FALSE, FALSE, 0);
    g_signal_connect(view->name, "changed", G_CALLBACK(rename_changed), view);
    rename_status(view, "Choose a fresh identifier, then Preview the complete rename.");
    rename_controls(view);
    gtk_widget_show_all(view->window);
    gtk_widget_grab_focus(view->name);
}
