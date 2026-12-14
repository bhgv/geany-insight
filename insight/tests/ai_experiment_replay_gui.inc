/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise variant comparison, text-patch round trips, merge rehearsal and saved GDB runs.
 * RU: Проверяет сравнение вариантов, обмен текстовыми патчами, пробное слияние и сохранённый запуск GDB. */

static gchar *replay_patch_file;

/* EN: Prepare project and a C executable entry point for the replay workflow.
 * RU: Подготавливает проект project и точку входа C для сценария повтора. */
static void replay_prepare(const gchar *project)
{
	ai_roadmap_prepare(project);
	GKeyFile *settings = g_key_file_new();
	g_assert_true(g_key_file_load_from_file(settings, project, G_KEY_FILE_NONE, NULL));
	g_key_file_set_string(settings, "build-menu", "NF_01_CM",
		"grep -q 'int value = ' source.c || { printf 'source.c:5:2: error: baseline fixture\\n'; exit 1; }");
	g_assert_true(g_key_file_save_to_file(settings, project, NULL));
	g_key_file_unref(settings);

	gchar *main_path = g_build_filename(root, "main_check.c", NULL);
	g_assert_true(g_file_set_contents(main_path,
		"int score(void);\nint main(int argc, char **argv) { return score() + (argc > 2); }\n", -1, NULL));
	g_free(main_path);
	gchar *directory = g_path_get_dirname(root);
	replay_patch_file = g_build_filename(directory, "shared.patch", NULL);
	g_free(directory);
}

/* EN: Select two variants from the same commit before opening the assistant. data is unused.
 * RU: Выбирает два варианта из одного коммита перед открытием помощника. data не используется. */
static gboolean open_two_variants(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-experiment-start");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(named(dialog, "insight-ai-experiment-variants")), 2);
	return open_roadmap_assistant(NULL);
}

/* EN: Accept the visible patch chooser identified by data.
 * RU: Подтверждает видимый выбор патча с идентификатором data. */
static gboolean confirm_replay_chooser(gpointer data)
{
	GtkWidget *dialog = top(data);
	g_assert_nonnull(dialog);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Supply the export or import fixture path to the GTK chooser depending on data.
 * RU: Задаёт тестовый путь в штатном диалоге экспорта или импорта по data. */
static gboolean replay_choose_patch(gpointer data)
{
	const gchar *name = data;
	GtkWidget *dialog = top(name);
	if (!dialog)
		return G_SOURCE_CONTINUE;
	if (g_strcmp0(name, "insight-patch-export-file") == 0)
	{
		gchar *directory = g_path_get_dirname(replay_patch_file);
		gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), directory);
		gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), "shared.patch");
		g_free(directory);
	}
	else
		gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(dialog), replay_patch_file);
	g_timeout_add(400, confirm_replay_chooser, data);
	return G_SOURCE_REMOVE;
}

/* EN: Start a rehearsal from the active merge dialog. data is unused.
 * RU: Запускает пробный тест из открытого окна слияния. data не используется. */
static gboolean start_rehearsal(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-experiment-merge-dialog");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_APPLY);
	return G_SOURCE_REMOVE;
}

/* EN: Set the rehearsal command verifying one saved working edit and one experiment edit. data is unused.
 * RU: Задаёт команду, проверяющую рабочую правку и правку эксперимента вместе. data не используется. */
static gboolean set_rehearsal_command(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-preview-options");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	gtk_entry_set_text(GTK_ENTRY(named(dialog, "insight-preview-command")),
		"grep -q 'int preview_marker = 19;' main_check.c && grep -q 'int value = 2;' source.c");
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Verify the rehearsal results and discard the merge dialog. data is unused.
 * RU: Проверяет результат пробного слияния и закрывает окно переноса. data не используется. */
static gboolean finish_rehearsal(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *preview = top("insight-merge-rehearsal");
	if (!preview)
		return G_SOURCE_CONTINUE;
	const gchar *status = gtk_label_get_text(GTK_LABEL(named(preview, "insight-preview-status")));
	if (g_str_has_prefix(status, "Preparing"))
		return G_SOURCE_CONTINUE;
	g_assert_cmpstr(status, ==, "The rehearsed merge passed the check.");
	experiment_click(preview, "insight-preview-compare");
	GtkWidget *diff = top("insight-project-history-diff");
	g_assert_nonnull(diff);
	gtk_widget_destroy(diff);
	gtk_widget_destroy(preview);
	gtk_dialog_response(GTK_DIALOG(top("insight-experiment-merge-dialog")), GTK_RESPONSE_CANCEL);
	return G_SOURCE_REMOVE;
}

