/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Confirm cross-file C++ definitions from semantic project candidates before attaching source locations.
 * RU: Подтверждает определения C++ в других файлах по кандидатам семантического индекса проекта. */

typedef struct
{
    GHashTable *reports;
    GHashTable *members;
    gsize cached_bytes;
} ClassDefinitionSearch;

/* EN: Reparse path from the job's captured buffers or disk to verify owner's definitions.
 * search caches attempts under the source, parse and memory limits. cancel stops pending work.
 * RU: Заново разбирает path из снимков job или с диска и проверяет определения owner.
 * search сохраняет попытки в пределах размера и числа файлов. cancel отменяет ожидающую работу. */
static InsightClassReport *class_definition_probe(ClassJob *job, ClassDefinitionSearch *search,
    const gchar *path, const gchar *owner, GCancellable *cancel)
{
    gchar *key = g_strconcat(path, "\n", owner, NULL);
    gpointer previous = NULL;
    if (g_hash_table_lookup_extended(search->reports, key, NULL, &previous))
    {
        g_free(key);
        return previous;
    }
    if (g_hash_table_size(search->reports) >= 16 || g_cancellable_is_cancelled(cancel))
    {
        g_free(key);
        return NULL;
    }
    const gchar *text = g_hash_table_lookup(job->inputs, path);
    gchar *owned = NULL;
    if (!text)
    {
        gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
        owned = native ? insight_replace_read(native, cancel, NULL) : NULL;
        g_free(native);
        text = owned;
    }
    InsightClassReport *report = text ? insight_clang_class_report(path, text, job->root, job->resources,
        job->inputs, owner, 0, cancel, NULL) : NULL;
    g_free(owned);
    if (report && search->cached_bytes + report->bytes <= 32u * 1024u * 1024u)
        search->cached_bytes += report->bytes;
    else
        g_clear_pointer(&report, insight_class_report_free);
    g_hash_table_insert(search->reports, key, report);
    return report;
}

/* EN: Copy target's verified location and probe's dependency stamps into row in primary.
 * data_member identifies field/static rows. Return FALSE and retain the declaration on inconsistent snapshots.
 * RU: Копирует проверенное положение target и метки зависимостей probe в row отчёта primary.
 * data_member обозначает член данных. При несовместимых снимках возвращает FALSE и сохраняет объявление. */
static gboolean class_use_definition(InsightClassReport *primary, InsightClassRow *row,
    const InsightClassReport *probe, const InsightClassRow *target, gboolean data_member)
{
    GHashTableIter iter;
    gpointer path, stamp;
    guint added = 0;
    g_hash_table_iter_init(&iter, probe->dependencies);
    while (g_hash_table_iter_next(&iter, &path, &stamp))
    {
        const gchar *old = g_hash_table_lookup(primary->dependencies, path);
        if (old && strcmp(old, stamp))
            return FALSE;
        if (!old)
            added++;
    }
    if (g_hash_table_size(primary->dependencies) + added > 4096)
        return FALSE;
    const gchar *text = g_hash_table_lookup(probe->sources, target->path);
    if (!insight_class_report_locate(primary, row, target->path, text, target->begin, target->end, target->line))
        return FALSE;
    g_hash_table_iter_init(&iter, probe->dependencies);
    while (g_hash_table_iter_next(&iter, &path, &stamp))
        if (!g_hash_table_contains(primary->dependencies, path))
            g_hash_table_insert(primary->dependencies, g_strdup(path), g_strdup(stamp));
    row->has_definition = TRUE;
    row->project_definition = TRUE;
    if (data_member)
    {
        g_free(row->detail);
        row->detail = g_strdup("Static definition");
    }
    row->definition_note = "Definition in project";
    return TRUE;
}

/* EN: Resolve row in job through the project index and verify at most eight candidate locations.
 * data_member selects the candidate category. search caches parses; cancel leaves unresolved rows at their declaration.
 * RU: Ищет row в индексе job и проверяет до восьми кандидатов.
 * data_member выбирает категорию. search хранит разбор файлов; cancel оставляет неразрешённые строки на объявлениях. */
static void class_find_definition(ClassJob *job, ClassDefinitionSearch *search, InsightClassRow *row,
    gboolean data_member, GCancellable *cancel)
{
    const InsightSymbol *candidates[8];
    gsize count = insight_index_query(job->scope->calls, row->definition_usr, TRUE, NULL,
        "@clangdef", NULL, 0, candidates, G_N_ELEMENTS(candidates));
    if (count > G_N_ELEMENTS(candidates))
        return;
    const gchar *owner = row->definition_owner ? row->definition_owner : row->owner;
    const InsightClassRow *match = NULL;
    const InsightClassReport *match_report = NULL;
    for (gsize n = 0; n < count; n++)
    {
        const gchar *path = candidates[n]->path;
        if (!g_strcmp0(path, job->origin) || !g_hash_table_contains(search->members, path))
            continue;
        InsightClassReport *probe = class_definition_probe(job, search, path, owner, cancel);
        if (!probe)
            return;
        GPtrArray *rows = data_member ? probe->data_members : probe->methods;
        for (guint r = 0; r < rows->len; r++)
        {
            const InsightClassRow *candidate = g_ptr_array_index(rows, r);
            if (!candidate->has_definition || !candidate->path || strcmp(candidate->path, path) ||
                g_strcmp0(candidate->definition_usr, row->definition_usr))
                continue;
            if (match && (g_strcmp0(match->path, candidate->path) || match->begin != candidate->begin))
            {
                row->definition_note = "Multiple project definitions";
                return;
            }
            match = candidate;
            match_report = probe;
        }
    }
    if (match)
        class_use_definition(job->report, row, match_report, match, data_member);
}

/* EN: Upgrade unresolved member targets in job's report using its immutable project scope and cancel.
 * RU: Уточняет положения неразрешённых членов в отчёте job по снимку проекта и с отменой cancel. */
static void class_find_project_definitions(ClassJob *job, GCancellable *cancel)
{
    if (!job->scope->calls)
        return;
    ClassDefinitionSearch search = {
        .reports = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)insight_class_report_free),
        .members = g_hash_table_new(g_str_hash, g_str_equal)
    };
    for (guint n = 0; n < job->scope->paths->len; n++)
        g_hash_table_add(search.members, g_ptr_array_index(job->scope->paths, n));
    GPtrArray *order[] = {job->report->data_members, job->report->methods, job->report->chains};
    if (job->prefer_methods)
    {
        order[0] = job->report->methods;
        order[1] = job->report->data_members;
    }
    const guint passes = job->member_filter ? 2 : 1;
    for (guint pass = 0; pass < passes; pass++)
        for (guint category = 0; category < G_N_ELEMENTS(order); category++)
            for (guint n = 0; n < order[category]->len && !g_cancellable_is_cancelled(cancel); n++)
            {
                InsightClassRow *row = g_ptr_array_index(order[category], n);
                gboolean requested = job->member_filter && strcmp(row->name, job->member_filter) == 0;
                if (!row->has_definition && row->definition_usr && (passes == 1 || requested == (pass == 0)))
                    class_find_definition(job, &search, row, order[category] == job->report->data_members, cancel);
            }
    g_hash_table_unref(search.members);
    g_hash_table_unref(search.reports);
}
