/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Capture complete bounded inputs, collect rename proofs, and validate every proposed binding before returning a reviewable plan.
 * RU: Захватывает полный ограниченный вход, собирает доказательства и проверяет каждую новую привязку до возврата плана предпросмотра. */

/* EN: Load batch's closed inputs with cancel/error, retaining open snapshots and enforcing the total 16 MiB limit.
 * RU: Загружает закрытые входы batch с cancel/error, сохраняя открытые снимки и ограничивая общий объём 16 МиБ. */
static gboolean rename_load(InsightRenameBatch *batch, GCancellable *cancel, GError **error)
{
    gsize bytes = 0;
    for (guint n = 0; n < batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(batch->files, n);
        if (cancel && g_cancellable_set_error_if_cancelled(cancel, error))
            return FALSE;
        if (!file->before)
        {
            gchar *native = g_filename_from_utf8(file->path, -1, NULL, NULL, error);
            if (!native)
                return FALSE;
            file->before = insight_replace_read(native, cancel, error);
            GFile *source = g_file_new_for_path(native);
            GFileInfo *info = g_file_query_info(source, "access::can-write,unix::mode", G_FILE_QUERY_INFO_NONE, cancel, NULL);
            if (info)
            {
                if (g_file_info_has_attribute(info, G_FILE_ATTRIBUTE_ACCESS_CAN_WRITE))
                    file->readonly |= !g_file_info_get_attribute_boolean(info, G_FILE_ATTRIBUTE_ACCESS_CAN_WRITE);
                if (g_file_info_has_attribute(info, G_FILE_ATTRIBUTE_UNIX_MODE))
                    file->readonly |= !(g_file_info_get_attribute_uint32(info, G_FILE_ATTRIBUTE_UNIX_MODE) & 0222);
                g_object_unref(info);
            }
            g_object_unref(source);
            g_free(native);
            if (!file->before)
                return FALSE;
        }
        bytes += strlen(file->before);
        if (bytes > 16u * 1024u * 1024u)
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Rename snapshots exceed 16 MiB");
            return FALSE;
        }
    }
    return TRUE;
}

/* EN: Return borrowed-path/text overlays for all batch inputs, choosing proposed text when after is TRUE.
 * RU: Возвращает overlays заимствованных путей/текстов всех входов batch, выбирая результат при after=TRUE. */
static GHashTable *rename_overlays(InsightRenameBatch *batch, gboolean after)
{
    GHashTable *map = g_hash_table_new(g_str_hash, g_str_equal);
    for (guint n = 0; n < batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(batch->files, n);
        g_hash_table_insert(map, file->path, after && file->after ? file->after : file->before);
    }
    return map;
}

/* EN: Replace file's analysis with complete proofs for overlays/usr/name, collecting consistent dependency stamps; cancel/error abort.
 * RU: Заменяет анализ file полными доказательствами overlays/usr/name и собирает согласованные метки зависимостей; cancel/error прерывают работу. */
static gboolean rename_analyze(InsightRenameBatch *batch, InsightRenameFile *file, GHashTable *overlays,
    const gchar *usr, const gchar *name, GCancellable *cancel, GError **error)
{
    insight_clang_result_free(file->analysis);
    InsightClangRenameOptions options = {usr, name, file->include_language};
    const gchar *text = g_hash_table_lookup(overlays, file->path);
    file->analysis = insight_clang_rename_parse(file->path, text, batch->root, batch->resources, overlays, &options, cancel, error);
    if (!file->analysis)
        return FALSE;
    if (!insight_clang_result_usable(file->analysis) || !insight_index_query(file->analysis->relations,
        "@renamefile", TRUE, NULL, "@renamefile", file->path, 0, NULL, 0))
    {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Incomplete compiler rename analysis: %s\n%s",
            file->path, file->analysis->diagnostics ? file->analysis->diagnostics : "");
        return FALSE;
    }
    gsize retained = 0;
    for (guint n = 0; n < batch->files->len; n++)
    {
        InsightRenameFile *input = g_ptr_array_index(batch->files, n);
        if (input->analysis)
            retained += insight_index_count(input->analysis->relations) +
                insight_index_count(input->analysis->symbols) + input->analysis->tokens->len;
    }
    if (retained > 500000)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Rename compiler proofs exceed 500,000 retained records");
        return FALSE;
    }
    for (gsize n = 0; n < insight_index_count(file->analysis->relations); n++)
    {
        const InsightSymbol *row = insight_index_at(file->analysis->relations, n);
        if (strcmp(row->kind, "@clanginclude"))
            continue;
        const gchar *previous = g_hash_table_lookup(batch->dependencies, row->name);
        if ((previous && strcmp(previous, row->signature)) || g_hash_table_size(batch->dependencies) >= 8192)
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Compiler dependencies changed or exceeded the rename limit");
            return FALSE;
        }
        g_hash_table_replace(batch->dependencies, g_strdup(row->name), g_strdup(row->signature));
    }
    return insight_rename_dependencies_fresh(batch, error);
}

/* EN: Return whether the captured batch contains an actual editable definition for its selected identity.
 * RU: Проверяет наличие в захваченном batch настоящего редактируемого определения выбранной идентичности. */
static gboolean rename_has_definition(InsightRenameBatch *batch)
{
    for (guint n = 0; n < batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(batch->files, n);
        for (gsize i = 0; i < insight_index_count(file->analysis->relations); i++)
        {
            const InsightSymbol *row = insight_index_at(file->analysis->relations, i);
            if (!strcmp(row->kind, "@renamedef") && !strcmp(row->scope, batch->usr))
                return TRUE;
        }
    }
    return FALSE;
}

