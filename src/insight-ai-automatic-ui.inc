/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Select the automatic workflow in the assistant and confirm its local run recipe.
 * RU: Выбирает автоматический режим помощника и подтверждает локальные команды. */

#include "build.h"
#include "insight-ai-language-debug.h"
#include "insight-ai-automatic-live.inc"
#include "insight-ai-project-recipe.inc"

static const gchar automatic_preferences[] = "f9eed1e4-e91d-4695-a2dc-7a864ad8f455";

/* EN: Add the mode selector to bar and default it to the existing review workflow.
 * RU: Добавляет к bar переключатель и по умолчанию выбирает обычный режим просмотра. */
static GtkWidget *assistant_mode_selector(GtkWidget *bar)
{
	GtkWidget *mode = gtk_combo_box_text_new();
	gtk_widget_set_name(mode, "insight-ai-run-mode");
	gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(mode), "review", insight_tr("Semi-automatic"));
	gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(mode), "automatic", insight_tr("Automatic"));
	gtk_combo_box_set_active_id(GTK_COMBO_BOX(mode), "review");
	gtk_widget_set_tooltip_text(mode, insight_tr("Choose how the assistant handles edits and local checks."));
	gtk_box_pack_start(GTK_BOX(bar), mode, FALSE, FALSE, 0);
	return mode;
}

/* EN: Put a labeled field in row of grid. name identifies the entry; value is its starting text.
 * RU: Размещает подписанное поле в row сетки grid. name — имя элемента, value — начальный текст. */
static GtkWidget *automatic_field(GtkGrid *grid, gint row, const gchar *label, const gchar *name, const gchar *value)
{
	GtkWidget *title = gtk_label_new(insight_tr(label));
	gtk_label_set_xalign(GTK_LABEL(title), 0);
	gtk_grid_attach(grid, title, 0, row, 1, 1);
	GtkWidget *entry = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(entry), value ? value : "");
	gtk_entry_set_max_length(GTK_ENTRY(entry), 4096);
	gtk_widget_set_hexpand(entry, TRUE);
	gtk_widget_set_name(entry, name);
	gtk_label_set_mnemonic_widget(GTK_LABEL(title), entry);
	gtk_grid_attach(grid, entry, 1, row, 1, 1);
	return entry;
}

/* EN: Add a numeric entry in row of grid using label/name, initial value and inclusive min/max.
 * RU: Добавляет числовое поле в row сетки grid с label/name, исходным value и границами min/max. */
static GtkWidget *automatic_number(GtkGrid *grid, gint row, const gchar *label, const gchar *name,
	guint min, guint max, guint value)
{
	GtkWidget *title = gtk_label_new(insight_tr(label));
	gtk_label_set_xalign(GTK_LABEL(title), 0);
	gtk_grid_attach(grid, title, 0, row, 1, 1);
	GtkWidget *spin = gtk_spin_button_new_with_range(min, max, 1);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin), value);
	gtk_widget_set_name(spin, name);
	gtk_widget_set_halign(spin, GTK_ALIGN_START);
	gtk_grid_attach(grid, spin, 1, row, 1, 1);
	return spin;
}

/* EN: Validate the relative folder and executable in job and parse its optional launch arguments.
 * Return a translated validation error or NULL after accepting the recipe.
 * RU: Проверяет относительные пути и аргументы запуска job. Возвращает сообщение либо NULL при успехе. */
static const gchar *validate_automatic(InsightAiAutomatic *job)
{
	if (!g_strcmp0(job->cwd, "."))
		*job->cwd = '\0';
	if (g_str_has_prefix(job->executable, "./"))
		memmove(job->executable, job->executable + 2, strlen(job->executable) - 1);
	gchar *cwd = insight_experiment_build_directory(job->root, job->cwd);
	if (!cwd)
		return "Choose an existing working directory relative to the project.";
	g_free(cwd);
	if (*job->executable)
	{
		if (!g_strcmp0(job->language, "swift"))
		{
			if (!insight_ai_language_relative(job->executable, FALSE))
				return "Choose an executable path inside the project.";
		}
		else
		{
			gchar *target = insight_experiment_source_path(job->root, job->executable, TRUE);
			if (!target)
				return "Choose an executable path inside the project.";
			g_free(target);
		}
	}
	if (!*job->test && (*job->benchmark || !*job->executable))
		return "Set a test command for benchmarking, or an executable for debugging.";
	g_strfreev(job->arguments);
	job->arguments = NULL;
	if (*job->argument_text && !g_shell_parse_argv(job->argument_text, NULL, &job->arguments, NULL))
		return "Check the quotes in the program arguments.";
	return NULL;
}

