/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Prepare immutable HDL tree snapshots from fresh indexed files, captured unsaved buffers and guarded disk fallback.
 * RU: Готовит неизменяемые снимки HDL-дерева из актуального индекса, несохранённых буферов и защищённого чтения файлов. */
typedef struct {
    gchar *path, *native, *language, *stamp, *text;
    OutlineFile *declarations;
    gint lang, encoding;
    gboolean open;
} HdlCallFile;
typedef struct {
    InsightIndex *base, *calls;
    GHashTable *cached_files;
    GPtrArray *files;
    gchar *query, *identity, *source;
    guint skipped, cached, parsed, live;
    gboolean incoming;
    guint64 epoch, generation;
} HdlCallJob;

/* EN: Release captured file data, including independent parser tags, from data.
 * RU: Освобождает захваченные данные файла из data, включая независимые теги парсера. */
static void hdl_call_file_free(gpointer data)
{
    HdlCallFile *file = data;
    g_free(file->path);
    g_free(file->native);
    g_free(file->language);
    g_free(file->stamp);
    g_free(file->text);
    outline_free(file->declarations);
    g_free(file);
}

/* EN: Release immutable snapshots and request metadata from data after worker/publication completion.
 * RU: Освобождает неизменяемые снимки и метаданные запроса из data после работы/публикации. */
static void hdl_call_job_free(gpointer data)
{
    HdlCallJob *job = data;
    g_clear_pointer(&job->cached_files, g_hash_table_unref);
    insight_index_free(job->base);
    insight_index_free(job->calls);
    g_ptr_array_unref(job->files);
    g_free(job->query);
    g_free(job->identity);
    g_free(job->source);
    g_free(job);
}

/* EN: Populate job's graph for file from a fresh cache or captured/guarded text; cancel stops parsing, FALSE omits unsafe files.
 * RU: Заполняет граф job для file из актуального кэша или захваченного/проверенного текста; cancel прерывает разбор, FALSE исключает небезопасный файл. */
static gboolean hdl_call_file_load(HdlCallJob *job, HdlCallFile *file, GCancellable *cancel)
{
    if (file->open)
    {
        gboolean ok = file->text && hdl_call_rows(job->calls, file->path, file->text,
            file->declarations ? file->declarations->tags : NULL, cancel, NULL);
        if (ok)
            job->live++;
        return ok;
    }
    gchar *before = source_stamp(file->native, file->language, file->encoding);
    const InsightSymbol *coverage = NULL;
    gboolean cached = before && !g_strcmp0(before, file->stamp) &&
        insight_index_query(job->base, "@file", TRUE, NULL, "@file", file->path, 0, &coverage, 1) == 1 &&
        !strcmp(coverage->type, "hdlgraph2");
    if (cached)
    {
        GArray *rows = g_hash_table_lookup(job->cached_files, file->path);
        gboolean ok = rows && insight_index_update(job->calls, file->path, (InsightSymbol *)rows->data, rows->len);
        g_free(before);
        if (ok)
            job->cached++;
        return ok;
    }
    gchar *text = read_disk_source_full(file->path, TRUE, file->encoding, cancel);
    TMSourceFile *parsed = text && file->lang >= 0 ? tm_source_file_new(file->native, file->language) : NULL;
    InsightIndex *scratch = insight_index_new();
    gboolean ok = FALSE;
    if (parsed)
    {
        parsed->lang = file->lang;
        ok = insight_native_parse(scratch, parsed, file->path, text, strlen(text));
        gchar *after = source_stamp(file->native, file->language, file->encoding);
        ok = ok && before && !g_strcmp0(before, after);
        g_free(after);
        if (ok)
            ok = hdl_call_rows(job->calls, file->path, text, parsed->tags_array, cancel, NULL);
        tm_source_file_free(parsed);
    }
    insight_index_free(scratch);
    g_free(before);
    g_free(text);
    if (ok)
        job->parsed++;
    return ok;
}

/* EN: Build immutable graph from data and complete task; source is unused, cancel interrupts work and no GTK access occurs.
 * RU: Строит неизменяемый граф из data и завершает task; source не используется, cancel прерывает работу, обращений к GTK нет. */
