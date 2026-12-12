/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Present ancestry/friend branches and method-chain tables with immutable colored previews and guarded source navigation.
 * RU: Показывает ветки предков/друзей и таблицы цепочек методов с неизменяемым подсвеченным просмотром и защищёнными переходами. */

/* EN: Render row's captured source in view without opening or editing documents; NULL clears the preview.
 * RU: Показывает захваченный исходник row в view без открытия и изменения документов; NULL очищает просмотр. */
static void class_preview(ClassView *view, InsightClassRow *row)
{
    const gchar *text = row && row->path && view->report ? g_hash_table_lookup(view->report->sources, row->path) : "";
    highlighting_set_styles(view->preview, filetypes[view->python ? GEANY_FILETYPES_PYTHON : GEANY_FILETYPES_CPP]);
    SEND(view->preview, SCI_SETREADONLY, FALSE, 0);
    SEND(view->preview, SCI_SETUNDOCOLLECTION, FALSE, 0);
    sci_set_text(view->preview, text ? text : "");
    SEND(view->preview, SCI_EMPTYUNDOBUFFER, 0, 0);
    SEND(view->preview, SCI_SETSAVEPOINT, 0, 0);
    SEND(view->preview, SCI_SETREADONLY, TRUE, 0);
    sci_set_line_numbers(view->preview, TRUE);
    SEND(view->preview, SCI_SETMARGINWIDTHN, 0, 0);
    SEND(view->preview, SCI_SETMARGINWIDTHN, 1, MAX(40, SEND(view->preview, SCI_GETMARGINWIDTHN, 1, 0)));
    SEND(view->preview, SCI_COLOURISE, 0, -1);
    if (row && text)
    {
        SEND(view->preview, SCI_SETSEL, row->begin, row->end);
        SEND(view->preview, SCI_SCROLLCARET, 0, 0);
    }
    const gchar *note = row && row->definition_note ? insight_tr(row->definition_note) : NULL;
    gchar *label = row ? g_strdup_printf("%s • %s:%u%s%s%s%s", row->owner ? row->owner : "",
        row->path ? row->path : "", row->line, row->detail ? " • " : "", row->detail ? insight_tr(row->detail) : "",
        note ? " • " : "", note ? note : "") : g_strdup("");
    gtk_label_set_text(GTK_LABEL(view->preview_label), label);
    g_free(label);
}

/* EN: Select row from the active page's selection for view and update its captured preview; rebuilding and inactive tables cannot redirect navigation.
 * RU: Выбирает строку selection активной вкладки view и обновляет снимок; перестроение и скрытые таблицы не перенаправляют навигацию. */
static void class_selected(GtkTreeSelection *selection, gpointer data)
{
    ClassView *view = data;
    if (view->setting)
        return;
    gint page = gtk_notebook_get_current_page(GTK_NOTEBOOK(view->tabs));
    if (page < 0 || (guint)page >= G_N_ELEMENTS(view->tables) ||
        gtk_tree_selection_get_tree_view(selection) != GTK_TREE_VIEW(view->tables[page]))
        return;
    GtkTreeModel *model = NULL;
    GtkTreeIter iter;
    view->selected = NULL;
    if (gtk_tree_selection_get_selected(selection, &model, &iter))
        gtk_tree_model_get(model, &iter, CLASS_ROW, &view->selected, -1);
    class_preview(view, view->selected);
    class_controls(view);
}

/* EN: Restore the active table's selection after notebook changes to page/number; inactive tabs never keep the source actions pointed elsewhere.
 * RU: Восстанавливает выбор активной таблицы после смены notebook на page/number; действия исходника не остаются направлены на другую вкладку. */
static void class_page_changed(GtkNotebook *notebook, GtkWidget *page, guint number, gpointer data)
{
    (void)notebook;
    (void)page;
    ClassView *view = data;
    if (number < G_N_ELEMENTS(view->tables))
        class_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->tables[number])), view);
}

/* EN: Set iter's translated display columns from borrowed report row in store, which may be a tree or list model.
 * RU: Заполняет переведённые столбцы iter заимствованной строкой row отчёта в древовидной либо списочной store. */
static void class_store_row(gpointer store, GtkTreeIter *iter, InsightClassRow *row)
{
    gchar *location = row->path ? g_strdup_printf("%s:%u:%u", row->path, row->line, row->column) : g_strdup("");
    if (GTK_IS_TREE_STORE(store))
        gtk_tree_store_set(store, iter, CLASS_NAME, row->name, CLASS_OWNER, row->owner, CLASS_SIGNATURE, row->signature,
            CLASS_STATUS, insight_tr(row->state), CLASS_LOCATION, location, CLASS_ROW, row, -1);
    else
        gtk_list_store_set(store, iter, CLASS_NAME, row->name, CLASS_OWNER, row->owner, CLASS_SIGNATURE, row->signature,
            CLASS_STATUS, insight_tr(row->state), CLASS_LOCATION, location, CLASS_ROW, row, -1);
    g_free(location);
}

