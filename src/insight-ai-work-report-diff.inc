/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Open bounded, immutable Git snapshots of a report row in the native read-only comparison.
 * RU: Открывает ограниченные неизменяемые снимки Git для строки отчёта в нативном сравнении. */

enum { REPORT_DIFF_LIMIT = 1024 * 1024 };

typedef struct
{
	gchar *directory, *path, *scope, *revisions[2], *text[2];
	gboolean journal;
} ReportDiff;

/* EN: Free diff request and its two optional snapshots.
 * RU: Освобождает запрос diff и два необязательных снимка. */
static void report_diff_free(gpointer diff)
{
	ReportDiff *job = diff;
	g_free(job->directory);
	g_free(job->path);
	g_free(job->scope);
	for (guint n = 0; n < G_N_ELEMENTS(job->text); n++)
	{
		g_free(job->revisions[n]);
		g_free(job->text[n]);
	}
	g_free(job);
}

/* EN: Read job's side from the private Git store, accepting an absent revision. cancel interrupts the read.
 * Return FALSE for unavailable snapshots, non-text blobs or text above the editor comparison limit.
 * RU: Читает сторону side из закрытого Git для job, допуская отсутствующую версию. cancel прерывает чтение.
 * Возвращает FALSE при недоступном, двоичном или слишком большом снимке. */
static gboolean report_read_snapshot(ReportDiff *job, guint side, GCancellable *cancel)
{
	if (!job->revisions[side])
		return TRUE;
	gchar *object = g_strconcat(job->revisions[side], ":files/", job->path, NULL);
	const gchar *args[] = {"cat-file", "blob", object, NULL};
	GSubprocess *child = insight_private_git_spawn(job->directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	g_free(object);
	if (!child)
		return FALSE;

	gchar *text = g_malloc(REPORT_DIFF_LIMIT + 2);
	gsize length = 0;
	gboolean read = g_input_stream_read_all(g_subprocess_get_stdout_pipe(child), text,
		REPORT_DIFF_LIMIT + 1, &length, cancel, NULL);
	if (!read || length > REPORT_DIFF_LIMIT)
		g_subprocess_force_exit(child);
	gboolean ok = g_subprocess_wait_check(child, NULL, NULL) && read && length <= REPORT_DIFF_LIMIT &&
		!memchr(text, 0, length) && g_utf8_validate(text, length, NULL);
	g_object_unref(child);
	if (ok)
	{
		text[length] = '\0';
		job->text[side] = text;
	}
	else
		g_free(text);
	return ok;
}

/* EN: Load the two versions in data for task, honoring cancel. object is unused.
 * RU: Загружает две версии из data для task с отменой cancel. object не используется. */
static void report_diff_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	ReportDiff *job = data;
	g_task_return_boolean(task, report_read_snapshot(job, 0, cancel) && report_read_snapshot(job, 1, cancel));
}

/* EN: Return the activity for report's selected named file. Optionally duplicate its path into relative.
 * RU: Возвращает сведения о выбранном именованном файле отчёта view. При relative копирует туда путь. */
static const ReportFileActivity *report_selected_activity(WorkReport *view, gchar **relative)
{
	GtkTreeModel *model;
	GtkTreeIter row;
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->file_list));
	if (!gtk_tree_selection_get_selected(selection, &model, &row))
		return NULL;
	gchar *path;
	gtk_tree_model_get(model, &row, 4, &path, -1);
	GHashTable *files = view->file_day ? view->file_day->files : view->files;
	const ReportFileActivity *activity = path && *path ? g_hash_table_lookup(files, path) : NULL;
	if (relative && activity)
		*relative = path;
	else
		g_free(path);
	return activity;
}

/* EN: Update view's comparison commands for the selected file and available history.
 * RU: Обновляет команды сравнения view по выбранному файлу и доступной истории. */
