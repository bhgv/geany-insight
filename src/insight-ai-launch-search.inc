/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Project and search assistant launchers and menu registration.
 * RU: Запуск помощников проекта и поиска, регистрация команд меню. */

/* EN: Launch the project assistant in mode with editable prompt and default context.
 * RU: Запускает помощника проекта в mode с редактируемым запросом и исходным контекстом. */
void insight_ai_open_source_generator(InsightAiSourceMode mode)
{
 open_project_assistant(mode,NULL,NULL,NULL);
}

/* EN: Open project editing with the selection's origin, context and editable question.
 * RU: Открывает правку проекта с origin выделения, context и редактируемым question. */
void insight_ai_open_project_selection(const gchar *origin,const gchar *context,const gchar *question)
{
 open_project_assistant(INSIGHT_AI_EDIT_PROJECT,context,question,origin);
}

/* EN: Draft a search with context and question under parent. project enables indexed source lookup with origin.
 * RU: Открывает черновик поиска с context и question в parent. project включает поиск по индексу с путём origin. */
void insight_ai_open_search(GtkWidget *parent, gboolean project, const gchar *origin,
 const gchar *context, const gchar *question)
{
 GtkWidget *window = project ? open_project_assistant(INSIGHT_AI_EDIT_PROJECT, context, question, origin) :
  insight_ai_terminal_open("search", insight_tr("Search with AI…"), context, NULL, NULL, NULL);
 if(!window)
  return;
 Assistant *a = g_object_get_data(G_OBJECT(window), STATE);
 a->search_only = TRUE;
 GtkWidget *debugger = g_object_get_data(G_OBJECT(window), "insight-language-debug-button");
 if(debugger)
  gtk_widget_hide(debugger);
 if(a->to_experiment)
  gtk_widget_hide(a->to_experiment);
 gtk_widget_set_name(window, "insight-ai-search-window");
 insight_ai_console_set_prompt(a->question, question);
 gtk_widget_hide(a->review);
 gtk_widget_hide(a->file_save);

 controls(a);
 if(GTK_IS_WINDOW(parent) && parent != main_widgets.window)
 {
  gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
  gtk_window_set_modal(GTK_WINDOW(window), gtk_window_get_modal(GTK_WINDOW(parent)));
 }
 gtk_window_present(GTK_WINDOW(window));
}

/* EN: Repeat question against the active project or experiment and compare with baseline.
 * RU: Повторяет question в активном проекте или experiment и сравнивает с baseline. */
void insight_ai_open_search_repeat(const gchar *question, const gchar *baseline, const gchar *experiment)
{
	GtkWidget *window = open_project_assistant(INSIGHT_AI_EDIT_PROJECT, "", question, NULL);
	if (!window)
		return;
	Assistant *a = g_object_get_data(G_OBJECT(window), STATE);
	a->search_only = TRUE;
	GtkWidget *debugger = g_object_get_data(G_OBJECT(window), "insight-language-debug-button");
	if (debugger)
		gtk_widget_hide(debugger);
	gtk_widget_hide(a->to_experiment);
	gtk_widget_set_name(window, "insight-ai-search-window");
	if (experiment)
	{
		a->workspace_directory = insight_project_db_history_path(app->configdir, a->project_file);
		gchar *tree = insight_experiment_worktree(a->workspace_directory, experiment, FALSE);
		if (!tree)
		{
			gtk_widget_destroy(window);
			return;
		}
		a->workspace_root = g_build_filename(tree, "files", NULL);
		a->workspace_experiment = g_strdup(experiment);
		g_free(tree);
	}
	insight_ai_search_results_scope(a->search_results, a->workspace_root ? a->workspace_root : a->project_root,
		experiment, baseline);
	gtk_widget_hide(a->review);
	gtk_widget_hide(a->file_save);
	gtk_widget_hide(a->attach);
	controls(a);
	gtk_window_present(GTK_WINDOW(window));
}

/* EN: Register the assistant's menus, search integration and help once.
 * RU: Один раз регистрирует меню помощника, интеграцию поиска и справку. */
void insight_ai_init(void)
{
    if (initialized)
        return;
    initialized = TRUE;
    insight_ai_editor_popup_init();
    insight_ai_search_init();
    insight_ai_profiles_discover();
    GtkWidget *tools = insight_ai_tools_menu();
    GtkWidget *assistant = insight_ai_menu_item("Console AI Assistant…");
    gtk_widget_set_name(assistant, "insight-ai-menu");
    gtk_menu_shell_append(GTK_MENU_SHELL(tools), assistant);
    g_signal_connect(assistant, "activate", G_CALLBACK(open_manual), NULL);
    gtk_widget_show_all(assistant);
    GtkWidget *settings = insight_ai_menu_item("AI Connections…");
    gtk_widget_set_name(settings, "insight-ai-connections-menu");
    gtk_menu_shell_append(GTK_MENU_SHELL(tools), settings);
    g_signal_connect(settings, "activate", G_CALLBACK(insight_ai_profiles_show), NULL);
    gtk_widget_show_all(settings);
    GtkWidget *home = insight_ai_menu_item("Connect to home AI…");
    gtk_widget_set_name(home, "insight-ai-home-menu");
    gtk_menu_shell_append(GTK_MENU_SHELL(tools), home);
    g_signal_connect(home, "activate", G_CALLBACK(insight_ai_home_show), NULL);
    gtk_widget_show_all(home);
    GtkWidget *menus[] = {tools, ui_lookup_widget(main_widgets.window, "search1_menu"), main_widgets.editor_menu};
    const gchar *names[] = {"insight-ai-lookup-tool", "insight-ai-lookup-menu", "insight-ai-lookup-popup"};
    for (guint i = 0; i < G_N_ELEMENTS(menus); i++)
    {
        GtkWidget *lookup = insight_ai_menu_item("Look up selection with AI…");
        gtk_widget_set_name(lookup, names[i]);
        g_signal_connect(lookup, "activate", G_CALLBACK(lookup_selection), NULL);
        gtk_menu_shell_append(GTK_MENU_SHELL(menus[i]), lookup);
        gtk_widget_show_all(lookup);
    }
    GtkWidget *separator = gtk_separator_menu_item_new();
    gtk_menu_shell_append(GTK_MENU_SHELL(tools), separator);
    gtk_widget_show(separator);
    const gchar *help_labels[] = {"Console AI Help…", "Editor / Project AI Help…", "AI Connections Help…"};
    const gchar *topics[] = {"console-ai.md", "editor-ai.md", "ai-connections.md"};
    for (guint i = 0; i < G_N_ELEMENTS(topics); i++)
    {
        GtkWidget *help = insight_ai_menu_item(help_labels[i]);
        g_signal_connect(help, "activate", G_CALLBACK(insight_help_show), (gpointer)topics[i]);
        gtk_menu_shell_append(GTK_MENU_SHELL(tools), help);
        gtk_widget_show_all(help);
    }
}