/* EN: Rebuild view's ancestry from report, optionally adding explicitly labelled friend edges under their granting classes.
 * RU: Перестраивает предков view из report, необязательно добавляя явно обозначенные рёбра дружбы под выдающими классами. */
static void class_tree(ClassView *view)
{
    view->setting = TRUE;
    view->selected = NULL;
    gtk_tree_store_clear(view->tree);
    if (view->report)
    {
        GArray *parents = g_array_sized_new(FALSE, FALSE, sizeof(GtkTreeIter), view->report->bases->len);
        for (guint n = 0; n < view->report->bases->len; n++)
        {
            InsightClassRow *row = g_ptr_array_index(view->report->bases, n);
            GtkTreeIter iter;
            GtkTreeIter *parent = row->parent >= 0 && (guint)row->parent < parents->len ?
                &g_array_index(parents, GtkTreeIter, row->parent) : NULL;
            gtk_tree_store_append(view->tree, &iter, parent);
            class_store_row(view->tree, &iter, row);
            g_array_append_val(parents, iter);
            for (guint f = 0; gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(view->friends)) && f < view->report->friends->len; f++)
            {
                InsightClassRow *friend_row = g_ptr_array_index(view->report->friends, f);
                if (strcmp(friend_row->owner, row->name))
                    continue;
                GtkTreeIter child;
                gtk_tree_store_append(view->tree, &child, &iter);
                class_store_row(view->tree, &child, friend_row);
            }
        }
        g_array_unref(parents);
    }
    view->setting = FALSE;
    GtkTreePath *first = gtk_tree_path_new_first();
    gtk_tree_view_set_cursor(GTK_TREE_VIEW(view->tables[0]), first, NULL, FALSE);
    gtk_tree_view_expand_row(GTK_TREE_VIEW(view->tables[0]), first, FALSE);
    gtk_tree_path_free(first);
    class_controls(view);
}

/* EN: Publish report categories in view after old models are cleared and select the requested page; no source document is opened.
 * RU: Публикует категории отчёта в view после очистки старых моделей и выбирает нужную вкладку; исходные документы не открываются. */
static void class_populate(ClassView *view)
{
    GPtrArray *rows[] = {view->report->methods, view->report->chains, view->report->friends, view->report->order,
        view->report->data_members};
    for (guint n = 0; n < G_N_ELEMENTS(rows); n++)
        for (guint r = 0; view->lists[n] && r < rows[n]->len; r++)
        {
            GtkTreeIter iter;
            gtk_list_store_append(view->lists[n], &iter);
            class_store_row(view->lists[n], &iter, g_ptr_array_index(rows[n], r));
        }
    gtk_notebook_set_current_page(GTK_NOTEBOOK(view->tabs), 0);
    class_tree(view);
    if (view->initial_page != INSIGHT_CLASS_ANCESTRY)
    {
        gtk_notebook_set_current_page(GTK_NOTEBOOK(view->tabs), view->initial_page);
        view->initial_page = INSIGHT_CLASS_ANCESTRY;
    }
    gchar *message = g_strdup_printf("%s • %s • %s\n%s", view->report->name, view->report->language,
        insight_tr(view->report->partial ? "Partial inspection — see row states" : "Captured declaration analysis"),
        insight_tr(view->report->notice ? view->report->notice : ""));
    class_status(view, message);
    g_free(message);
}

/* EN: Keep matching rows and matching descendants visible for view's Unicode substring filter; ancestry roots retain context.
 * RU: Сохраняет строки и потомков, подходящих Unicode-фильтру view; корни предков сохраняют контекст. */
static gboolean class_visible(GtkTreeModel *model, GtkTreeIter *iter, gpointer data)
{
    ClassView *view = data;
    const gchar *query = view->filter ? gtk_entry_get_text(GTK_ENTRY(view->filter)) : "";
    if (!*query)
        return TRUE;
    GtkTreeIter parent;
    if (GTK_IS_TREE_STORE(model) && !gtk_tree_model_iter_parent(model, &parent, iter))
        return TRUE;
    gchar *needle = g_utf8_casefold(query, -1);
    gboolean matched = FALSE;
    for (guint n = 0; n < 5 && !matched; n++)
    {
        gchar *text = NULL;
        gtk_tree_model_get(model, iter, n, &text, -1);
        gchar *folded = g_utf8_casefold(text ? text : "", -1);
        matched = strstr(folded, needle) != NULL;
        g_free(folded);
        g_free(text);
    }
    g_free(needle);
    GtkTreeIter child;
    for (gboolean more = gtk_tree_model_iter_children(model, &child, iter); more && !matched; more = gtk_tree_model_iter_next(model, &child))
        matched = class_visible(model, &child, view);
    return matched;
}

/* EN: Refilter existing tables on editable changes without reanalyzing code or changing report source snapshots; editable is unused.
 * RU: Фильтрует готовые таблицы при изменении editable без нового анализа и изменения снимков отчёта; editable не используется. */