/* EN: Check whether slot has a configured project or user command, separate from Geany defaults.
 * RU: Проверяет наличие команды slot в проекте или пользовательских настройках. */
static gboolean custom_build_slot(guint slot)
{
	const GeanyBuildCommand *project = build_get_menu_item(GEANY_BCS_PROJ, GEANY_GBG_NON_FT, slot);
	const GeanyBuildCommand *user = build_get_menu_item(GEANY_BCS_PREF, GEANY_GBG_NON_FT, slot);
	return (project && project->exists) || (user && user->exists);
}

/* EN: Ask parent to approve job's run recipe. Return TRUE after valid settings are captured and remembered.
 * suggested is an optional project-relative entry.
 * RU: Запрашивает подтверждение команд job в parent. Возвращает TRUE и сохраняет допустимые настройки.
 * suggested задаёт необязательный путь входа.  */
static gboolean configure_automatic(GtkWindow *parent, InsightAiAutomatic *job, const gchar *suggested)
{
	GKeyFile *prefs = insight_experiment_load(job->directory, "automatic-settings", automatic_preferences);
	gchar *last_language = prefs ? g_key_file_get_string(prefs, "recipe", "language", NULL) : NULL;
	const gchar *detected = insight_ai_language_backend(suggested);
	gboolean source_entry = manual_language(last_language ? last_language : detected);
	gchar *build_dir = NULL, *test_dir = NULL;
	gchar *build = !source_entry || custom_build_slot(0) ?
		insight_experiment_configured_command(0, job->root, &build_dir) : NULL;
	gchar *test = !source_entry || custom_build_slot(1) ?
		insight_experiment_configured_command(1, job->root, &test_dir) : NULL;
	const gchar *backend = last_language ? last_language : detected;
	if (source_entry && g_strcmp0(backend, "swift") && (!build || !test))
	{
		GKeyFile *recipe = npm_recipe(job->python, job->root, suggested);
		if (recipe)
		{
			if (!build)
			{
				build = g_key_file_get_string(recipe, "recipe", "build", NULL);
				g_free(build_dir);
				build_dir = g_key_file_get_string(recipe, "recipe", "cwd", NULL);
			}
			if (!test)
			{
				test = g_key_file_get_string(recipe, "recipe", "test", NULL);
				g_free(test_dir);
				test_dir = g_key_file_get_string(recipe, "recipe", "cwd", NULL);
			}
			g_key_file_unref(recipe);
		}
	}
	if (!g_strcmp0(backend, "swift"))
	{
		gchar *manifest = g_build_filename(job->root, "Package.swift", NULL);
		gchar *tests = g_build_filename(job->root, "Tests", NULL);
		if (g_file_test(manifest, G_FILE_TEST_IS_REGULAR))
		{
			if (!build)
			{
				build = g_strdup("swift build");
				g_free(build_dir);
				build_dir = g_strdup("");
			}
			if (!test && g_file_test(tests, G_FILE_TEST_IS_DIR))
			{
				test = g_strdup("swift test");
				g_free(test_dir);
				test_dir = g_strdup("");
			}
		}
		g_free(manifest);
		g_free(tests);
	}
	const gchar *cwd = build && *build ? build_dir : test_dir;
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Automatic AI experiment"), parent,
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Run automatic experiment"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-automatic-options");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 760, -1);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkWidget *note = gtk_label_new(insight_tr("Commands run in a separate checkout. The model receives relevant sources and check output. The report is saved locally."));
	gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
	gtk_box_pack_start(GTK_BOX(box), note, FALSE, FALSE, 8);
	GtkWidget *grid = gtk_grid_new();
	gtk_container_set_border_width(GTK_CONTAINER(grid), 12);
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
	gtk_box_pack_start(GTK_BOX(box), grid, FALSE, FALSE, 0);
	const gchar *keys[] = {"cwd", "build", "test", "executable", "arguments", "benchmark"};
	const gchar *labels[] = {"Working directory (relative)", "Build command (optional)",
		"Test command", "Program to debug (relative path, optional)", "Program arguments", "Benchmark command (optional)"};
	const gchar *defaults[] = {cwd, build, !g_strcmp0(test_dir, cwd) ? test : NULL, suggested, NULL, NULL};
	gchar **values[] = {&job->cwd, &job->build, &job->test, &job->executable, &job->argument_text, &job->benchmark};
	GtkWidget *fields[G_N_ELEMENTS(keys)];
	for (guint n = 0; n < G_N_ELEMENTS(keys); n++)
	{
		gchar *value = prefs ? g_key_file_get_string(prefs, "recipe", keys[n], NULL) : NULL;
		gchar *name = g_strdup_printf("insight-ai-automatic-%s", keys[n]);
		fields[n] = automatic_field(GTK_GRID(grid), (gint)n, labels[n], name, value ? value : defaults[n]);
		g_free(name);
		g_free(value);
	}
	g_free(build_dir);
	g_free(test_dir);
	g_free(build);
	g_free(test);
	GtkWidget *language = gtk_combo_box_text_new();
	gtk_widget_set_name(language, "insight-ai-automatic-language");
	const gchar *ids[] = {"gdb", "python", "lua", "java", "bash", "ash", "swift", "javascript", "typescript", "chromium"};
	const gchar *languages[] = {"C / C++ (GDB)", "Python", "Lua", "Java", "Bash", "ash",
		"Swift (LLDB)", "JavaScript (Node.js)", "TypeScript (Node.js)",
		insight_tr("JavaScript / TypeScript (Chromium)")};
	for (guint n = 0; n < G_N_ELEMENTS(ids); n++)
		gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(language), ids[n], languages[n]);
	const gchar *selection = last_language ? last_language : detected;
	if (!selection || !gtk_combo_box_set_active_id(GTK_COMBO_BOX(language), selection))
		gtk_combo_box_set_active(GTK_COMBO_BOX(language), 0);
	g_free(last_language);
	GtkWidget *language_label = gtk_label_new(insight_tr("Debugger"));
	gtk_label_set_xalign(GTK_LABEL(language_label), 0);
	gtk_grid_attach(GTK_GRID(grid), language_label, 0, 8, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), language, 1, 8, 1, 1);
	GtkWidget *regression = gtk_check_button_new_with_label(insight_tr("Generate and prove a regression test before editing"));
	gtk_widget_set_name(regression, "insight-ai-automatic-regression");
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(regression), prefs && g_key_file_get_boolean(prefs, "recipe", "regression", NULL));
	gtk_grid_attach(GTK_GRID(grid), regression, 0, 9, 2, 1);
	GtkWidget *profile = gtk_check_button_new_with_label(insight_tr("Profile CPU and peak allocations"));
	gtk_widget_set_name(profile, "insight-ai-automatic-profile");
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(profile), prefs && g_key_file_get_boolean(prefs, "recipe", "profile", NULL));
	gtk_grid_attach(GTK_GRID(grid), profile, 0, 10, 2, 1);
	gint count = prefs ? g_key_file_get_integer(prefs, "recipe", "attempts", NULL) : 2;
	gint limit = prefs ? g_key_file_get_integer(prefs, "recipe", "timeout", NULL) : 120;
	GtkWidget *attempts = automatic_number(GTK_GRID(grid), 6, "Maximum AI attempts", "insight-ai-automatic-attempts",
		1, 3, CLAMP(count, 1, 3));
	GtkWidget *timeout = automatic_number(GTK_GRID(grid), 7, "Seconds per local command", "insight-ai-automatic-timeout",
		5, 1800, CLAMP(limit, 5, 1800));
	GtkWidget *warning = gtk_label_new("");
	gtk_label_set_line_wrap(GTK_LABEL(warning), TRUE);
	gtk_box_pack_start(GTK_BOX(box), warning, FALSE, FALSE, 0);
	gtk_dialog_add_action_widget(GTK_DIALOG(dialog), insight_panel_help_button("automatic-ai-tutorial.md"), GTK_RESPONSE_HELP);
	gtk_widget_show_all(dialog);
	gboolean accepted = FALSE;
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(dialog))) == GTK_RESPONSE_ACCEPT || response == GTK_RESPONSE_HELP)
	{
		if (response == GTK_RESPONSE_HELP)
			continue;
		for (guint n = 0; n < G_N_ELEMENTS(keys); n++)
		{
			g_free(*values[n]);
			*values[n] = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(fields[n]))));
		}
		g_free(job->language);
		job->language = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(language)));
		const gchar *problem = validate_automatic(job);
		if (problem)
		{
			gtk_label_set_text(GTK_LABEL(warning), insight_tr(problem));
			continue;
		}
		job->regression = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(regression));
		job->profile = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(profile));
		job->attempts = (guint)gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(attempts));
		job->timeout = (guint)gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(timeout));
		if (!prefs)
			prefs = g_key_file_new();
		for (guint n = 0; n < G_N_ELEMENTS(keys); n++)
			g_key_file_set_string(prefs, "recipe", keys[n], *values[n]);
		g_key_file_set_integer(prefs, "recipe", "attempts", (gint)job->attempts);
		g_key_file_set_integer(prefs, "recipe", "timeout", (gint)job->timeout);
		g_key_file_set_string(prefs, "recipe", "language", job->language);
		g_key_file_set_boolean(prefs, "recipe", "regression", job->regression);
		g_key_file_set_boolean(prefs, "recipe", "profile", job->profile);
		insight_experiment_store(job->directory, "automatic-settings", automatic_preferences, prefs);
		accepted = TRUE;
		break;
	}
	gtk_widget_destroy(dialog);
	g_clear_pointer(&prefs, g_key_file_unref);
	return accepted;
}

