/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Match exact compiler identity/spelling proofs to source tokens and retain one immutable complete replacement set.
 * RU: Сопоставляет точные идентичности/написания компилятора с токенами и сохраняет единый полный неизменяемый набор замен. */
typedef struct {
    gsize end;
    gboolean selected, other, unknown;
} RenameBinding;

/* EN: Decode a bounded identifier row's byte span into begin/end; malformed metadata returns FALSE.
 * RU: Декодирует ограниченный байтовый диапазон строки row в begin/end; неверные метаданные дают FALSE. */
static gboolean rename_span(const InsightSymbol *row, gsize length, gsize *begin, gsize *end)
{
    if (!row->signature || !g_ascii_isdigit(row->signature[0]))
        return FALSE;
    gchar *tail = NULL;
    guint64 first = g_ascii_strtoull(row->signature, &tail, 10);
    if (*tail != ':' || !g_ascii_isdigit(tail[1]))
        return FALSE;
    guint64 last = g_ascii_strtoull(tail + 1, &tail, 10);
    if (*tail != ':' || !g_ascii_isdigit(tail[1]) || first >= last || last > length)
        return FALSE;
    g_ascii_strtoull(tail + 1, &tail, 10);
    if (*tail)
        return FALSE;
    *begin = first;
    *end = last;
    return TRUE;
}

/* EN: Return whether kind represents one written identifier proof rather than a call/dependency row.
 * RU: Проверяет, обозначает ли kind доказательство написанного идентификатора, а не строку вызова/зависимости. */
static gboolean rename_written_kind(const gchar *kind)
{
    return !strcmp(kind, "@renamedecl") || !strcmp(kind, "@renamedef") ||
        !strcmp(kind, "@renameref") || !strcmp(kind, "@renameblocked") || !strcmp(kind, "@renameunknown");
}

/* EN: Resolve file's exact origin offset to one eligible identity; ambiguous/unsupported/macro positions return NULL/error.
 * RU: Разрешает точный offset файла file в единственную допустимую идентичность; неоднозначность/неподдержанное/макрос дают NULL/error. */
static const InsightSymbol *rename_origin(InsightRenameFile *file, guint offset, GError **error)
{
    const InsightSymbol *chosen = NULL;
    gsize length = strlen(file->after ? file->after : file->before);
    for (gsize n = 0; n < insight_index_count(file->analysis->relations); n++)
    {
        const InsightSymbol *row = insight_index_at(file->analysis->relations, n);
        gsize begin = 0, end = 0;
        if (!rename_written_kind(row->kind) || !rename_span(row, length, &begin, &end) || offset < begin || offset > end)
            continue;
        if (!g_str_has_prefix(row->type, "eligible") || !*row->scope ||
            (chosen && strcmp(chosen->scope, row->scope)))
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                "Rename supports plain variables, parameters, fields and nonvirtual nontemplate functions at literal identifier tokens");
            return NULL;
        }
        chosen = row;
    }
    if (!chosen)
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "No unambiguous compiler-bound identifier at the captured caret");
    return chosen;
}

/* EN: Free an owned planned hit data, including its replacement text.
 * RU: Освобождает собственное вхождение data и текст замены. */
static void rename_hit_free(gpointer data)
{
    InsightReplaceHit *hit = data;
    g_free(hit->replacement);
    g_free(hit);
}

/* EN: Index name proofs from file for usr; conflicting spellings, macros, unresolved or out-of-scope references fail explicitly.
 * RU: Индексирует доказательства name файла file для usr; разные написания, макросы, неразрешённые/внешние ссылки явно запрещены. */
static GHashTable *rename_bindings(const InsightRenameBatch *batch, InsightRenameFile *file,
    const gchar *name, const gchar *usr, GError **error)
{
    GHashTable *bindings = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    gsize length = strlen(file->after ? file->after : file->before);
    const gchar *source = file->after ? file->after : file->before;
    for (gsize n = 0; n < insight_index_count(file->analysis->relations); n++)
    {
        const InsightSymbol *row = insight_index_at(file->analysis->relations, n);
        gboolean own = !strcmp(row->scope, usr);
        if (own && !strcmp(row->kind, "@renameoutside") && !rename_file(batch, row->signature))
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "A bound reference lies outside the captured source scope");
            goto failed;
        }
        if (!rename_written_kind(row->kind))
            continue;
        if (own && strcmp(row->name, name))
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "The selected identity has different spellings across declarations");
            goto failed;
        }
        if (strcmp(row->name, name))
            continue;
        if (own && (!strcmp(row->kind, "@renameblocked") || !g_str_has_prefix(row->type, "eligible")))
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "A selected reference uses a macro, nonliteral or unsupported spelling");
            goto failed;
        }
        gsize begin = 0, end = 0;
        if (!rename_span(row, length, &begin, &end) || end - begin != strlen(name) || memcmp(source + begin, name, end - begin))
        {
            if (own)
            {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Compiler rename positions do not match the captured source");
                goto failed;
            }
            continue;
        }
        gpointer key = GSIZE_TO_POINTER(begin + 1);
        RenameBinding *binding = g_hash_table_lookup(bindings, key);
        if (!binding)
        {
            binding = g_new0(RenameBinding, 1);
            binding->end = end;
            g_hash_table_insert(bindings, key, binding);
        }
        binding->selected |= own;
        binding->other |= !own && *row->scope;
        binding->unknown |= !*row->scope || end != binding->end;
    }
    return bindings;
failed:
    g_hash_table_unref(bindings);
    return NULL;
}

