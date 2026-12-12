/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Launch saved language observations and interactive Chromium recording.
 * RU: Запускает сохранённые наблюдения и интерактивную запись Chromium. */

/* EN: Run from entry or add one point from data's inspection form, then replay on the same saved commit.
 * button identifies an observation or a fresh run, and the worker owns the dialog until completion.
 * RU: Запускает программу или добавляет наблюдение из формы data и повторяет на сохранённом коммите.
 * button различает режим, поток удерживает окно до завершения. */
static void run_manual(GtkButton *button, gpointer data)
{
	ManualDebug *view = data;
	if (view->closed || view->cancel)
		return;
	InsightAiAutomatic *job = capture_recipe(view);
	if (!job)
		return;
	GError *error = NULL;
	const gchar *root = view->root ? view->root : view->directory;
	if (!insight_ai_browser_freeze(job, root, TRUE, &error))
	{
		gtk_label_set_text(GTK_LABEL(view->status), error->message);
		g_clear_error(&error);
		insight_ai_automatic_free(job);
		return;
	}
	gboolean observe = g_object_get_data(G_OBJECT(button), "observe") != NULL;
	gboolean changed = !view->job || g_strcmp0(view->job->language, job->language) ||
		g_strcmp0(view->job->executable, job->executable) || g_strcmp0(view->job->build, job->build) ||
		g_strcmp0(view->job->argument_text, job->argument_text) || g_strcmp0(view->job->cwd, job->cwd);
	if (changed || !observe)
		g_ptr_array_set_size(view->steps, 0);
	if (observe)
	{
		const gchar *file = gtk_entry_get_text(GTK_ENTRY(view->source));
		guint line = (guint)gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(view->line));
		if ((!line && !view->steps->len) || (line && !insight_ai_language_relative(file, FALSE)) || view->steps->len >= MANUAL_LIMIT)
		{
			gtk_label_set_text(GTK_LABEL(view->status), insight_tr(view->steps->len >= MANUAL_LIMIT ?
				"Start a fresh run before adding more observations." : "Set a project-relative source and line for the first observation."));
			insight_ai_automatic_free(job);
			return;
		}
		InsightAiObservation *point = g_new0(InsightAiObservation, 1);
		point->path = line ? g_strdup(file) : NULL;
		point->line = line;
		point->frame = (guint)gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(view->frame));
		point->thread = (guint)gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(view->thread));
		point->step = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->action)));
		g_ptr_array_add(view->steps, point);
		if (point->path)
		{
			g_free(view->last_source);
			view->last_source = g_strdup(point->path);
		}
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(view->line), 0);
	}
	else
	{
		g_free(view->last_source);
		view->last_source = g_strdup(job->executable);
	}
	if (view->job)
		insight_ai_automatic_free(view->job);
	view->job = job;
	view->cancel = g_cancellable_new();
	gtk_label_set_text(GTK_LABEL(view->status), insight_tr("Replaying the saved revision in a separate checkout…"));
	manual_controls(view);
	GTask *task = g_task_new(view->dialog, view->cancel, manual_ready, NULL);
	g_task_set_task_data(task, view, NULL);
	g_task_run_in_thread(task, manual_worker);
	g_object_unref(task);
}

/* EN: Pick an output path for data's Chromium recording. button is unused.
 * RU: Выбирает путь записи Chromium для data. button не используется. */
static void record_browser(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	ManualDebug *view = data;
	if (view->closed || view->cancel)
		return;
	if (g_strcmp0(gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->language)), "chromium"))
	{
		gtk_label_set_text(GTK_LABEL(view->status), insight_tr("Select Chromium to record a browser scenario."));
		return;
	}
	GtkWidget *dialog = gtk_file_chooser_dialog_new(insight_tr("Record browser scenario…"),
		GTK_WINDOW(view->dialog), GTK_FILE_CHOOSER_ACTION_SAVE, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Record"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
	gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), "scenario.json");
	if (view->root)
		gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), view->root);
	gchar *path = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT ?
		gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog)) : NULL;
	gtk_widget_destroy(dialog);
	if (!path)
		return;
	gchar *original = g_strdup(gtk_entry_get_text(GTK_ENTRY(view->arguments)));
	gchar **args = NULL;
	GString *options = g_string_new(NULL);
	if (g_shell_parse_argv(original, NULL, &args, NULL))
	{
		for (guint n = 0; args[n]; n++)
		{
			if ((!strcmp(args[n], "--scenario") || !strcmp(args[n], "--record")) && args[n + 1])
			{
				n++;
				continue;
			}
			gchar *quoted = g_shell_quote(args[n]);
			g_string_append_printf(options, "%s ", quoted);
			g_free(quoted);
		}
	}
	gchar *quoted = g_shell_quote(path);
	g_string_append_printf(options, "--record %s", quoted);
	gtk_entry_set_text(GTK_ENTRY(view->arguments), options->str);
	run_manual(GTK_BUTTON(view->run), view);
	gtk_entry_set_text(GTK_ENTRY(view->arguments), original);
	g_string_free(options, TRUE);
	g_strfreev(args);
	g_free(quoted);
	g_free(path);
	g_free(original);
}