/* EN: Finish result from assistant object, opening the saved report. data is unused.
 * RU: Завершает result помощника object и открывает сохранённый отчёт. data не используется. */
static void automatic_done(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	Assistant *a = g_object_get_data(object, STATE);
	InsightAiAutomatic *job = g_task_get_task_data(G_TASK(result));
	GError *error = NULL;
	gboolean saved = g_task_propagate_boolean(G_TASK(result), &error);
	if (!a->closed)
	{
		finish_automatic_live(a);
		a->busy = FALSE;
		g_clear_object(&a->cancel);
		controls(a);
		status(a, saved ? "Automatic experiment results are saved." : error->message);
		if (saved)
			insight_ai_automatic_report(GTK_WIDGET(assistant_parent(a)), job->project, job->root, job->directory, job->id);
	}
	g_clear_error(&error);
}

/* EN: Start a new automatic experiment for a and question, using a saved snapshot and the chosen model.
 * RU: Запускает автоматический эксперимент для a и question на сохранённом снимке с выбранной моделью. */
static void start_automatic(Assistant *a, const gchar *question)
{
	if (!app->project || a->search_only ||
		(a->project_file && g_strcmp0(a->project_file, app->project->file_name)))
	{
		status(a, "Open the project to start an automatic experiment.");
		return;
	}
	InsightAiAutomatic *job = g_new0(InsightAiAutomatic, 1);
	job->project = g_strdup(app->project->file_name);
	job->root = project_get_base_path();
	job->directory = insight_project_db_history_path(app->configdir, job->project);
	job->python = g_strdup(gtk_entry_get_text(GTK_ENTRY(a->python)));
	GtkWidget *window = g_object_ref(a->window);
	GeanyDocument *doc = document_get_current();
	const gchar *filename = a->location ? a->location : DOC_VALID(doc) ? doc->file_name : NULL;
	gchar *entry = filename && job->root && insight_ai_language_backend(filename) ?
		insight_ai_workspace_relative(job->root, filename) : NULL;
	gboolean configured = job->root && configure_automatic(assistant_parent(a), job, entry);
	g_free(entry);
	gchar *current_root = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(app->project->file_name, job->project) && !g_strcmp0(current_root, job->root);
	g_free(current_root);
	if (!configured || !same || a->closed || !prompt_record(a, question))
	{
		insight_ai_automatic_free(job);
		g_object_unref(window);
		return;
	}
	insight_project_git_flush();
	const gchar *resume = g_object_get_data(G_OBJECT(window), "insight-automatic-resume");
	job->base = resume ? g_strdup(resume) : insight_experiment_tip(job->directory, a->workspace_experiment);
	job->id = job->base ? insight_experiment_create_at(job->directory, insight_tr("Automatic AI · baseline"), job->base) : NULL;
	if (!job->id)
	{
		status(a, "Could not create the experiment from local Git history.");
		insight_ai_automatic_free(job);
		g_object_unref(window);
		return;
	}
	job->helper = g_build_filename(app->datadir, "insight", "tools", "ai_client.py", NULL);
	job->debug_helper = g_build_filename(app->datadir, "insight", "tools", "ai_automatic_debug.py", NULL);
	job->profile_helper = g_build_filename(app->datadir, "insight", "tools", "ai_automatic_profile.py", NULL);
	job->regression_helper = g_build_filename(app->datadir, "insight", "tools", "ai_automatic_regression.py", NULL);
	job->control = insight_ai_control_new();
	job->endpoint = g_strdup(gtk_entry_get_text(GTK_ENTRY(a->endpoint)));
	job->model = g_strdup(gtk_entry_get_text(GTK_ENTRY(a->model)));
	job->key = g_strdup(gtk_entry_get_text(GTK_ENTRY(a->key)));
	job->question = g_strdup(question);
	job->context = text(a->context);
	job->location = a->location ? insight_ai_workspace_relative(job->root, a->location) : NULL;
	job->attachments = attachment_manifest(a);
	save_settings(a);
	insight_ai_console_set_prompt(a->question, "");
	a->busy = TRUE;
	a->cancel = g_cancellable_new();
	controls(a);
	status(a, "Running automatic checks and AI attempts in a separate checkout…");
	GTask *task = g_task_new(window, a->cancel, automatic_done, NULL);
	g_task_set_check_cancellable(task, FALSE);
	g_task_set_task_data(task, job, insight_ai_automatic_free);
	show_automatic_live(a, task);
	g_task_run_in_thread(task, insight_ai_automatic_worker);
	g_object_unref(task);
	g_object_unref(window);
}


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
}

