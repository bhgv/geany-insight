/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Capture named C/C++ editor/project inputs and reject changed scope or unsupported include languages.
 * RU: Захватывает именованные входы C/C++ редактора/проекта и отвергает смену области или неподдержанный язык включений. */

/* EN: Return an owned bounded NUL-free UTF-8 buffer snapshot from doc, or NULL/error without modifying its editor.
 * RU: Возвращает собственный ограниченный UTF-8 снимок doc без NUL либо NULL/error без изменения редактора. */
static gchar *rename_document_text(GeanyDocument *doc, GError **error)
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

/* EN: Return C/C++ language for .inc path from the live filetype or inferred include context; NULL excludes other include languages.
 * RU: Возвращает язык C/C++ файла .inc path из текущего типа либо контекста включения; NULL исключает другие языки. */
static const gchar *rename_include_language(const gchar *path)
{
    GeanyDocument *doc = document_find_by_filename(path);
    if (DOC_VALID(doc) && doc->file_type)
    {
        if (doc->file_type->id == GEANY_FILETYPES_C)
            return "c";
        if (doc->file_type->id == GEANY_FILETYPES_CPP)
            return "c++";
    }
    const gchar *language = insight_workbench_include_language(path);
    if (!g_strcmp0(language, "C"))
        return "c";
    if (!g_strcmp0(language, "C++"))
        return "c++";
    return NULL;
}

/* EN: Return whether named path belongs to the supported C/C++ rename source set, including inferred C/C++ .inc files.
 * RU: Проверяет принадлежность именованного path поддержанной области C/C++, включая .inc с установленным языком C/C++. */
static gboolean rename_eligible(const gchar *path)
{
    const gchar *dot = path ? strrchr(path, '.') : NULL;
    return insight_clang_source(path) || (dot && !g_ascii_strcasecmp(dot, ".inc") && rename_include_language(path));
}

/* EN: Return whether view's project identity still matches the live workspace.
 * RU: Проверяет совпадение идентичности проекта view с текущей рабочей областью. */
static gboolean rename_project_matches(RenameView *view)
{
    return !g_strcmp0(view->project_file, app->project ? app->project->file_name : NULL);
}

/* EN: Capture complete stable source scope and open buffers for view/new_name; NULL/error leaves all sources untouched.
 * RU: Захватывает полную стабильную область и открытые буферы для view/new_name; NULL/error оставляет исходники нетронутыми. */
static InsightRenameBatch *rename_capture(RenameView *view, const gchar *new_name, GError **error)
{
    GeanyDocument *origin = document_find_by_id(view->origin_id);
    if (!rename_project_matches(view) || !DOC_VALID(origin) || g_strcmp0(origin->file_name, view->origin))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Rename source or workspace changed. Reopen Rename Symbol.");
        return NULL;
    }
    gchar *text = rename_document_text(origin, error);
    if (!text)
        return NULL;
    gboolean same = !strcmp(text, view->origin_text);
    g_free(text);
    if (!same)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Rename source or workspace changed. Reopen Rename Symbol.");
        return NULL;
    }
    InsightReportSnapshot *scope = insight_workbench_source_snapshot(error);
    if (!scope)
        return NULL;
    if (scope->incomplete || scope->skipped)
    {
        insight_report_snapshot_unref(scope);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_BUSY, "Rename requires a complete stable project or named open-file workspace.");
        return NULL;
    }
    gchar *resources = g_build_filename(app->datadir, "insight", "clang", "resources", NULL);
    InsightRenameBatch *batch = insight_rename_batch_new(view->origin, view->offset, new_name, scope->root, resources);
    g_free(resources);
    gboolean valid = TRUE;
    for (guint n = 0; valid && n < scope->paths->len; n++)
    {
        const gchar *path = g_ptr_array_index(scope->paths, n);
        if (!rename_eligible(path))
            continue;
        GeanyDocument *doc = document_find_by_filename(path);
        gboolean open = DOC_VALID(doc);
        text = open ? rename_document_text(doc, error) : NULL;
        if (open && !text)
        {
            valid = FALSE;
            break;
        }
        const gchar *dot = strrchr(path, '.');
        const gchar *language = dot && !g_ascii_strcasecmp(dot, ".inc") ? rename_include_language(path) : NULL;
        valid = insight_rename_batch_add(batch, path, text, language, open ? doc->id : 0,
            open && (doc->readonly || SEND(doc->editor->sci, SCI_GETREADONLY, 0, 0)), error);
        g_free(text);
    }
    insight_report_snapshot_unref(scope);
    if (!valid)
    {
        insight_rename_batch_free(batch);
        return NULL;
    }
    return batch;
}

/* EN: Recheck view's current eligible scope against every captured path before Apply; FALSE/error blocks all source changes.
 * RU: Проверяет текущую область view по всем захваченным путям перед Apply; FALSE/error запрещает любые правки. */
static gboolean rename_scope_fresh(RenameView *view, GError **error)
{
    if (!rename_project_matches(view))
        goto changed;
    InsightReportSnapshot *scope = insight_workbench_source_snapshot(error);
    if (!scope)
        return FALSE;
    gboolean same = !scope->incomplete && !scope->skipped && !g_strcmp0(scope->root, view->batch->root);
    guint count = 0;
    for (guint n = 0; same && n < scope->paths->len; n++)
    {
        const gchar *path = g_ptr_array_index(scope->paths, n);
        if (!rename_eligible(path))
            continue;
        count++;
        gboolean found = FALSE;
        for (guint i = 0; !found && i < view->batch->files->len; i++)
        {
            InsightRenameFile *file = g_ptr_array_index(view->batch->files, i);
            found = !strcmp(file->path, path);
            if (found && file->include_language)
                same &= !g_strcmp0(file->include_language, rename_include_language(path));
        }
        same &= found;
    }
    insight_report_snapshot_unref(scope);
    if (same && count == view->batch->files->len)
        return TRUE;
changed:
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Rename source scope changed. Preview again.");
    return FALSE;
}
