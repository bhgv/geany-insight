/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Render immutable complete rename occurrences with numbered syntax-colored before/after source panes.
 * RU: Показывает неизменяемый полный список переименований и нумерованные подсвеченные панели исходника до/после. */

/* EN: Render text/path into view's read-only preview side, preserving source editors and clipboard/Undo state.
 * RU: Показывает text/path в неизменяемой панели side окна view, сохраняя редакторы исходников и буфер обмена/Undo. */
static void rename_code(RenameView *view, guint side, const gchar *text, InsightRenameFile *file)
{
    ScintillaObject *sci = view->code[side];
    GeanyFiletype *type = filetypes_detect_from_extension(file ? file->path : "");
    if (file && file->include_language)
        type = filetypes[!strcmp(file->include_language, "c++") ? GEANY_FILETYPES_CPP : GEANY_FILETYPES_C];
    highlighting_set_styles(sci, type ? type : filetypes[GEANY_FILETYPES_NONE]);
    SEND(sci, SCI_SETREADONLY, FALSE, 0);
    SEND(sci, SCI_SETUNDOCOLLECTION, FALSE, 0);
    sci_set_text(sci, text ? text : "");
    SEND(sci, SCI_EMPTYUNDOBUFFER, 0, 0);
    SEND(sci, SCI_SETSAVEPOINT, 0, 0);
    SEND(sci, SCI_SETREADONLY, TRUE, 0);
    sci_set_line_numbers(sci, TRUE);
    SEND(sci, SCI_SETMARGINWIDTHN, 0, 0);
    SEND(sci, SCI_SETMARGINWIDTHN, 1, MAX(40, SEND(sci, SCI_GETMARGINWIDTHN, 1, 0)));
    SEND(sci, SCI_COLOURISE, 0, -1);
}

/* EN: Show selection's exact occurrence in both panes of view; empty or obsolete selection changes nothing.
 * RU: Показывает точное вхождение selection в обеих панелях view; пустое/устаревшее выделение ничего не меняет. */
static void rename_choose(GtkTreeSelection *selection, gpointer data)
{
    RenameView *view = data;
    GtkTreeModel *model = NULL;
    GtkTreeIter iter;
    if (!view->batch || !gtk_tree_selection_get_selected(selection, &model, &iter))
        return;
    guint f = 0, h = 0;
    gtk_tree_model_get(model, &iter, RENAME_FILE, &f, RENAME_HIT, &h, -1);
    if (f >= view->batch->files->len)
        return;
    InsightRenameFile *file = g_ptr_array_index(view->batch->files, f);
    if (!file->plan || h >= file->plan->hits->len)
        return;
    InsightReplaceHit *hit = g_ptr_array_index(file->plan->hits, h);
    for (guint side = 0; side < 2; side++)
    {
        rename_code(view, side, side ? file->after : file->before, file);
        gsize begin = side ? hit->after : hit->begin;
        gsize length = strlen(side ? view->batch->new_name : view->batch->old_name);
        SEND(view->code[side], SCI_SETSEL, begin, begin + length);
        SEND(view->code[side], SCI_SCROLLCARET, 0, 0);
    }
}

/* EN: Populate view's immutable complete occurrence table and select its first row after successful analysis.
 * RU: Заполняет неизменяемую полную таблицу вхождений view и выбирает первую строку после успешного анализа. */
static void rename_populate(RenameView *view)
{
    gtk_list_store_clear(view->model);
    for (guint f = 0; f < view->batch->files->len; f++)
    {
        InsightRenameFile *file = g_ptr_array_index(view->batch->files, f);
        for (guint h = 0; file->plan && h < file->plan->hits->len; h++)
        {
            InsightReplaceHit *hit = g_ptr_array_index(file->plan->hits, h);
            GtkTreeIter iter;
            gtk_list_store_append(view->model, &iter);
            gtk_list_store_set(view->model, &iter, RENAME_PATH, file->path, RENAME_LINE, hit->line,
                RENAME_COLUMN, hit->column, RENAME_FILE, f, RENAME_HIT, h, -1);
        }
    }
    GtkTreePath *first = gtk_tree_path_new_first();
    gtk_tree_view_set_cursor(GTK_TREE_VIEW(view->hits), first, NULL, FALSE);
    gtk_tree_path_free(first);
    gchar *message = insight_i18n_printf("Rename %s → %s: %u tokens in %u files. Apply changes buffers; use Undo per file.",
        view->batch->old_name, view->batch->new_name, view->batch->hits, view->batch->affected);
    rename_status(view, message);
    g_free(message);
}
