/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Add manual debugger and saved-run actions to the project AI console.
 * RU: Добавляет к консоли ИИ ручную отладку и сохранённые запуски. */

/* EN: Open a manual language debugger from the project assistant on its saved revision. button is unused.
 * RU: Открывает ручной отладчик языка на сохранённой версии проекта помощника. button не используется. */
static void console_language_debug(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	Assistant *a = data;
	if (a->busy || a->search_only || !app->project || g_strcmp0(a->project_file, app->project->file_name))
		return;
	gchar *root = project_get_base_path();
	gchar *directory = insight_project_db_history_path(app->configdir, a->project_file);
	if (!root)
	{
		g_free(directory);
		return;
	}
	insight_project_git_flush();
	gchar *commit = insight_experiment_tip(directory, a->workspace_experiment);
	if (commit)
	{
		GeanyDocument *doc = document_get_current();
		const gchar *filename = a->location ? a->location : DOC_VALID(doc) ? doc->file_name : NULL;
		gchar *entry = filename && insight_ai_language_backend(filename) ?
			insight_ai_workspace_relative(root, filename) : NULL;
		gchar *cwd = NULL;
		gchar *build = custom_build_slot(0) ? insight_experiment_configured_command(0, root, &cwd) : NULL;
		const gchar *backend = insight_ai_language_backend(entry);
		if (!build && backend && g_strcmp0(backend, "swift"))
		{
			GKeyFile *recipe = npm_recipe(gtk_entry_get_text(GTK_ENTRY(a->python)), root, entry);
			if (recipe)
			{
				build = g_key_file_get_string(recipe, "recipe", "build", NULL);
				g_free(cwd);
				cwd = g_key_file_get_string(recipe, "recipe", "cwd", NULL);
				g_key_file_unref(recipe);
			}
		}
		insight_ai_language_debug(GTK_WIDGET(assistant_parent(a)), directory, commit, entry, build, cwd, NULL);
		g_free(cwd);
		g_free(build);
		g_free(entry);
	}
	else
		status(a, "Save the project sources before opening the debugger.");
	g_free(commit);
	g_free(directory);
	g_free(root);
}

/* EN: Open the project's saved automatic runs from assistant data. button is unused.
 * RU: Открывает сохранённые запуски проекта помощника data. button не используется. */
static void console_automatic_history(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	Assistant *a = data;
	if (!app->project || g_strcmp0(a->project_file, app->project->file_name))
		return;
	gchar *root = project_get_base_path();
	gchar *directory = insight_project_db_history_path(app->configdir, a->project_file);
	if (root && directory)
		insight_ai_automatic_catalog(a->window, a->project_file, root, directory);
	g_free(root);
	g_free(directory);
}

/* EN: Add a separate saved-code debugger action to a's project assistant.
 * RU: Добавляет к помощнику проекта a запуск отладчика на сохранённой версии. */
static void add_console_language_debug(Assistant *a)
{
	GtkWidget *button = gtk_button_new_with_label(insight_tr("Debug Swift / JS / TS / Web…"));
	gtk_widget_set_name(button, "insight-ai-console-language-debug");
	gtk_box_pack_start(GTK_BOX(gtk_widget_get_parent(a->send)), button, FALSE, FALSE, 0);
	g_signal_connect(button, "clicked", G_CALLBACK(console_language_debug), a);
	g_object_set_data(G_OBJECT(a->window), "insight-language-debug-button", button);
	gtk_widget_show(button);
	GtkWidget *history = gtk_button_new_with_label(insight_tr("Saved AI runs…"));
	gtk_widget_set_name(history, "insight-ai-automatic-catalog");
	gtk_box_pack_start(GTK_BOX(gtk_widget_get_parent(a->send)), history, FALSE, FALSE, 0);
	g_signal_connect(history, "clicked", G_CALLBACK(console_automatic_history), a);
	gtk_widget_show(history);
}