static void hdl_call_job_run(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    (void)source;
    HdlCallJob *job = data;
    job->calls = insight_index_new();
    job->cached_files = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, (GDestroyNotify)g_array_unref);
    for (gsize n = 0; n < insight_index_count(job->base) && !g_cancellable_is_cancelled(cancel); n++)
    {
        const InsightSymbol *row = insight_index_at(job->base, n);
        if (strcmp(row->kind, "@call") && strcmp(row->kind, "@file") && strcmp(row->kind, "@hdlfunc"))
            continue;
        GArray *rows = g_hash_table_lookup(job->cached_files, row->path);
        if (!rows)
        {
            rows = g_array_new(FALSE, FALSE, sizeof(InsightSymbol));
            g_hash_table_insert(job->cached_files, (gchar *)row->path, rows);
        }
        g_array_append_val(rows, *row);
    }

    for (guint n = 0; n < job->files->len && !g_cancellable_is_cancelled(cancel); n++)
    {
        if (!hdl_call_file_load(job, g_ptr_array_index(job->files, n), cancel))
            job->skipped++;
        if (insight_index_count(job->calls) > 250000)
        {
            g_task_return_boolean(task, FALSE);
            return;
        }
    }
    g_task_return_boolean(task, !g_cancellable_is_cancelled(cancel));
}

/* EN: Publish current result, ignoring stale epoch/generation; source/unused are unused and the tree owns a snapshot reference.
 * RU: Публикует актуальный result, игнорируя старые epoch/generation; source/unused не используются, дерево получает ссылку на снимок. */
static void hdl_call_job_done(GObject *source, GAsyncResult *result, gpointer unused)
{
    (void)source;
    (void)unused;
    HdlCallJob *job = g_task_get_task_data(G_TASK(result));
    gboolean ok = g_task_propagate_boolean(G_TASK(result), NULL);
    if (!wb.alive || job->epoch != workbench_epoch || job->generation != wb.usage_generation)
        return;
    g_clear_object(&wb.search_worker);
    if (!ok)
    {
        set_usage_status("Cannot prepare bounded HDL call snapshot");
        return;
    }
    insight_relation_tree_hdl_calls(wb.relation_tree, job->calls, job->identity, job->query, job->incoming, job->source);
    insight_relation_tree_filter(wb.relation_tree, gtk_entry_get_text(GTK_ENTRY(wb.relation_filter_entry)));
    gchar *status = g_strdup_printf(insight_tr("HDL lexical tree: %u indexed, %u live, %u parsed, %u skipped; lexical candidates"),
        job->cached, job->live, job->parsed, job->skipped);
    set_usage_status(status);
    g_free(status);
    if (g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(wb.relation_stack)), "routes"))
        gtk_stack_set_visible_child_name(GTK_STACK(wb.relation_stack),
            gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(wb.relation_graph_toggle)) ? "treegraph" : "tree");
}

/* EN: Capture one supported HDL path into job once using seen; bytes caps live text, excess files count as skipped, never substituted from disk.
 * RU: Захватывает HDL path в job один раз через seen; bytes ограничивает живой текст, лишние файлы считаются пропущенными без подмены диском. */