static GtkWidget *open_project_assistant(InsightAiSourceMode mode, const gchar *context,
	const gchar *question, const gchar *origin);

/* EN: Reopen the automatic assistant under parent at commit for project/root and its saved question.
 * RU: Открывает автоматического помощника под parent на commit для project/root с сохранённым question. */
void insight_ai_automatic_resume(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *commit, const gchar *question)
{
	gchar *current = app->project ? project_get_base_path() : NULL;
	gboolean matches = app->project && !g_strcmp0(app->project->file_name, project) && !g_strcmp0(current, root);
	g_free(current);
	if (!matches || !insight_private_git_object_id(commit))
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Open the original project to continue this automatic run."));
		return;
	}
	GtkWidget *window = open_project_assistant(INSIGHT_AI_EDIT_PROJECT, NULL, question, NULL);
	if (!window)
		return;
	Assistant *a = g_object_get_data(G_OBJECT(window), STATE);
	gtk_combo_box_set_active_id(GTK_COMBO_BOX(a->run_mode), "automatic");
	g_object_set_data_full(G_OBJECT(window), "insight-automatic-resume", g_strdup(commit), g_free);
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
	status(a, "The next run will start from the selected saved revision.");
}


/* EN: Open the semi-automatic assistant for the exact saved commit with debugger output.
 * parent owns the dialog, directory identifies the active project, entry provides a hint, and job stores launch settings.
 * RU: Открывает полуавтоматического помощника на коммите commit с выводом output.
 * parent задаёт окно, directory определяет проект, entry подсказывает исходник, job хранит параметры запуска. */
