/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Capture native source scopes and guard all immutable inputs/dependencies before source navigation.
 * RU: Захватывает нативные области исходников и проверяет неизменяемые входы/зависимости перед переходом к коду. */

/* EN: Return one owned NUL-free UTF-8 snapshot of doc up to 1 MiB, or NULL/error without changing its editor state.
 * RU: Возвращает собственный UTF-8 снимок doc без NUL до 1 МиБ либо NULL/error без изменения состояния редактора. */
static gchar *class_document_text(GeanyDocument *doc, GError **error)
{
    sptr_t length = SEND(doc->editor->sci, SCI_GETLENGTH, 0, 0);
    if (length >= 0 && length <= INSIGHT_REPLACE_FILE_LIMIT)
    {
        gchar *text = sci_get_contents(doc->editor->sci, -1);
        if (!memchr(text, 0, length) && g_utf8_validate(text, length, NULL))
            return text;
        g_free(text);
    }
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Open source exceeds 1 MiB or is not NUL-free UTF-8.");
    return NULL;
}

/* EN: Return whether path names a supported captured Python declaration file.
 * RU: Проверяет, обозначает ли path поддержанный файл захватываемых объявлений Python. */
static gboolean class_python_path(const gchar *path)
{
    const gchar *dot = path ? strrchr(path, '.') : NULL;
    return dot && (!g_ascii_strcasecmp(dot, ".py") || !g_ascii_strcasecmp(dot, ".pyw") || !g_ascii_strcasecmp(dot, ".pyi"));
}

/* EN: Add unique path and optional live doc snapshot to job, enforcing total open-source and file-count bounds; errors change no sources.
 * RU: Добавляет уникальный path и необязательный живой снимок doc в job с пределами объёма и файлов; ошибки не меняют исходники. */
static gboolean class_capture_path(ClassJob *job, const gchar *path, GeanyDocument *doc, gsize *bytes, GError **error)
{
    for (guint n = 0; n < job->paths->len; n++)
        if (!strcmp(path, g_ptr_array_index(job->paths, n)))
            return TRUE;
    if (job->paths->len >= 256)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Class inspection supports up to 256 captured sources");
        return FALSE;
    }
    gchar *text = DOC_VALID(doc) ? class_document_text(doc, error) : NULL;
    if (DOC_VALID(doc) && !text)
        return FALSE;
    *bytes += text ? strlen(text) : 0;
    if (*bytes > 16u * 1024u * 1024u)
    {
        g_free(text);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Class inspection source snapshots exceed 16 MiB");
        return FALSE;
    }
    g_ptr_array_add(job->paths, g_strdup(path));
    if (text)
        g_hash_table_insert(job->inputs, g_strdup(path), text);
    return TRUE;
}

/* EN: Capture view's current origin/project and class query into job; Python requires a complete stable named source scope.
 * RU: Захватывает текущий исходник/проект view и имя класса в job; Python требует полной стабильной именованной области. */
