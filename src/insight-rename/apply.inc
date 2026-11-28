/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Preflight every source/dependency before opening targets, then apply guarded buffer-only edits with one Undo per file.
 * RU: Проверяет все исходники/зависимости до открытия целей, затем выполняет защищённые правки только буферов с одним Undo на файл. */

/* EN: Compare file's complete captured text/identity with its current buffer or disk; target also requires writable editor state.
 * RU: Сравнивает полный захваченный текст/идентичность file с буфером либо диском; target требует доступности записи в редакторе. */
static gboolean rename_source_fresh(InsightRenameFile *file, gboolean target, GError **error)
{
    GeanyDocument *doc = document_find_by_filename(file->path);
    if ((file->id && (!DOC_VALID(doc) || doc->id != file->id)) ||
        (target && DOC_VALID(doc) && (doc->readonly || SEND(doc->editor->sci, SCI_GETREADONLY, 0, 0))))
        goto changed;
    gchar *text = NULL;
    if (DOC_VALID(doc))
        text = rename_document_text(doc, error);
    else
    {
        gchar *native = g_filename_from_utf8(file->path, -1, NULL, NULL, error);
        if (!native)
            return FALSE;
        text = insight_replace_read(native, NULL, error);
        g_free(native);
    }
    if (!text)
        return FALSE;
    gboolean same = !strcmp(text, file->before);
    g_free(text);
    if (same)
        return TRUE;
changed:
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Rename source changed, closed or became read-only. Preview again.");
    return FALSE;
}

/* EN: Reject unsaved open dependencies outside batch; their editor overlays were not part of this explicit captured scope.
 * RU: Запрещает несохранённые открытые зависимости вне batch; их буферы не входили в явно захваченную область. */
static gboolean rename_external_buffers_fresh(InsightRenameBatch *batch, GError **error)
{
    GHashTableIter iter;
    gpointer path;
    g_hash_table_iter_init(&iter, batch->dependencies);
    while (g_hash_table_iter_next(&iter, &path, NULL))
    {
        GeanyDocument *doc = document_find_by_filename(path);
        if (!DOC_VALID(doc) || !doc->changed)
            continue;
        gboolean captured = FALSE;
        for (guint n = 0; !captured && n < batch->files->len; n++)
            captured = !strcmp(((InsightRenameFile *)g_ptr_array_index(batch->files, n))->path, path);
        if (!captured)
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG,
                "An open dependency outside the rename scope has unsaved changes. Save it and Preview again.");
            return FALSE;
        }
    }
    return TRUE;
}

/* EN: Preflight the complete view scope, inputs and dependencies, then open and recheck every target before the first edit.
 * RU: Проверяет полную область view, входы и зависимости, затем открывает и проверяет все цели до первой правки. */
static gboolean rename_preflight(RenameView *view, GError **error)
{
    if (!rename_scope_fresh(view, error) || !insight_rename_dependencies_fresh(view->batch, error) ||
        !rename_external_buffers_fresh(view->batch, error))
        return FALSE;
    for (guint n = 0; n < view->batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(view->batch->files, n);
        if (!rename_source_fresh(file, file->plan != NULL, error))
            return FALSE;
    }
    for (guint n = 0; n < view->batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(view->batch->files, n);
        if (!file->plan || DOC_VALID(document_find_by_filename(file->path)))
            continue;
        gchar *native = g_filename_from_utf8(file->path, -1, NULL, NULL, error);
        if (!native)
            return FALSE;
        GeanyDocument *doc = document_open_file(native, FALSE, NULL, NULL);
        g_free(native);
        if (!DOC_VALID(doc))
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Cannot open every required rename target. Nothing changed.");
            return FALSE;
        }
    }
    for (guint n = 0; n < view->batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(view->batch->files, n);
        if (!rename_source_fresh(file, file->plan != NULL, error))
            return FALSE;
        if (file->plan)
            file->id = document_find_by_filename(file->path)->id;
    }
    if (!rename_project_matches(view))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Rename source scope changed. Preview again.");
        return FALSE;
    }
    return insight_rename_dependencies_fresh(view->batch, error) && rename_external_buffers_fresh(view->batch, error);
}

/* EN: Apply view's complete validated plan to editor buffers only; widget is unused, partial callback interference is reported explicitly.
 * RU: Применяет полный проверенный план view только к буферам; widget не используется, вмешательство callback с частичным итогом явно сообщается. */
static void rename_apply(GtkWidget *widget, gpointer data)
{
    (void)widget;
    RenameView *view = data;
    if (view->busy || view->dirty || !view->batch)
        return;
    GtkWidget *retained_window = g_object_ref(view->window);
    GError *error = NULL;
    guint applied = 0;
    if (rename_preflight(view, &error) && !view->closed)
    {
        for (guint n = 0; n < view->batch->files->len; n++)
        {
            InsightRenameFile *file = g_ptr_array_index(view->batch->files, n);
            if (!file->plan)
                continue;
            if (!rename_source_fresh(file, TRUE, &error))
                break;
            GeanyDocument *doc = document_find_by_id(file->id);
            ScintillaObject *sci = doc->editor->sci;
            SEND(sci, SCI_BEGINUNDOACTION, 0, 0);
            SEND(sci, SCI_SETTARGETRANGE, 0, sci_get_length(sci));
            SEND(sci, SCI_REPLACETARGET, strlen(file->after), (sptr_t)file->after);
            SEND(sci, SCI_ENDUNDOACTION, 0, 0);
            applied++;
            if (view->closed)
                break;
        }
    }
    view->dirty = TRUE;
    if (error && !applied)
        rename_status(view, error->message);
    else
    {
        gchar *message = insight_i18n_printf("Renamed in %u of %u buffers. Disk files were not saved. Undo is available in each file.",
            applied, view->batch->affected);
        if (error)
        {
            gchar *partial = g_strconcat(message, "\n", error->message, NULL);
            rename_status(view, partial);
            g_free(partial);
        }
        else
            rename_status(view, message);
        g_free(message);
    }
    g_clear_error(&error);
    rename_controls(view);
    g_object_unref(retained_window);
}
