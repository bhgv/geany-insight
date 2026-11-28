/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run explicit rename proof collection off the UI thread and discard superseded or cancelled plans.
 * RU: Выполняет сбор доказательств переименования вне UI-потока и отбрасывает устаревшие или отменённые планы. */

/* EN: Free worker-owned data and any unpublished batch after GTask completion.
 * RU: Освобождает принадлежащие работнику data и неопубликованный пакет после завершения GTask. */
static void rename_job_free(gpointer data)
{
    RenameJob *job = data;
    insight_rename_batch_free(job->batch);
    g_free(job);
}

/* EN: Prepare data's batch in task under cancel; source is unused, error or TRUE is returned through GTask.
 * RU: Готовит пакет data в task с cancel; source не используется, ошибка либо TRUE возвращаются через GTask. */
static void rename_worker(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    (void)source;
    RenameJob *job = data;
    GError *error = NULL;
    if (insight_rename_prepare(job->batch, cancel, &error))
        g_task_return_boolean(task, TRUE);
    else
        g_task_return_error(task, error);
}

/* EN: Deliver result to object window only if still live and current; data is unused, no source changes occur.
 * RU: Доставляет result окну object лишь если оно живо и актуально; data не используется, исходники не меняются. */
static void rename_done(GObject *object, GAsyncResult *result, gpointer data)
{
    (void)data;
    RenameView *view = g_object_get_data(object, RENAME_STATE);
    RenameJob *job = g_task_get_task_data(G_TASK(result));
    GError *error = NULL;
    gboolean valid = g_task_propagate_boolean(G_TASK(result), &error);
    if (view->closed)
    {
        g_clear_error(&error);
        return;
    }
    view->busy = FALSE;
    g_clear_object(&view->cancel);
    if (valid && job->serial == view->serial)
    {
        insight_rename_batch_free(view->batch);
        view->batch = job->batch;
        job->batch = NULL;
        view->dirty = FALSE;
        rename_populate(view);
    }
    else
        rename_status(view, error ? error->message : "Rename preview superseded. Preview again.");
    g_clear_error(&error);
    rename_controls(view);
}

/* EN: Capture view and launch a bounded cancellable preview; widget is unused, errors preserve all source buffers.
 * RU: Захватывает view и запускает ограниченный отменяемый предпросмотр; widget не используется, ошибки сохраняют все исходники. */
static void rename_preview(GtkWidget *widget, gpointer data)
{
    (void)widget;
    RenameView *view = data;
    if (view->busy)
        return;
    view->dirty = TRUE;
    GError *error = NULL;
    InsightRenameBatch *batch = rename_capture(view, gtk_entry_get_text(GTK_ENTRY(view->name)), &error);
    if (!batch)
    {
        rename_status(view, error ? error->message : "Cannot capture rename scope.");
        g_clear_error(&error);
        rename_controls(view);
        return;
    }
    RenameJob *job = g_new0(RenameJob, 1);
    job->batch = batch;
    job->serial = ++view->serial;
    view->busy = TRUE;
    view->cancel = g_cancellable_new();
    rename_status(view, "Checking compiler bindings before and after rename…");
    rename_controls(view);
    GTask *task = g_task_new(view->window, view->cancel, rename_done, NULL);
    g_task_set_task_data(task, job, rename_job_free);
    g_task_run_in_thread(task, rename_worker);
    g_object_unref(task);
}