static gboolean class_capture(ClassView *view, ClassJob *job, GError **error)
{
    GeanyDocument *origin = document_find_by_id(view->origin_id);
    if (!DOC_VALID(origin) || g_strcmp0(origin->file_name, view->origin) ||
        g_strcmp0(view->project, app->project ? app->project->file_name : NULL))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Class inspection source or project changed. Reopen the inspector.");
        return FALSE;
    }
    job->origin = g_strdup(view->origin);
    job->query = g_strdup(gtk_entry_get_text(GTK_ENTRY(view->query)));
    g_strstrip(job->query);
    job->python = view->python;
    job->caret = view->caret;
    job->resources = g_build_filename(app->datadir, "insight", "clang", "resources", NULL);
    gsize bytes = 0;
    if (view->python)
    {
        InsightReportSnapshot *scope = insight_workbench_source_snapshot(error);
        if (!scope)
            return FALSE;
        if (scope->incomplete || scope->skipped)
        {
            insight_report_snapshot_unref(scope);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_BUSY, "Class inspection needs a complete stable project or named open-file workspace");
            return FALSE;
        }
        job->root = g_strdup(scope->root);
        gboolean valid = TRUE;
        for (guint n = 0; valid && n < scope->paths->len; n++)
        {
            const gchar *path = g_ptr_array_index(scope->paths, n);
            if (class_python_path(path))
                valid = class_capture_path(job, path, document_find_by_filename(path), &bytes, error);
        }
        insight_report_snapshot_unref(scope);
        return valid;
    }
    const gchar *filter = gtk_entry_get_text(GTK_ENTRY(view->filter));
    job->member_filter = *filter ? g_strdup(filter) : NULL;
    job->prefer_methods = view->initial_page == INSIGHT_CLASS_METHODS ||
        gtk_notebook_get_current_page(GTK_NOTEBOOK(view->tabs)) == INSIGHT_CLASS_METHODS;
    gchar *base = app->project ? project_get_base_path() : NULL;
    job->root = base ? utils_get_utf8_from_locale(base) : g_path_get_dirname(job->origin);
    g_free(base);
    if (app->project)
    {
        GError *pending = NULL;
        job->scope = insight_workbench_source_snapshot(&pending);
        if (!job->scope && view->initial_page != INSIGHT_CLASS_ANCESTRY && g_get_monotonic_time() < view->retry_until &&
            g_error_matches(pending, G_IO_ERROR, G_IO_ERROR_BUSY))
        {
            g_propagate_error(error, pending);
            return FALSE;
        }
        g_clear_error(&pending);
    }
    for (guint n = 0; n < documents_array->len; n++)
    {
        GeanyDocument *doc = g_ptr_array_index(documents_array, n);
        if (DOC_VALID(doc) && doc->file_name && !class_capture_path(job, doc->file_name, doc, &bytes, error))
            return FALSE;
    }
    return TRUE;
}

/* EN: Compare captured path/text inputs with every current buffer or bounded disk source; any mismatch returns FALSE/error before navigation.
 * RU: Сравнивает захваченные path/text с текущими буферами либо ограниченными файлами; несовпадение даёт FALSE/error до перехода. */
static gboolean class_sources_fresh(GHashTable *sources, GError **error)
{
    GHashTableIter iter;
    gpointer path, expected;
    g_hash_table_iter_init(&iter, sources);
    while (g_hash_table_iter_next(&iter, &path, &expected))
    {
        GeanyDocument *doc = document_find_by_filename(path);
        gchar *text = NULL;
        if (DOC_VALID(doc))
            text = class_document_text(doc, error);
        else
        {
            gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, error);
            if (!native)
                return FALSE;
            text = insight_replace_read(native, NULL, error);
            g_free(native);
        }
        if (!text)
            return FALSE;
        gboolean same = !strcmp(expected, text);
        g_free(text);
        if (!same)
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Class inspection sources changed. Inspect / Refresh before opening old results.");
            return FALSE;
        }
    }
    return TRUE;
}

/* EN: Recheck view's project identity and Python source membership before navigation; FALSE/error rejects changed inspection scopes.
 * RU: Проверяет идентичность проекта view и состав Python-исходников перед переходом; FALSE/error запрещает изменённую область. */
static gboolean class_scope_fresh(ClassView *view, GError **error)
{
    if (g_strcmp0(view->project, app->project ? app->project->file_name : NULL))
        goto changed;
    if (!view->python)
        return TRUE;
    InsightReportSnapshot *scope = insight_workbench_source_snapshot(error);
    if (!scope)
        return FALSE;
    gboolean same = !scope->incomplete && !scope->skipped;
    guint count = 0;
    for (guint n = 0; same && n < scope->paths->len; n++)
    {
        const gchar *path = g_ptr_array_index(scope->paths, n);
        if (class_python_path(path))
        {
            count++;
            same &= g_hash_table_contains(view->inputs, path);
        }
    }
    insight_report_snapshot_unref(scope);
    if (same && count == g_hash_table_size(view->inputs))
        return TRUE;
changed:
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Class inspection scope changed. Inspect / Refresh again.");
    return FALSE;
}
