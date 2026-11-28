/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Preflight and save selected modified documents before launch, preserving source/project identity across save hooks.
 * RU: Проверяет и сохраняет выбранные изменённые документы перед запуском, сохраняя личность исходника/проекта при хуках. */
typedef struct {
    guint id;
    gchar *name;
} CommandSaveFile;

/* EN: Release owned file identity data; only metadata is freed, no file is written.
 * RU: Освобождает собственные данные личности файла data; освобождаются лишь метаданные, без записи. */
static void save_file_free(gpointer data)
{
    CommandSaveFile *file = data;
    g_free(file->name);
    g_free(file);
}

/* EN: Resolve file's original live document; reject renamed/closed/read-only/Save-As targets with error before writing.
 * RU: Находит исходный действующий документ file; отклоняет переименование/закрытие/read-only/Save-As с error до записи. */
static GeanyDocument *save_file_resolve(CommandSaveFile *file, GError **error)
{
    GeanyDocument *doc = document_find_by_id(file->id);
    if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, file->name))
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Save targets changed. Run the command again.");
    else if (document_need_save_as(doc))
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
            "Save modified untitled buffers with Save As before running this command");
    else if (doc->readonly || SEND(doc->editor->sci, SCI_GETREADONLY, 0, 0))
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
            "A modified save target is read-only. No command was started.");
    else
        return doc;
    return NULL;
}

/* EN: Save current/all modified documents according to mode for retained v; preflight all targets before any write.
 * Return FALSE/error after refusal, write failure, tool closure or source/project switch. Earlier successful saves remain.
 * RU: Сохраняет текущий/все изменённые документы по mode для удерживаемого v; проверяет все цели до первой записи.
 * FALSE/error при отказе, ошибке записи, закрытии окна или смене исходника/проекта. Уже выполненные записи остаются. */
static gboolean save_before_run(CommandView *v, InsightCustomSaveMode mode, GError **error)
{
    if (mode == INSIGHT_COMMAND_SAVE_NONE)
        return TRUE;
    if ((guint)mode > INSIGHT_COMMAND_SAVE_ALL)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Invalid custom command save policy");
        return FALSE;
    }
    GeanyDocument *source = document_get_current();
    guint source_id = DOC_VALID(source) ? source->id : 0;
    gchar *source_name = DOC_VALID(source) ? g_strdup(source->file_name) : NULL;
    gchar *project = app->project ? g_strdup(app->project->file_name) : NULL;
    gchar *root = app->project ? project_get_base_path() : NULL;
    GPtrArray *files = g_ptr_array_new_with_free_func(save_file_free);
    for (guint i = 0; documents_array && i < documents_array->len; i++)
    {
        GeanyDocument *doc = g_ptr_array_index(documents_array, i);
        if (!DOC_VALID(doc) || !doc->changed ||
            (mode == INSIGHT_COMMAND_SAVE_CURRENT && doc != source) ||
            (mode == INSIGHT_COMMAND_SAVE_ALL && command_transient_output(doc)))
            continue;
        CommandSaveFile *file = g_new0(CommandSaveFile, 1);
        file->id = doc->id;
        file->name = g_strdup(doc->file_name);
        g_ptr_array_add(files, file);
    }
    gboolean ok = TRUE;
    for (guint i = 0; ok && i < files->len; i++)
        ok = save_file_resolve(g_ptr_array_index(files, i), error) != NULL;
    for (guint i = 0; ok && i < files->len; i++)
    {
        CommandSaveFile *file = g_ptr_array_index(files, i);
        GeanyDocument *doc = save_file_resolve(file, error);
        if (!doc)
        {
            ok = FALSE;
            break;
        }
        gboolean saved = !doc->changed || document_save_file(doc, FALSE);
        doc = document_find_by_id(file->id);
        if (!saved || !DOC_VALID(doc) || doc->changed || g_strcmp0(doc->file_name, file->name))
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                "Could not save every selected document. No command was started; earlier saves remain.");
            ok = FALSE;
        }
        GeanyDocument *current = document_get_current();
        gchar *now_root = app->project ? project_get_base_path() : NULL;
        if (ok && (v->closed || (DOC_VALID(current) ? current->id : 0) != source_id ||
            g_strcmp0(DOC_VALID(current) ? current->file_name : NULL, source_name) ||
            g_strcmp0(app->project ? app->project->file_name : NULL, project) || g_strcmp0(root, now_root)))
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                "Source or project changed while saving. Run the command again.");
            ok = FALSE;
        }
        g_free(now_root);
        if (v->closed)
            break;
    }
    for (guint i = 0; ok && !v->closed && i < files->len; i++)
    {
        GeanyDocument *doc = save_file_resolve(g_ptr_array_index(files, i), error);
        ok = doc != NULL;
        if (ok && doc->changed)
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                "A saved document changed again. Run the command again.");
            ok = FALSE;
        }
    }
    g_ptr_array_unref(files);
    g_free(source_name);
    g_free(project);
    g_free(root);
    return ok && !v->closed;
}
