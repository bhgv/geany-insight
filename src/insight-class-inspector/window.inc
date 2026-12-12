/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Construct the class-inspection window with ancestry/friends, method provenance, override chains, MRO and source preview.
 * RU: Создаёт окно инспектора классов с предками/друзьями, происхождением методов, цепочками override, MRO и просмотром исходника. */

/* EN: Add translated named button to box and connect callback with view; returns the borrowed widget.
 * RU: Добавляет переведённую именованную кнопку в box и связывает callback с view; возвращает заимствованный виджет. */
static GtkWidget *class_button(GtkWidget *box, const gchar *name, const gchar *label, GCallback callback, ClassView *view)
{
    GtkWidget *button = gtk_button_new_with_label(insight_tr(label));
    gtk_widget_set_name(button, name);
    gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
    g_signal_connect(button, "clicked", callback, view);
    return button;
}

/* EN: Build view's inspection tables in notebook, retaining base-tree structure and exact report-row navigation pointers.
 * RU: Создаёт таблицы view в notebook, сохраняя дерево баз и указатели точной навигации по строкам отчёта. */
static void class_tables(ClassView *view, GtkWidget *notebook)
{
    const gchar *pages[] = {"Ancestry / friends", "Methods / origins", "Override / lookup chains",
        "Friend grants", "Python MRO", "Data members / origins"};
    const gchar *names[] = {"insight-class-inspector-bases", "insight-class-inspector-methods", "insight-class-inspector-chains",
        "insight-class-inspector-friends", "insight-class-inspector-mro", "insight-class-inspector-data"};
    const gchar *columns[] = {"Symbol", "Declared in / granting class", "Signature / base edge", "State", "Source"};
    const gchar *data_columns[] = {"Symbol", "Declaring class", "Type / access", "State", "Source"};
    for (guint n = 0; n < (view->python ? INSIGHT_CLASS_DATA : CLASS_PAGE_COUNT); n++)
    {
        GtkTreeModel *model = NULL;
        if (!n)
        {
            view->tree = gtk_tree_store_new(CLASS_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_POINTER);
            model = GTK_TREE_MODEL(view->tree);
        }
        else
        {
            view->lists[n - 1] = gtk_list_store_new(CLASS_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_POINTER);
            model = GTK_TREE_MODEL(view->lists[n - 1]);
        }
        insight_ai_search_add_model(view->filter, model,
            (const gint[]){CLASS_NAME, CLASS_OWNER, CLASS_SIGNATURE, CLASS_STATUS, CLASS_LOCATION}, 5, "Symbol | Owner | Signature or type | State | Source");
        GtkTreeModel *filter = gtk_tree_model_filter_new(model, NULL);
        gtk_tree_model_filter_set_visible_func(GTK_TREE_MODEL_FILTER(filter), class_visible, view, NULL);
        view->tables[n] = gtk_tree_view_new_with_model(filter);
        g_object_unref(filter);
        g_object_unref(model);
        gtk_widget_set_name(view->tables[n], names[n]);
        for (guint c = 0; c < 5; c++)
        {
            GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
            g_object_set(renderer, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
            const gchar *title = n == INSIGHT_CLASS_DATA ? data_columns[c] : columns[c];
            GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(insight_tr(title), renderer, "text", c, NULL);
            gtk_tree_view_column_set_resizable(column, TRUE);
            gtk_tree_view_column_set_sizing(column, GTK_TREE_VIEW_COLUMN_FIXED);
            gtk_tree_view_column_set_fixed_width(column, c == 4 ? 240 : c == 2 ? 200 : 170);
            gtk_tree_view_append_column(GTK_TREE_VIEW(view->tables[n]), column);
        }
        gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(view->tables[n]), CLASS_LOCATION);
        g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->tables[n])), "changed", G_CALLBACK(class_selected), view);
        g_signal_connect(view->tables[n], "row-activated", G_CALLBACK(class_activated), view);
        GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
        gtk_container_add(GTK_CONTAINER(scroll), view->tables[n]);
        gtk_notebook_append_page(GTK_NOTEBOOK(notebook), scroll, gtk_label_new(insight_tr(pages[n])));
    }
}