static void report_diff_controls(WorkReport *view)
{
	gboolean enabled = !view->diff_busy && view->rows && report_selected_activity(view, NULL) != NULL;
	gtk_widget_set_sensitive(view->compare_latest, enabled);
	gtk_widget_set_sensitive(view->compare_period, enabled && !view->project_truncated);
	gtk_widget_set_tooltip_text(view->compare_period, view->project_truncated ?
		insight_tr("The project history limit prevents a complete period comparison.") : NULL);
}

/* EN: Present completed result for object's report if it is still open. data is unused.
 * RU: Показывает result для окна отчёта object, если оно ещё открыто. data не используется. */
static void report_diff_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	WorkReport *view = g_object_get_data(object, "work-report");
	gboolean ok = g_task_propagate_boolean(G_TASK(result), NULL);
	if (view->closed)
		return;
	view->diff_busy = FALSE;
	report_diff_controls(view);
	ReportDiff *job = g_task_get_task_data(G_TASK(result));
	gtk_label_set_text(GTK_LABEL(job->journal ? view->journal_status : view->file_status), insight_tr(ok ? "" :
		"Could not compare the saved snapshots. Only available UTF-8 files up to 1 MiB are supported."));
	if (ok)
	{
		GtkWidget *diff = insight_diff_show_project_history(view->window, job->path,
			job->text[0], job->text[1], job->scope);
		gchar *path = view->root ? g_build_filename(view->root, job->path, NULL) : NULL;
		insight_source_variants_attach(diff, view->directory, path, job->text[0], job->text[1],
			job->revisions[0], job->revisions[1]);
		g_free(path);
	}
}

/* EN: Start a comparison for path in view, with optional before/after Git versions and a scope caption.
 * journal routes feedback to the journal. An active comparison is allowed to finish first.
 * RU: Сравнивает path из view по необязательным версиям before/after с подписью scope.
 * journal направляет сообщения в журнал. Уже начатое сравнение завершается первым. */
static void report_start_diff(WorkReport *view, const gchar *path, const gchar *before,
	const gchar *after, const gchar *scope, gboolean journal)
{
	if (view->diff_busy)
		return;
	ReportDiff *job = g_new0(ReportDiff, 1);
	job->path = g_strdup(path);
	job->directory = g_strdup(view->directory);
	job->scope = g_strdup(scope);
	job->revisions[0] = g_strdup(before);
	job->revisions[1] = g_strdup(after);
	job->journal = journal;
	view->diff_busy = TRUE;
	report_diff_controls(view);
	gtk_label_set_text(GTK_LABEL(journal ? view->journal_status : view->file_status),
		insight_tr("Reading saved snapshots…"));
	GTask *task = g_task_new(view->window, view->cancel, report_diff_ready, NULL);
	g_task_set_task_data(task, job, report_diff_free);
	g_task_run_in_thread(task, report_diff_worker);
	g_object_unref(task);
}

/* EN: Compare the selected file from data. button selects whole period or last operation.
 * RU: Сравнивает выбранный файл из data. button задаёт весь период или последнюю операцию. */
static void report_compare(GtkWidget *button, gpointer data)
{
	WorkReport *view = data;
	gboolean last = button == view->compare_latest;
	gchar *relative = NULL;
	const ReportFileActivity *activity = report_selected_activity(view, &relative);
	if (activity && (last || !view->project_truncated))
	{
		const gchar *range = view->file_day ? view->file_day->date : view->range;
		gchar *scope = last ? g_strdup_printf("%s\n%s", insight_tr("Last recorded change"), range) : g_strdup(range);
		report_start_diff(view, relative, last ? activity->last_before : activity->before,
			activity->after, scope, FALSE);
		g_free(scope);
	}
	g_free(relative);
}

/* EN: Refresh data's report comparison controls on selection changes. selection is unused.
 * RU: Обновляет команды сравнения отчёта data при смене строки. selection не используется. */
static void report_file_selection(G_GNUC_UNUSED GtkTreeSelection *selection, gpointer data)
{
	report_diff_controls(data);
}
