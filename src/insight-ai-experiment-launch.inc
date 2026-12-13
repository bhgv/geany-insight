/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Launch the project assistant with an isolated workspace and save its answer there.
 * RU: Запускает помощника в изолированной рабочей копии и сохраняет ответ внутри неё. */

/* EN: Check whether a still targets the active project and its original root.
 * RU: Проверяет, что a по-прежнему относится к активному проекту и его исходной папке. */
static gboolean assistant_project_matches(Assistant *a)
{
	gchar *root = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(a->project_file, app->project->file_name) &&
		!g_strcmp0(root, a->project_root);
	g_free(root);
	return same;
}

/* EN: Validate and commit a's generated files in its private branch and open the saved review.
 * RU: Проверяет, коммитит исходники a в закрытой ветке и открывает сохранённый просмотр. */
static void commit_ai_experiment(Assistant *a)
{
	if (!a->response || !a->response->files || !a->response->files->len)
	{
		status(a, "The AI returned no source changes for the experiment.");
		return;
	}
	if (!assistant_project_matches(a))
	{
		status(a, "Reopen the original project to continue the AI experiment.");
		return;
	}
	GError *error = NULL;
	gboolean ok = insight_ai_experiment_apply(a->workspace_directory, a->workspace_experiment,
		a->workspace_root, a->experiment_base, active_question(a), a->response->explanation,
		a->response->files, a->experiment_settings, &error);
	if (ok)
	{
		insight_ai_experiment_show(main_widgets.window, a->project_file, a->project_root,
			a->workspace_directory, a->workspace_experiment, a->experiment_checks);
		gtk_widget_destroy(a->window);
	}
	else
	{
		status(a, error ? error->message : "Could not commit the AI experiment.");
		g_clear_error(&error);
	}
}

/* EN: Save request's alternative source plans in branches of a and show their common comparison.
 * RU: Сохраняет варианты исходников request в ветках a и показывает общую таблицу сравнения. */
static gboolean commit_ai_variants(Assistant *a, Request *request)
{
	if (!assistant_project_matches(a))
	{
		status(a, "Reopen the original project to continue the AI experiment.");
		controls(a);
		return TRUE;
	}
	insight_ai_variants_show(a->project_file, a->project_root, a->workspace_directory,
		a->workspace_experiment, a->experiment_base, request->question, request->variants,
		a->experiment_settings, a->experiment_checks);
	gtk_widget_destroy(a->window);
	return TRUE;
}

/* EN: Confirm a new experiment for context, question and origin under parent, capturing the project identity.
 * RU: Подтверждает новый эксперимент с context, question и origin в parent, запоминая текущий проект. */