void insight_ai_language_reply(GtkWidget *parent, const gchar *directory, const gchar *commit,
	const gchar *entry, const gchar *output, const InsightAiAutomatic *job)
{
	gchar *current = app->project ? insight_project_db_history_path(app->configdir, app->project->file_name) : NULL;
	gboolean matches = current && !g_strcmp0(current, directory) && insight_private_git_object_id(commit);
	g_free(current);
	if (!matches)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Open the original project to review this debugger output."));
		return;
	}
	gchar *id = insight_experiment_create_at(directory, insight_tr("Debugger follow-up"), commit);
	gchar *tree = insight_experiment_worktree(directory, id, FALSE);
	if (tree)
	{
		gchar *root = project_get_base_path();
		gchar *origin = entry && *entry ? g_build_filename(root, entry, NULL) : NULL;
		GtkWidget *window = open_project_assistant(INSIGHT_AI_EDIT_PROJECT, output,
			insight_tr("Explain the debugger output and propose a fix if needed."), origin);
		Assistant *a = g_object_get_data(G_OBJECT(window), STATE);
		gtk_widget_set_name(window, "insight-ai-language-assistant");
		a->ai_experiment = TRUE;
		a->workspace_directory = g_strdup(directory);
		a->workspace_experiment = g_strdup(id);
		a->workspace_root = g_build_filename(tree, "files", NULL);
		a->experiment_base = g_strdup(commit);
		a->experiment_settings = insight_ai_language_settings(job);
		gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
		gtk_widget_hide(a->to_experiment);
		insight_ai_search_results_scope(a->search_results, a->workspace_root, id, NULL);
		status(a, "The assistant will use the saved debugger revision.");
		g_free(origin);
		g_free(root);
	}
	else
		ui_set_statusbar(TRUE, "%s", insight_tr("Could not create the experiment from local Git history."));
	g_free(tree);
	g_free(id);
}