static void class_filter_changed(GtkEditable *editable, gpointer data)
{
    (void)editable;
    ClassView *view = data;
    for (guint n = 0; n < G_N_ELEMENTS(view->tables); n++)
        if (view->tables[n])
            gtk_tree_model_filter_refilter(GTK_TREE_MODEL_FILTER(gtk_tree_view_get_model(GTK_TREE_VIEW(view->tables[n]))));
}

/* EN: Open view's selected source after checking all inputs/dependencies; widget is unused and failure preserves the active editor.
 * RU: Открывает выбранный исходник view после проверки всех входов/зависимостей; widget не используется, ошибка сохраняет активный редактор. */
static void class_open_source(GtkWidget *widget, gpointer data)
{
    (void)widget;
    ClassView *view = data;
    if (!view->selected || !view->selected->path || view->dirty || view->busy)
        return;
    if (view->selected->project_definition && !insight_workbench_path_in_project(view->selected->path))
    {
        class_status(view, "The definition is outside the current project scope. Refresh the inspector.");
        return;
    }
    GError *error = NULL;
    if (!class_scope_fresh(view, &error) || !insight_class_report_fresh(view->report, &error) || !class_sources_fresh(view->inputs, &error) ||
        !class_sources_fresh(view->report->sources, &error))
    {
        class_status(view, error->message);
        g_clear_error(&error);
        return;
    }
    GtkWidget *retained_window = g_object_ref(view->window);
    guint line = view->selected->line;
    gsize begin = view->selected->begin, end = view->selected->end;
    gchar *native = g_filename_from_utf8(view->selected->path, -1, NULL, NULL, &error);
    GeanyDocument *previous = document_get_current();
    GeanyDocument *target = native ? document_open_file(native, FALSE, NULL, NULL) : NULL;
    g_free(native);
    if (DOC_VALID(target))
    {
        navqueue_goto_line(previous, target, line);
        SEND(target->editor->sci, SCI_SETSEL, begin, end);
        SEND(target->editor->sci, SCI_SCROLLCARET, 0, 0);
    }
    else
        class_status(view, error ? error->message : "Cannot open the captured class source");
    g_clear_error(&error);
    g_object_unref(retained_window);
}

/* EN: Open the activated row in tree/path/column using view's guarded source action.
 * RU: Открывает активированную строку tree/path/column защищённым действием view. */
static void class_activated(GtkTreeView *tree, GtkTreePath *path, GtkTreeViewColumn *column, gpointer data)
{
    (void)column;
    gtk_tree_view_set_cursor(tree, path, NULL, FALSE);
    class_open_source(NULL, data);
}

/* EN: Inspect view's selected ancestor/friend class as a new query in the same captured origin; widget is unused.
 * RU: Исследует выбранный класс-предок/друг view как новый запрос того же исходного файла; widget не используется. */
static void class_drill(GtkWidget *widget, gpointer data)
{
    (void)widget;
    ClassView *view = data;
    if (!view->selected)
        return;
    gchar *name = g_strdup(view->selected->name);
    gtk_entry_set_text(GTK_ENTRY(view->query), name);
    g_free(name);
    class_inspect(NULL, view);
}

/* EN: Hand off view's inspected class to the project descendants graph. widget is unused.
 * RU: Передаёт исследованный класс view графу потомков проекта. widget не используется. */
static void class_descendants(G_GNUC_UNUSED GtkWidget *widget, gpointer data)
{
    ClassView *view = data;
    if (!view->report || view->dirty || view->busy || view->retry_source)
        return;

    GError *error = NULL;
    if (!class_scope_fresh(view, &error) || !insight_class_report_fresh(view->report, &error) ||
        !class_sources_fresh(view->inputs, &error) || !class_sources_fresh(view->report->sources, &error))
    {
        class_status(view, error->message);
        g_clear_error(&error);
        return;
    }
    GeanyDocument *origin = document_find_by_id(view->origin_id);
    if (!DOC_VALID(origin) || g_strcmp0(origin->file_name, view->origin) ||
        !insight_workbench_descendants_graph(view->report->name, origin))
    {
        class_status(view, "Open the inspected source in a project to view its descendants.");
        return;
    }
    gtk_widget_destroy(view->window);
}

/* EN: Rebuild view's friendship display and restore the active table's selection; button is unused and compiler analysis is reused unchanged.
 * RU: Перестраивает дружбу view и восстанавливает выбор активной таблицы; button не используется, анализ компилятора переиспользуется без изменений. */
static void class_friends_toggle(GtkToggleButton *button, gpointer data)
{
    (void)button;
    ClassView *view = data;
    class_tree(view);
    gint page = gtk_notebook_get_current_page(GTK_NOTEBOOK(view->tabs));
    if (page >= 0)
        class_page_changed(GTK_NOTEBOOK(view->tabs), NULL, page, view);
}