static void hdl_call_capture(HdlCallJob *job, const gchar *path, GHashTable *seen, gsize *bytes)
{
    if (!path || g_hash_table_contains(seen, path))
        return;
    GeanyDocument *doc = document_find_by_filename(path);
    GeanyFiletype *ft = doc ? doc->file_type : filetypes_detect_from_extension(path);
    const gchar *stamp = g_hash_table_lookup(wb.file_stamps, path);
    const gchar *dot = strrchr(path, '.');
    gboolean include = dot && !g_ascii_strcasecmp(dot, ".inc");
    const gchar *inferred = include ? insight_workbench_include_language(path) : NULL;
    if (!doc && inferred)
        ft = filetypes_lookup_by_name(inferred);
    else if (!doc && stamp && (include || !ft || ft->id == GEANY_FILETYPES_NONE))
    {
        const gchar *colon = strchr(stamp, ':');
        gchar *name = colon ? g_strndup(stamp, colon - stamp) : NULL;
        GeanyFiletype *cached = name ? filetypes_lookup_by_name(name) : NULL;
        if (cached)
            ft = cached;
        g_free(name);
    }
    InsightCodeDialect dialect;
    if (!source_dialect(ft, &dialect) || dialect != INSIGHT_CODE_VERILOG)
        return;
    if (job->files->len == 4096)
    {
        job->skipped++;
        g_hash_table_add(seen, g_strdup(path));
        return;
    }
    filetypes_load_config(ft->id, FALSE);
    HdlCallFile *file = g_new0(HdlCallFile, 1);
    file->path = g_strdup(path);
    file->native = utils_get_locale_from_utf8(path);
    file->language = g_strdup(ft->name);
    file->lang = ft->lang;
    file->encoding = file_prefs.default_open_encoding;
    file->stamp = g_strdup(stamp);
    file->open = doc != NULL;
    if (doc)
    {
        gint length = sci_get_length(doc->editor->sci);
        if (length >= 0 && length <= 2 * 1024 * 1024 && *bytes + length <= 32u * 1024u * 1024u)
        {
            file->text = sci_get_contents(doc->editor->sci, length + 1);
            if (memchr(file->text, 0, length) || !g_utf8_validate(file->text, length, NULL))
                g_clear_pointer(&file->text, g_free);
            else
            {
                *bytes += length;
                document_update_tags(doc);
                file->declarations = outline_capture(doc->tm_file, path);
            }
        }
    }
    g_ptr_array_add(job->files, file);
    g_hash_table_add(seen, g_strdup(file->path));
}

/* EN: Schedule a project HDL tree for query/incoming, retaining selected definition identity through drill-down/history.
 * RU: Планирует HDL-дерево проекта для query/incoming, сохраняя выбранное определение при переходах и истории. */
static void hdl_call_tree(const gchar *query, gboolean incoming)
{
    if (!query || !*query || strlen(query) > 1024 || !g_utf8_validate(query, -1, NULL))
    {
        set_usage_status("Enter a symbol for Relations");
        return;
    }
    HdlCallJob *job = g_new0(HdlCallJob, 1);
    job->base = insight_index_ref(wb.disk_calls);
    job->files = g_ptr_array_new_with_free_func(hdl_call_file_free);
    job->query = g_strdup(query);
    job->incoming = incoming;
    job->epoch = workbench_epoch;
    job->generation = wb.usage_generation;
    gboolean fixed = g_object_steal_data(G_OBJECT(wb.usage_entry), "insight-semantic-restore") != NULL;
    job->identity = g_object_steal_data(G_OBJECT(wb.usage_entry), "insight-semantic-usr");
    job->source = g_object_steal_data(G_OBJECT(wb.usage_entry), "insight-semantic-source");
    GeanyDocument *doc = document_get_current();
    if (!fixed && DOC_VALID(doc) && doc->file_name)
    {
        g_clear_pointer(&job->identity, g_free);
        g_clear_pointer(&job->source, g_free);
        document_update_tags(doc);
        InsightCodeDialect dialect;
        gboolean hdl = source_dialect(doc->file_type, &dialect) && dialect == INSIGHT_CODE_VERILOG;
        TMTag *tag = hdl ? relation_enclosing_function(doc) : NULL;
        if (tag && !strcmp(tag->name, query))
            job->identity = insight_hdl_function_id(doc->file_name, tag->name, tag->scope, tag->line);
        job->source = g_strdup(doc->file_name);
    }
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    gsize bytes = 0;
    for (guint n = 0; n < wb.files->len; n++)
        hdl_call_capture(job, g_ptr_array_index(wb.files, n), seen, &bytes);
    for (guint n = 0; n < documents_array->len; n++)
    {
        GeanyDocument *open = g_ptr_array_index(documents_array, n);
        if (DOC_VALID(open))
            hdl_call_capture(job, open->file_name, seen, &bytes);
    }
    g_hash_table_unref(seen);
    wb.search_worker = g_cancellable_new();
    GTask *task = g_task_new(NULL, wb.search_worker, hdl_call_job_done, NULL);
    g_task_set_task_data(task, job, hdl_call_job_free);
    g_task_run_in_thread(task, hdl_call_job_run);
    g_object_unref(task);
    set_usage_status("Preparing HDL lexical call snapshot…");
}
