/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Analyze immutable class requests in workers and reject superseded or changed-source reports before publication.
 * RU: Анализирует неизменяемые запросы классов в работниках и отвергает устаревшие либо изменённые снимки до публикации. */

/* EN: Release worker job data and any unpublished report, source mappings and path list.
 * RU: Освобождает задачу data и неопубликованный отчёт, отображения исходников и список путей. */
static void class_job_free(gpointer data)
{
    ClassJob *job = data;
    insight_class_report_free(job->report);
    g_free(job->origin);
    g_free(job->query);
    g_free(job->root);
    g_free(job->resources);
    g_free(job->member_filter);
    g_hash_table_unref(job->inputs);
    g_ptr_array_unref(job->paths);
    g_clear_pointer(&job->scope, insight_report_snapshot_unref);
    g_free(job);
}

/* EN: Load closed Python paths and analyze data under cancel, returning report readiness/error through task; object is unused.
 * RU: Загружает закрытые пути Python и анализирует data с cancel, возвращая готовность/error через task; object не используется. */
static void class_worker(GTask *task, gpointer object, gpointer data, GCancellable *cancel)
{
    (void)object;
    ClassJob *job = data;
    GError *error = NULL;
    gsize bytes = 0;
    for (guint n = 0; n < job->paths->len; n++)
    {
        const gchar *path = g_ptr_array_index(job->paths, n);
        const gchar *text = g_hash_table_lookup(job->inputs, path);
        if (!text)
        {
            gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, &error);
            gchar *loaded = native ? insight_replace_read(native, cancel, &error) : NULL;
            g_free(native);
            if (!loaded)
                goto failed;
            g_hash_table_insert(job->inputs, g_strdup(path), loaded);
            text = loaded;
        }
        bytes += strlen(text);
        if (bytes > 16u * 1024u * 1024u)
        {
            g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Class inspection source snapshots exceed 16 MiB");
            goto failed;
        }
    }
    if (job->python)
        job->report = insight_python_class_report(job->inputs, job->origin, job->root, job->query, job->caret, cancel, &error);
    else
    {
        const gchar *text = g_hash_table_lookup(job->inputs, job->origin);
        job->report = insight_clang_class_report(job->origin, text, job->root, job->resources, job->inputs,
            job->query, job->caret, cancel, &error);
        if (job->report && job->scope)
            class_find_project_definitions(job, cancel);
    }
    if (job->report && cancel && g_cancellable_set_error_if_cancelled(cancel, &error))
        goto failed;
    if (job->report)
        g_task_return_boolean(task, TRUE);
    else
    {
failed:
        if (!error)
            g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "Class inspection could not produce a report");
        g_task_return_error(task, error);
    }
}

/* EN: Publish result to still-current object window after input/dependency checks; data is unused and closing the window discards the result.
 * RU: Публикует result в актуальное окно object после проверок входа/зависимостей; data не используется, закрытие отбрасывает результат. */
static void class_done(GObject *object, GAsyncResult *result, gpointer data)
{
    (void)data;
    ClassView *view = g_object_get_data(object, CLASS_STATE);
    ClassJob *job = g_task_get_task_data(G_TASK(result));
    GError *error = NULL;
    gboolean valid = g_task_propagate_boolean(G_TASK(result), &error);
    if (view->closed)
    {
        g_clear_error(&error);
        return;
    }
    view->busy = FALSE;
    g_clear_object(&view->cancel);
    valid &= view->serial == job->serial && !g_strcmp0(view->project, app->project ? app->project->file_name : NULL);
    if (valid)
        valid = insight_class_report_fresh(job->report, &error) && class_sources_fresh(job->inputs, &error) &&
            class_sources_fresh(job->report->sources, &error);
    if (valid)
    {
        view->setting = TRUE;
        view->selected = NULL;
        gtk_tree_store_clear(view->tree);
        for (guint n = 0; n < G_N_ELEMENTS(view->lists); n++)
            if (view->lists[n])
                gtk_list_store_clear(view->lists[n]);
        insight_class_report_free(view->report);
        view->report = job->report;
        job->report = NULL;
        if (view->inputs)
            g_hash_table_unref(view->inputs);
        view->inputs = g_hash_table_ref(job->inputs);
        view->dirty = FALSE;
        view->setting = FALSE;
        class_populate(view);
    }
    else
        class_status(view, error ? error->message : "Class inspection superseded. Inspect / Refresh again.");
    g_clear_error(&error);
    class_controls(view);
}

/* EN: Retry the active class query in view once its indexing wait timer fires.
 * RU: Повторяет активный запрос класса из view после ожидания индексации. */
static gboolean class_retry(gpointer data)
{
    ClassView *view = data;
    view->retry_source = 0;
    class_inspect(NULL, view);
    return G_SOURCE_REMOVE;
}

/* EN: Capture and asynchronously inspect view's query; widget is unused, failures leave every source and previous report untouched.
 * RU: Захватывает и асинхронно исследует запрос view; widget не используется, ошибки сохраняют все исходники и предыдущий отчёт. */
static void class_inspect(GtkWidget *widget, gpointer data)
{
    (void)widget;
    ClassView *view = data;
    if (view->closed || view->busy || view->retry_source)
        return;
    view->dirty = TRUE;
    ClassJob *job = g_new0(ClassJob, 1);
    job->paths = g_ptr_array_new_with_free_func(g_free);
    job->inputs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    GError *error = NULL;
    if (!class_capture(view, job, &error))
    {
        if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_BUSY) && g_get_monotonic_time() < view->retry_until)
        {
            view->retry_source = g_timeout_add(200, class_retry, view);
            class_status(view, "Waiting for project indexing before inspecting the class…");
        }
        else
        {
            view->retry_until = 0;
            class_status(view, error ? error->message : "Cannot capture the class source scope");
        }
        g_clear_error(&error);
        class_job_free(job);
        g_clear_error(&error);
        class_controls(view);
        return;
    }
    view->retry_until = 0;
    job->serial = ++view->serial;
    view->busy = TRUE;
    view->cancel = g_cancellable_new();
    class_status(view, view->python ? "Indexing captured Python classes and computing C3/MRO…" : "Inspecting C++ bases, member lookup, overrides and friends with Clang…");
    class_controls(view);
    GTask *task = g_task_new(view->window, view->cancel, class_done, NULL);
    g_task_set_task_data(task, job, class_job_free);
    g_task_run_in_thread(task, class_worker);
    g_object_unref(task);
}