static void start_ai_experiment(GtkWidget *parent, const gchar *context, const gchar *question, const gchar *origin)
{
	if (!app->project)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Open a project to use experiments."));
		return;
	}
	gchar *project = g_strdup(app->project->file_name);
	gchar *root = project_get_base_path();
	if (!root)
	{
		g_free(project);
		return;
	}
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("AI in an experiment…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Open AI assistant"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-experiment-start");
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gtk_container_set_border_width(GTK_CONTAINER(box), 10);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr("The assistant uses the saved project snapshot.")), FALSE, FALSE, 4);
	GtkWidget *name = gtk_entry_new();
	gtk_widget_set_name(name, "insight-ai-experiment-name");
	gtk_entry_set_text(GTK_ENTRY(name), insight_tr("AI experiment"));
	gtk_entry_set_max_length(GTK_ENTRY(name), 96);
	gtk_entry_set_activates_default(GTK_ENTRY(name), TRUE);
	gtk_box_pack_start(GTK_BOX(box), name, FALSE, FALSE, 4);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr("Number of AI variants from the same snapshot")),
		FALSE, FALSE, 4);
	GtkWidget *variants = gtk_spin_button_new_with_range(1, 4, 1);
	gtk_widget_set_name(variants, "insight-ai-experiment-variants");
	gtk_widget_set_tooltip_text(variants, insight_tr("Variant comparison uses the test command, or the build command if no test is set."));
	gtk_box_pack_start(GTK_BOX(box), variants, FALSE, FALSE, 4);
	GtkWidget *run = gtk_check_button_new_with_label(insight_tr("Run configured checks after saving the AI changes"));
	gboolean commands = FALSE;
	GKeyFile *settings = g_key_file_new();
	for (guint n = 0; n < 2; n++)
	{
		gchar *subdir = NULL;
		gchar *command = insight_experiment_configured_command(n, root, &subdir);
		if (command && *command)
		{
			if (!commands)
				gtk_box_pack_start(GTK_BOX(box), run, FALSE, FALSE, 4);
			commands = TRUE;
			gchar *command_key = g_strdup_printf("command-%u", n);
			gchar *subdir_key = g_strdup_printf("subdir-%u", n);
			g_key_file_set_string(settings, "checks", command_key, command);
			g_key_file_set_string(settings, "checks", subdir_key, subdir);
			g_free(command_key);
			g_free(subdir_key);
			GtkWidget *label = gtk_label_new(command);
			gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
			gtk_label_set_selectable(GTK_LABEL(label), TRUE);
			gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 2);
		}
		g_free(command);
		g_free(subdir);
	}
	g_object_ref_sink(run);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(run), commands);
	gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	gtk_widget_show_all(dialog);
	gint response = gtk_dialog_run(GTK_DIALOG(dialog));
	gchar *branch_name = g_strdup(gtk_entry_get_text(GTK_ENTRY(name)));
	gboolean check = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(run));
	guint count = (guint)gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(variants));
	gtk_widget_destroy(dialog);
	g_object_unref(run);
	gchar *active_root = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(project, app->project->file_name) && !g_strcmp0(root, active_root);
	g_free(active_root);
	if (response == GTK_RESPONSE_ACCEPT && same)
	{
		gchar *directory = insight_project_db_history_path(app->configdir, project);
		insight_project_git_flush();
		gchar *id = insight_experiment_create(directory, *g_strstrip(branch_name) ? branch_name : insight_tr("AI experiment"));
		gchar *tree = insight_experiment_worktree(directory, id, FALSE);
		if (tree)
		{
			GtkWidget *window = open_project_assistant(INSIGHT_AI_EDIT_PROJECT, context, question, origin);
			Assistant *a = g_object_get_data(G_OBJECT(window), STATE);
			a->ai_experiment = TRUE;
			a->experiment_checks = check;
			a->experiment_variants = count;
			a->experiment_settings = g_key_file_ref(settings);
			a->workspace_directory = g_strdup(directory);
			a->workspace_experiment = g_strdup(id);
			a->workspace_root = g_build_filename(tree, "files", NULL);
			a->experiment_base = insight_experiment_tip(directory, id);
			g_mkdir_with_parents(a->workspace_root, 0700);
			insight_ai_search_results_scope(a->search_results, a->workspace_root, id, NULL);
			gtk_widget_set_name(window, "insight-ai-experiment-assistant");
			gtk_window_set_title(GTK_WINDOW(window), insight_tr("AI in an experiment…"));
			gtk_widget_hide(a->to_experiment);
			gtk_widget_hide(a->attach);
			status(a, "Generated changes will be saved in the experiment when the answer arrives.");
		}
		else
			ui_set_statusbar(TRUE, "%s", insight_tr("Could not create the experiment from local Git history."));
		g_free(tree);
		g_free(id);
		g_free(directory);
	}
	g_key_file_unref(settings);
	g_free(branch_name);
	g_free(project);
	g_free(root);
}

/* EN: Copy data's current request and diagnostic/source context to a new AI branch. button is unused.
 * RU: Копирует запрос и контекст диагностики или исходника из data в новую ветку ИИ. button не используется. */
static void continue_in_experiment(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	Assistant *a = data;
	if (a->closed || a->busy || !assistant_project_matches(a))
		return;
	gchar *question = insight_ai_console_prompt(a->question);
	gchar *context = text(a->context);
	gchar *origin = g_strdup(a->location);
	gchar *prompt = *question ? g_strdup(question) : g_strdup(active_question(a));
	GtkWidget *window = g_object_ref(a->window);
	start_ai_experiment(window, context, prompt, origin);
	g_object_unref(window);
	g_free(prompt);
	g_free(origin);
	g_free(context);
	g_free(question);
}

/* EN: Launch the isolated project assistant with the selected source or current file as context.
 * RU: Запускает изолированного помощника с выделением или текущим исходником как контекстом. */
void insight_ai_open_experiment(void)
{
	GeanyDocument *doc = document_get_current();
	gchar *root = app->project ? project_get_base_path() : NULL;
	gchar *relative = root && DOC_VALID(doc) && doc->file_name ?
		insight_ai_workspace_relative(root, doc->file_name) : NULL;
	gchar *context = NULL;
	if (relative)
	{
		gchar *selection = sci_get_selection_contents(doc->editor->sci);
		gchar *excerpt = selection ? g_utf8_substring(selection, 0, MIN(4000, g_utf8_strlen(selection, -1))) : NULL;
		context = g_strdup_printf("%s:%d\n%s", relative, sci_get_current_line(doc->editor->sci) + 1,
			excerpt ? excerpt : "");
		g_free(selection);
		g_free(excerpt);
	}
	start_ai_experiment(main_widgets.window, context, NULL, relative ? doc->file_name : NULL);
	g_free(context);
	g_free(relative);
	g_free(root);
}

/* EN: Open an isolated assistant with trace rows as context and an editable investigation request.
 * RU: Открывает изолированного помощника с трассой context и редактируемым запросом на разбор. */
void insight_ai_open_trace_experiment(const gchar *context)
{
	start_ai_experiment(main_widgets.window, context,
		insight_tr("Find the first failing invariant in this trace, explain the cause, and propose a fix and a regression check."), NULL);
}