/* EN: Validate all planned after offsets against new_usr in batch; any changed/ambiguous binding returns FALSE/error.
 * RU: Проверяет все запланированные новые позиции batch по new_usr; иная/неоднозначная привязка даёт FALSE/error. */
static gboolean rename_verify(InsightRenameBatch *batch, const gchar *new_usr, GError **error)
{
    if (!rename_cross_file_proofs(batch, batch->new_name, new_usr, error))
        return FALSE;
    for (guint n = 0; n < batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(batch->files, n);
        GHashTable *bindings = rename_bindings(batch, file, batch->new_name, new_usr, error);
        if (!bindings)
            return FALSE;
        gboolean valid = TRUE;
        for (guint h = 0; file->plan && h < file->plan->hits->len; h++)
        {
            InsightReplaceHit *hit = g_ptr_array_index(file->plan->hits, h);
            RenameBinding *binding = g_hash_table_lookup(bindings, GSIZE_TO_POINTER(hit->after + 1));
            if (!binding || !binding->selected || binding->other || binding->unknown ||
                binding->end != hit->after + strlen(batch->new_name))
            {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "A proposed rename changes or loses a compiler binding");
                valid = FALSE;
                break;
            }
        }
        g_hash_table_unref(bindings);
        if (!valid)
            return FALSE;
    }
    return insight_rename_dependencies_fresh(batch, error);
}

/* EN: Resolve batch's captured caret, plan the entire supported identity and reparse all proposed inputs; cancel/error changes no sources.
 * RU: Разрешает захваченный курсор batch, планирует полную поддержанную идентичность и разбирает результат; cancel/error не меняют исходники. */
gboolean insight_rename_prepare(InsightRenameBatch *batch, GCancellable *cancel, GError **error)
{
    if (!batch || batch->old_name || !insight_rename_name_valid(batch->new_name, batch->new_name ? strlen(batch->new_name) : 0))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Choose one fresh, nonreserved C/C++ identifier");
        return FALSE;
    }
    InsightRenameFile *origin = rename_file(batch, batch->origin);
    if (!origin || !rename_load(batch, cancel, error))
    {
        if (!origin)
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "The captured caret is outside the source scope");
        return FALSE;
    }
    GHashTable *overlays = rename_overlays(batch, FALSE);
    gboolean valid = FALSE;
    gchar *new_usr = NULL;
    if (!rename_analyze(batch, origin, overlays, NULL, NULL, cancel, error))
        goto done;
    const InsightSymbol *selected = rename_origin(origin, batch->offset, error);
    if (!selected)
        goto done;
    if (!rename_file(batch, selected->inheritance) || !strcmp(selected->name, batch->new_name) ||
        (!strcmp(selected->type, "eligible-global") && batch->new_name[0] == '_'))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Choose a different nonreserved name for a definition inside this source scope");
        goto done;
    }
    batch->old_name = g_strdup(selected->name);
    batch->usr = g_strdup(selected->scope);
    for (guint n = 0; n < batch->files->len; n++)
        if (!rename_analyze(batch, g_ptr_array_index(batch->files, n), overlays, batch->usr, batch->old_name, cancel, error))
            goto done;
    if (!rename_has_definition(batch))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "The selected symbol has no definition in this source scope");
        goto done;
    }
    if (!rename_cross_file_proofs(batch, batch->old_name, batch->usr, error))
        goto done;
    for (guint n = 0; n < batch->files->len; n++)
        if (!rename_plan_file(batch, g_ptr_array_index(batch->files, n), error))
            goto done;
    gsize proposed_bytes = 0;
    for (guint n = 0; n < batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(batch->files, n);
        proposed_bytes += strlen(file->after ? file->after : file->before);
    }
    if (proposed_bytes > 32u * 1024u * 1024u)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Proposed rename sources exceed the complete 32 MiB compiler overlay limit");
        goto done;
    }
    if (!origin->plan || batch->affected > 128 || batch->hits > 100000)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Rename requires a complete plan within 128 changed files and 100,000 tokens");
        goto done;
    }
    guint after_offset = G_MAXUINT;
    for (guint h = 0; h < origin->plan->hits->len; h++)
    {
        InsightReplaceHit *hit = g_ptr_array_index(origin->plan->hits, h);
        if (batch->offset >= hit->begin && batch->offset <= hit->end)
            after_offset = hit->after;
    }
    g_hash_table_unref(overlays);
    overlays = rename_overlays(batch, TRUE);
    if (!rename_analyze(batch, origin, overlays, NULL, NULL, cancel, error))
        goto done;
    selected = rename_origin(origin, after_offset, error);
    if (!selected)
        goto done;
    if (strcmp(selected->name, batch->new_name) || !rename_file(batch, selected->inheritance))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "The renamed origin no longer binds inside this scope");
        goto done;
    }
    new_usr = g_strdup(selected->scope);
    for (guint n = 0; n < batch->files->len; n++)
        if (!rename_analyze(batch, g_ptr_array_index(batch->files, n), overlays, new_usr, batch->new_name, cancel, error))
            goto done;
    valid = rename_verify(batch, new_usr, error);
done:
    if (valid)
        for (guint n = 0; n < batch->files->len; n++)
        {
            InsightRenameFile *file = g_ptr_array_index(batch->files, n);
            insight_clang_result_free(file->analysis);
            file->analysis = NULL;
        }
    g_hash_table_unref(overlays);
    g_free(new_usr);
    return valid;
}