/* EN: Inspect query from doc with native ancestry, friendship and member provenance.
 * page selects the initial tab and member_filter seeds its filter. A NULL query opens interactive entry.
 * RU: Исследует query в doc с нативными данными о наследовании, друзьях и членах класса.
 * page выбирает начальную вкладку, member_filter заполняет фильтр. NULL в query открывает ручной ввод. */
void insight_class_inspector_query(GeanyDocument *doc, const gchar *query, InsightClassPage page,
    const gchar *member_filter)
{
    gboolean python = DOC_VALID(doc) && doc->file_name && class_python_path(doc->file_name);
    const gchar *dot = DOC_VALID(doc) && doc->file_name ? strrchr(doc->file_name, '.') : NULL;
    gboolean cpp = DOC_VALID(doc) && doc->file_name && (insight_clang_source(doc->file_name) ||
        (dot && !g_ascii_strcasecmp(dot, ".inc") && (doc->file_type->id == GEANY_FILETYPES_CPP ||
            !g_strcmp0(insight_workbench_include_language(doc->file_name), "C++"))));
    if (!python && !cpp)
    {
        ui_set_statusbar(TRUE, "%s", insight_tr("Open a named C++ or Python source file first."));
        return;
    }
    ClassView *view = g_new0(ClassView, 1);
    view->origin = g_strdup(doc->file_name);
    view->origin_id = doc->id;
    view->caret = SEND(doc->editor->sci, SCI_GETCURRENTPOS, 0, 0);
    view->project = g_strdup(app->project ? app->project->file_name : NULL);
    view->python = python;
    view->initial_page = python && page == INSIGHT_CLASS_DATA ? INSIGHT_CLASS_ANCESTRY : page;
    view->dirty = TRUE;
    view->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(view->window, "insight-class-inspector-window");
    gtk_window_set_title(GTK_WINDOW(view->window), insight_tr("Class Inspector — C++ / Python"));
    gtk_window_set_transient_for(GTK_WINDOW(view->window), GTK_WINDOW(main_widgets.window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(view->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(view->window), 1150, 720);
    g_object_set_data_full(G_OBJECT(view->window), CLASS_STATE, view, class_view_free);
    g_signal_connect(view->window, "destroy", G_CALLBACK(class_destroyed), NULL);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 8);
    gtk_container_add(GTK_CONTAINER(view->window), box);
    insight_panel_help_attach(box, "class-inspector.md");
    GtkWidget *scope = gtk_label_new(insight_tr(python ? "Python: captured project / named open files; static C3; no project execution" :
        "C++: current translation unit and included headers; named open buffers override disk"));
    gtk_label_set_line_wrap(GTK_LABEL(scope), TRUE);
    gtk_label_set_xalign(GTK_LABEL(scope), 0);
    gtk_box_pack_start(GTK_BOX(box), scope, FALSE, FALSE, 0);
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    view->query = gtk_entry_new();
    gtk_widget_set_name(view->query, "insight-class-inspector-query");
    gtk_entry_set_placeholder_text(GTK_ENTRY(view->query), insight_tr("Class name; empty means enclosing class at the captured caret"));
    gtk_box_pack_start(GTK_BOX(bar), view->query, TRUE, TRUE, 0);
    view->inspect = class_button(bar, "insight-class-inspector-inspect", "Inspect / Refresh", G_CALLBACK(class_inspect), view);
    view->stop = class_button(bar, "insight-class-inspector-stop", "Stop", G_CALLBACK(class_stop), view);
    view->friends = gtk_check_button_new_with_label(insight_tr("Show friend edges"));
    gtk_widget_set_name(view->friends, "insight-class-inspector-show-friends");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(view->friends), TRUE);
    gtk_widget_set_sensitive(view->friends, !python);
    gtk_box_pack_start(GTK_BOX(bar), view->friends, FALSE, FALSE, 0);
    view->filter = gtk_search_entry_new();
    gtk_widget_set_name(view->filter, "insight-class-inspector-filter");
    gtk_entry_set_placeholder_text(GTK_ENTRY(view->filter), insight_tr("Filter names, classes, types and source locations"));
    gtk_box_pack_start(GTK_BOX(box), view->filter, FALSE, FALSE, 0);
    GtkWidget *panes = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    gtk_box_pack_start(GTK_BOX(box), panes, TRUE, TRUE, 0);
    GtkWidget *notebook = gtk_notebook_new();
    view->tabs = notebook;
    gtk_widget_set_name(notebook, "insight-class-inspector-tabs");
    gtk_widget_set_size_request(notebook, 100, 220);
    class_tables(view, notebook);
    g_signal_connect_after(notebook, "switch-page", G_CALLBACK(class_page_changed), view);
    gtk_paned_pack1(GTK_PANED(panes), notebook, TRUE, FALSE);
    GtkWidget *preview_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    view->preview_label = gtk_label_new("");
    gtk_widget_set_name(view->preview_label, "insight-class-inspector-preview-location");
    gtk_label_set_ellipsize(GTK_LABEL(view->preview_label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_box_pack_start(GTK_BOX(preview_box), view->preview_label, FALSE, FALSE, 0);
    view->preview = SCINTILLA(scintilla_new());
    gtk_widget_set_name(GTK_WIDGET(view->preview), "insight-class-inspector-source");
    SEND(view->preview, SCI_SETCODEPAGE, SC_CP_UTF8, 0);
    sci_set_symbol_margin(view->preview, FALSE);
    SEND(view->preview, SCI_SETMARGINWIDTHN, 2, 0);
    gtk_widget_set_size_request(GTK_WIDGET(view->preview), 100, 160);
    gtk_box_pack_start(GTK_BOX(preview_box), GTK_WIDGET(view->preview), TRUE, TRUE, 0);
    gtk_paned_pack2(GTK_PANED(panes), preview_box, TRUE, FALSE);
    bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    view->open = class_button(bar, "insight-class-inspector-open", "Open declaration / definition", G_CALLBACK(class_open_source), view);
    view->drill = class_button(bar, "insight-class-inspector-drill", "Inspect selected class", G_CALLBACK(class_drill), view);
    if (!python)
        view->descendants = class_button(bar, "insight-class-inspector-descendants", "Open descendants graph",
            G_CALLBACK(class_descendants), view);
    view->status = gtk_label_new("");
    gtk_widget_set_name(view->status, "insight-class-inspector-status");
    gtk_label_set_xalign(GTK_LABEL(view->status), 0);
    gtk_label_set_line_wrap(GTK_LABEL(view->status), TRUE);
    gtk_label_set_selectable(GTK_LABEL(view->status), TRUE);
    gtk_box_pack_start(GTK_BOX(box), view->status, FALSE, FALSE, 0);
    g_signal_connect(view->filter, "changed", G_CALLBACK(class_filter_changed), view);
    g_signal_connect(view->query, "changed", G_CALLBACK(class_changed), view);
    g_signal_connect(view->friends, "toggled", G_CALLBACK(class_friends_toggle), view);
    class_status(view, "Enter a class name or leave it empty for the captured caret, then Inspect / Refresh.");
    class_preview(view, NULL);
    class_controls(view);
    gtk_widget_show_all(view->window);
    gtk_widget_grab_focus(view->query);
    if (query && *query)
    {
        gtk_entry_set_text(GTK_ENTRY(view->query), query);
        if (view->initial_page != INSIGHT_CLASS_ANCESTRY && member_filter)
            gtk_entry_set_text(GTK_ENTRY(view->filter), member_filter);
        view->retry_until = g_get_monotonic_time() + 10 * G_TIME_SPAN_SECOND;
        class_inspect(NULL, view);
    }
}

/* EN: Open the inspector for the current editor. widget and data are unused.
 * RU: Открывает инспектор для текущего редактора. widget и data не используются. */
static void class_open(G_GNUC_UNUSED GtkWidget *widget, G_GNUC_UNUSED gpointer data)
{
    insight_class_inspector_query(document_get_current(), NULL, INSIGHT_CLASS_ANCESTRY, NULL);
}
