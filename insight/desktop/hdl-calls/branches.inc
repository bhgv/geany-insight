/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Resolve bounded lexical HDL candidate branches while retaining ambiguous/unresolved sites as honest source leaves.
 * RU: Разрешает ограниченные лексические ветки HDL, сохраняя неоднозначные/неразрешённые места как явно отмеченные листья исходника. */

/* EN: Release an owned symbol row from data, including every copied string.
 * RU: Освобождает собственную строку символа из data вместе со всеми скопированными строками. */
static void hdl_branch_row_free(gpointer data)
{
    InsightSymbol *row = data;
    g_free((gchar *)row->name);
    g_free((gchar *)row->path);
    g_free((gchar *)row->scope);
    g_free((gchar *)row->kind);
    g_free((gchar *)row->signature);
    g_free((gchar *)row->type);
    g_free((gchar *)row->inheritance);
    g_free(row);
}

/* EN: Find a unique lexical target for site from candidates and caller; ambiguous reports competing or receiver-only names.
 * RU: Находит единственную лексическую цель site среди candidates для caller; ambiguous сообщает конкурирующие имена или обращение через получателя. */
static const InsightSymbol *hdl_call_target(const InsightSymbol *site, const InsightSymbol *caller,
    GPtrArray *candidates, gboolean *ambiguous)
{
    *ambiguous = FALSE;
    if (!candidates || !candidates->len)
        return NULL;
    if (!strcmp(site->inheritance, "member") || candidates->len > 200)
    {
        *ambiguous = TRUE;
        return NULL;
    }
    gboolean qualified = g_str_has_prefix(site->inheritance, "scope:");
    gchar *scope = hdl_scope(qualified ? site->inheritance + 6 : caller ? caller->scope : "");
    const InsightSymbol *selected = NULL;
    do
    {
        guint matches = 0;
        for (guint n = 0; n < candidates->len; n++)
        {
            const InsightSymbol *candidate = g_ptr_array_index(candidates, n);
            gchar *candidate_scope = hdl_scope(candidate->scope);
            if (!strcmp(scope, candidate_scope))
            {
                selected = candidate;
                matches++;
            }
            g_free(candidate_scope);
        }
        if (matches)
        {
            *ambiguous = matches > 1;
            g_free(scope);
            return matches == 1 ? selected : NULL;
        }
        if (qualified || !*scope)
            break;
        gchar *dot = strrchr(scope, '.');
        if (dot)
            *dot = 0;
        else
            *scope = 0;
    } while (TRUE);
    g_free(scope);
    if (!qualified && candidates->len == 1)
        return g_ptr_array_index(candidates, 0);
    *ambiguous = !qualified && candidates->len > 1;
    return NULL;
}

/* EN: Query immutable index for owner in incoming direction, retaining at most limit owned rows; total includes omitted matches.
 * cancel/error abort atomically; all edges are lexical candidates, never receiver-type or overload identity.
 * RU: Запрашивает неизменяемый index для owner в направлении incoming, сохраняя до limit собственных строк; total включает усечённые.
 * cancel/error атомарно прерывают работу; все связи — лексические кандидаты, а не идентичность типов получателей или перегрузок. */
GPtrArray *insight_hdl_calls_branch(const InsightIndex *index, const gchar *owner, gboolean incoming,
    guint limit, gsize *total, GCancellable *cancel, GError **error)
{
    if (total)
        *total = 0;
    if (!index || !owner || !*owner || !limit || limit > 2000 || insight_index_count(index) > 250000)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "HDL call graph limit or invalid query");
        return NULL;
    }
    GHashTable *names = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, (GDestroyNotify)g_ptr_array_unref);
    GHashTable *ids = g_hash_table_new(g_str_hash, g_str_equal);
    for (gsize n = 0; n < insight_index_count(index); n++)
    {
        const InsightSymbol *row = insight_index_at(index, n);
        if (strcmp(row->kind, "@hdlfunc"))
            continue;
        g_hash_table_insert(ids, (gchar *)row->name, (gpointer)row);
        GPtrArray *list = g_hash_table_lookup(names, row->signature);
        if (!list)
        {
            list = g_ptr_array_new();
            g_hash_table_insert(names, (gchar *)row->signature, list);
        }
        g_ptr_array_add(list, (gpointer)row);
    }
    const InsightSymbol *root = g_hash_table_lookup(ids, owner);
    GPtrArray *rows = g_ptr_array_new_with_free_func(hdl_branch_row_free);
    gsize matches = 0;
    for (gsize n = 0; root && n < insight_index_count(index); n++)
    {
        if (cancel && g_cancellable_is_cancelled(cancel))
            break;
        const InsightSymbol *site = insight_index_at(index, n);
        if (strcmp(site->kind, "@call") || (!incoming && strcmp(site->scope, owner)) ||
            (incoming && strcmp(site->name, root->signature)))
            continue;
        const InsightSymbol *caller = g_hash_table_lookup(ids, site->scope);
        gboolean ambiguous = FALSE;
        const InsightSymbol *target = hdl_call_target(site, caller, g_hash_table_lookup(names, site->name), &ambiguous);
        if (incoming && (!target || strcmp(target->name, owner)) && !ambiguous)
            continue;
        matches++;
        if (rows->len == limit)
            continue;
        InsightSymbol *row = g_new0(InsightSymbol, 1);
        row->name = g_strdup(site->name);
        row->path = g_strdup(site->path);
        row->scope = g_strdup(target ? target->name : "");
        row->kind = g_strdup(target ? "@hdledge" : ambiguous ? "@hdlampiguous" : "@hdlunknown");
        row->line = site->line;
        row->signature = g_strdup(site->signature);
        row->type = g_strdup(caller ? caller->name : "");
        row->inheritance = g_strdup(target ? target->path : "");
        g_ptr_array_add(rows, row);
    }
    g_hash_table_unref(ids);
    g_hash_table_unref(names);
    if (cancel && g_cancellable_set_error_if_cancelled(cancel, error))
    {
        g_ptr_array_unref(rows);
        return NULL;
    }
    if (total)
        *total = matches;
    return rows;
}