/* EN: Verify saved tool metadata in the environment modal. data is unused.
 * RU: Проверяет записи версий инструментов в диалоге окружения. data не используется. */
static gboolean check_replay_environment(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-check-environment-dialog");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	gchar *text = report_diff_text(dialog, "insight-check-environment-text");
	g_assert_nonnull(strstr(text, "Tool versions"));
	g_assert_nonnull(strstr(text, "Embedded version engine"));
	g_assert_nonnull(strstr(text, "Recorded environment"));
	g_free(text);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
	return G_SOURCE_REMOVE;
}

/* EN: Configure compilation of the exact checkout and save quoted program arguments. data is unused.
 * RU: Настраивает компиляцию точной копии и сохраняет аргументы программы с кавычками. data не используется. */
static gboolean accept_replay_debug(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-check-debug-options");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	gtk_entry_set_text(GTK_ENTRY(named(dialog, "insight-check-debug-build")), "cc -g source.c main_check.c helper.c -o a.out");
	gtk_entry_set_text(GTK_ENTRY(named(dialog, "insight-check-debug-args")), "\"fixture argument\" 7");
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Test the replay roadmap in the editor through successive GTK ticks. data is unused.
 * RU: Проверяет роадмап через последовательные шаги GTK. data не используется. */
static gboolean replay_step(G_GNUC_UNUSED gpointer data)
{
	static guint stage;
	static GtkWidget *experiments, *run;
	if (stage == 0)
	{
		source = document_find_by_filename(path);
		gchar *saved = private_git_object("refs/heads/project-state:files/main_check.c");
		if (!DOC_VALID(source) || !saved)
		{
			g_free(saved);
			return G_SOURCE_CONTINUE;
		}
		g_free(saved);
		window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
		g_timeout_add(70, open_two_variants, NULL);
		project_menu_action("insight-ai-experiment-menu", "insight-ai-experiment-assistant");
		project_send("roadmap-options", "Repair the score function.");
	}
	else if (stage == 1)
	{
		GtkWidget *variants = top("insight-ai-variants");
		GtkWidget *tree = variants ? named(variants, "insight-ai-variants-table") : NULL;
		if (!tree)
			return G_SOURCE_CONTINUE;
		GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(tree));
		g_assert_cmpuint(gtk_tree_model_iter_n_children(model, NULL), ==, 3);
		GtkTreeIter row;
		g_assert_true(gtk_tree_model_get_iter_first(model, &row));
		gchar *baseline_status;
		gtk_tree_model_get(model, &row, 1, &baseline_status, -1);
		g_assert_cmpstr(baseline_status, ==, "Failed");
		g_free(baseline_status);
		GtkTreePath *baseline_path = gtk_tree_model_get_path(model, &row);
		gtk_tree_view_row_activated(GTK_TREE_VIEW(tree), baseline_path, NULL);
		gtk_tree_path_free(baseline_path);
		GtkWidget *baseline = top("insight-ai-variants-baseline");
		g_assert_nonnull(baseline);
		gtk_widget_destroy(baseline);
		while (gtk_tree_model_iter_next(model, &row))
		{
			gchar *status, *diagnostics;
			gtk_tree_model_get(model, &row, 1, &status, 2, &diagnostics, -1);
			g_assert_cmpstr(status, ==, "Passed");
			g_assert_cmpstr(diagnostics, ==, "0");
			g_free(status);
			g_free(diagnostics);
		}
		assert_source(roadmap_source);
		gtk_widget_destroy(variants);
		project_menu_action("insight-ai-experiments-menu", "insight-project-experiments");
		experiments = review;
		gchar *id = roadmap_branch(experiments, "Roadmap repair");
		g_assert_nonnull(id);
		g_free(id);
		g_timeout_add(60, accept_transfer_dialog, "insight-patch-export-range");
		g_timeout_add(80, replay_choose_patch, "insight-patch-export-file");
		experiment_click(experiments, "insight-experiment-export");
		gchar *patch = NULL;
		g_assert_true(g_file_get_contents(replay_patch_file, &patch, NULL, NULL));
		g_assert_nonnull(strstr(patch, "diff --git a/files/source.c b/files/source.c"));
		g_assert_nonnull(strstr(patch, "1 file changed"));
		g_free(patch);
		g_timeout_add(80, replay_choose_patch, "insight-patch-import-file");
		experiment_click(experiments, "insight-experiment-import");
		id = roadmap_branch(experiments, "shared.patch");
		g_assert_nonnull(id);
		gchar *object = g_strdup_printf("refs/heads/experiments/%s:files/source.c", id);
		gchar *imported = private_git_object(object);
		g_assert_nonnull(imported);
		g_assert_nonnull(strstr(imported, "int value = 2;"));
		g_free(imported);
		g_free(object);
		g_free(id);
	}
	else if (stage == 2)
	{
		gchar *main_path = g_build_filename(root, "main_check.c", NULL);
		g_assert_true(g_file_set_contents(main_path,
			"int score(void);\nint preview_marker = 19;\nint main(int argc, char **argv) { return score() + (argc > 2); }\n", -1, NULL));
		g_free(main_path);
		g_timeout_add(60, start_rehearsal, NULL);
		g_timeout_add(80, set_rehearsal_command, NULL);
		g_timeout_add(100, finish_rehearsal, NULL);
		experiment_click(experiments, "insight-experiment-merge");
		assert_source(roadmap_source);
		g_timeout_add(60, experiment_dialog_text, (gpointer)"printf 'source.c:5:2: error: replay fixture\\n'; exit 2");
		experiment_click(experiments, "insight-experiment-build");
		run = top("insight-experiment-run");
		g_assert_nonnull(run);
	}
	else if (stage == 3)
	{
		if (!named(run, "insight-experiment-checks"))
			return G_SOURCE_CONTINUE;
		g_timeout_add(60, check_replay_environment, NULL);
		experiment_click(run, "insight-check-show-environment");
		const gchar *debug = g_getenv("GEANY_REPLAY_REAL_GDB");
		if (debug && *debug)
		{
			g_timeout_add(60, accept_replay_debug, NULL);
			experiment_click(run, "insight-check-debug");
		}
		else
			stage++;
	}
	else if (stage == 4)
	{
		GtkWidget *gdb = top("insight-gdb-saved-check");
		if (!gdb)
			return G_SOURCE_CONTINUE;
		GtkTreeView *points = GTK_TREE_VIEW(named(gdb, "insight-gdb-breakpoints"));
		GtkTreeModel *model = gtk_tree_view_get_model(points);
		GtkTreeIter breakpoint;
		if (!gtk_tree_model_get_iter_first(model, &breakpoint))
			return G_SOURCE_CONTINUE;
		gchar *location;
		gtk_tree_model_get(model, &breakpoint, 0, &location, -1);
		g_assert_nonnull(strstr(location, "source.c:5"));
		g_free(location);
		GtkWidget *arguments = named(gdb, "insight-gdb-launch-arguments");
		g_assert_nonnull(arguments);
		g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(arguments)), ==, "\"fixture argument\" 7");
		GtkWidget *cwd = named(gdb, "insight-gdb-working-directory");
		g_assert_nonnull(strstr(gtk_entry_get_text(GTK_ENTRY(cwd)), "/run-trees/"));
		if (g_strcmp0(g_getenv("GEANY_REPLAY_REAL_GDB"), "full") == 0)
		{
			GtkWidget *reason = named(gdb, "insight-gdb-stop-reason");
			const gchar *status = gtk_label_get_text(GTK_LABEL(reason));
			if (!strstr(status, "breakpoint") && !strstr(status, "Breakpoint"))
				return G_SOURCE_CONTINUE;
		}
		gtk_widget_destroy(gdb);
	}
	else
	{
		gtk_widget_destroy(run);
		gtk_widget_destroy(experiments);
		g_subprocess_force_exit(server);
		g_subprocess_wait(server, NULL, NULL);
		g_object_unref(server);
		g_clear_pointer(&replay_patch_file, g_free);
		gtk_main_quit();
		return G_SOURCE_REMOVE;
	}
	stage++;
	return G_SOURCE_CONTINUE;
}