/* EN: Require every selected included declaration/reference in batch to have an identical main-file span/name/usr proof; errors reject conflicting contexts.
 * RU: Требует одинакового доказательства диапазона/имени/usr главного файла для каждого включённого объявления/ссылки batch; error запрещает разные контексты. */
static gboolean rename_cross_file_proofs(const InsightRenameBatch *batch, const gchar *name, const gchar *usr, GError **error)
{
    GHashTable *sources = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, (GDestroyNotify)g_hash_table_unref);
    for (guint n = 0; n < batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(batch->files, n);
        GHashTable *spans = g_hash_table_new(g_direct_hash, g_direct_equal);
        g_hash_table_insert(sources, file->path, spans);
        gsize length = strlen(file->after ? file->after : file->before);
        for (gsize r = 0; r < insight_index_count(file->analysis->relations); r++)
        {
            const InsightSymbol *row = insight_index_at(file->analysis->relations, r);
            gsize begin = 0, end = 0;
            if (rename_written_kind(row->kind) && !strcmp(row->name, name) && !strcmp(row->scope, usr) &&
                g_str_has_prefix(row->type, "eligible") && rename_span(row, length, &begin, &end))
                g_hash_table_insert(spans, GSIZE_TO_POINTER(begin + 1), GSIZE_TO_POINTER(end + 1));
        }
    }
    gboolean valid = TRUE;
    for (guint n = 0; valid && n < batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(batch->files, n);
        for (gsize r = 0; r < insight_index_count(file->analysis->relations); r++)
        {
            const InsightSymbol *row = insight_index_at(file->analysis->relations, r);
            if (strcmp(row->kind, "@renameoutside") || strcmp(row->scope, usr))
                continue;
            InsightRenameFile *target = rename_file(batch, row->signature);
            GHashTable *spans = target ? g_hash_table_lookup(sources, target->path) : NULL;
            InsightSymbol outside = *row;
            outside.signature = row->type;
            gsize begin = 0, end = 0;
            gsize length = target ? strlen(target->after ? target->after : target->before) : 0;
            if (strcmp(row->name, name) || !spans || !rename_span(&outside, length, &begin, &end) ||
                g_hash_table_lookup(spans, GSIZE_TO_POINTER(begin + 1)) != GSIZE_TO_POINTER(end + 1))
            {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                    "Included declarations or references lack matching source-context proofs. Configure compile_commands.json and Preview again.");
                valid = FALSE;
                break;
            }
        }
    }
    g_hash_table_unref(sources);
    return valid;
}

/* EN: Build file's exact selected-identity plan, checking all same-name code tokens and requiring a fresh unused new name.
 * RU: Строит точный план выбранной идентичности file, проверяя все одноимённые токены и свободное новое имя. */
static gboolean rename_plan_file(InsightRenameBatch *batch, InsightRenameFile *file, GError **error)
{
    gchar *mask = insight_source_code_mask(file->before, strlen(file->before), INSIGHT_CODE_C, error);
    if (!mask)
        return FALSE;
    gsize total = 0;
    gboolean valid = insight_occurrences_find(mask, strlen(mask), batch->new_name, strlen(batch->new_name), 0, NULL, 0, &total);
    if (!valid || total)
    {
        g_free(mask);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_EXISTS, "The new identifier already occurs in source code. Choose a fresh name.");
        return FALSE;
    }
    GHashTable *bindings = rename_bindings(batch, file, batch->old_name, batch->usr, error);
    if (!bindings)
    {
        g_free(mask);
        return FALSE;
    }
    InsightOccurrence *occurrences = g_new(InsightOccurrence, 10000);
    valid = insight_occurrences_find(mask, strlen(mask), batch->old_name, strlen(batch->old_name), 0, occurrences, 10000, &total);
    g_free(mask);
    if (!valid || total > 10000)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Rename token coverage exceeds the per-file limit");
        valid = FALSE;
        goto done;
    }
    InsightReplacePlan *plan = g_new0(InsightReplacePlan, 1);
    plan->before = g_strdup(file->before);
    plan->hits = g_ptr_array_new_with_free_func(rename_hit_free);
    for (gsize n = 0; n < total; n++)
    {
        InsightOccurrence hit = occurrences[n];
        RenameBinding *binding = g_hash_table_lookup(bindings, GSIZE_TO_POINTER(hit.start + 1));
        if (!binding || binding->unknown || (binding->selected && binding->other))
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                "Same-name source tokens have unresolved, inactive, macro or conflicting bindings. Nothing changed.");
            valid = FALSE;
            break;
        }
        if (!binding->selected)
            continue;
        InsightReplaceHit *change = g_new0(InsightReplaceHit, 1);
        change->begin = hit.start;
        change->end = hit.end;
        change->line = hit.line;
        change->column = (guint)g_utf8_strlen(file->before + hit.start - hit.column, hit.column) + 1;
        change->replacement = g_strdup(batch->new_name);
        change->selected = TRUE;
        g_ptr_array_add(plan->hits, change);
    }
    if (valid && plan->hits->len)
    {
        if (file->readonly)
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED, "A source required by the complete rename is read-only");
            valid = FALSE;
        }
        else
        {
            file->after = insight_replace_render(plan, NULL, error);
            valid = file->after != NULL;
        }
        if (valid)
        {
            file->plan = plan;
            batch->affected++;
            batch->hits += plan->hits->len;
            plan = NULL;
        }
    }
    insight_replace_plan_free(plan);
done:
    g_hash_table_unref(bindings);
    g_free(occurrences);
    return valid;
}
