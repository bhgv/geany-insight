/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Drive an automatic debug and benchmark loop through GTK using a controlled local GDB fixture.
 * RU: Проверяет цикл отладки и замеров через GTK с контролируемой локальной заменой GDB. */

static const gchar automatic_source[] =
	"int score(void)\n{\n    return 0;\n}\nint main(void) { return score() < 2; }\n"
	"\nint detail(void)\n{\n    return 17;\n}\n";

/* EN: Write saved source and copy external tool fixtures from beside server into the test PATH.
 * RU: Записывает исходник и копирует инструменты из папки server в тестовый PATH. */
static void automatic_prepare(const gchar *server)
{
	g_assert_true(g_file_set_contents(path, automatic_source, -1, NULL));
	gchar *tools = g_path_get_dirname(server);
	gchar *fixture = g_build_filename(tools, "automatic_tools_fixture.py", NULL);
	gchar *program = NULL;
	g_assert_true(g_file_get_contents(fixture, &program, NULL, NULL));
	gchar *directory = g_path_get_dirname(root);
	const gchar *names[] = {"gdb", "perf", "valgrind"};
	for (guint n = 0; n < G_N_ELEMENTS(names); n++)
	{
		gchar *mock = g_build_filename(directory, names[n], NULL);
		g_assert_true(g_file_set_contents(mock, program, -1, NULL));
		g_assert_cmpint(g_chmod(mock, 0700), ==, 0);
		g_free(mock);
	}
	gchar *search = g_strconcat(directory, G_SEARCHPATH_SEPARATOR_S, g_getenv("PATH"), NULL);
	g_setenv("PATH", search, TRUE);
	g_free(search);
	g_free(directory);
	g_free(program);
	g_free(fixture);
	g_free(tools);
}

/* EN: Fill the automatic dialog, starting a slow run when data is set.
 * RU: Заполняет окно автоматики. При заданном data начинает медленный запуск. */
static gboolean accept_automatic(gpointer data)
{
	GtkWidget *dialog = top("insight-ai-automatic-options");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	const gchar *names[] = {"cwd", "build", "executable", "arguments", "test", "benchmark"};
	const gchar *values[] = {"", data ? "sleep 20" : "sleep 0.3; cc -g source.c -o fixture", "fixture",
		"\"one argument\" 7", "./fixture",
		"if grep -q 'return 3;' source.c; then sleep 0.02; else sleep 0.20; fi"};
	for (guint n = 0; n < G_N_ELEMENTS(names); n++)
	{
		gchar *key = g_strdup_printf("insight-ai-automatic-%s", names[n]);
		gtk_entry_set_text(GTK_ENTRY(named(dialog, key)), values[n]);
		g_free(key);
	}
	gchar *policy = g_build_filename(profile, "automatic-rules.ini", NULL);
	g_assert_true(g_file_set_contents(policy, "[rules]\nallow=source.c;\nprotect=helper.c;\ninputs=helper.c;\n"
		"require=build;debug;test;\nminimum-gain=3\n", -1, NULL));
	gtk_entry_set_text(GTK_ENTRY(named(dialog, "insight-ai-automatic-rules-file")), policy);
	g_free(policy);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(named(dialog, "insight-ai-automatic-attempts")), 3);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-ai-automatic-regression")), data == NULL);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-ai-automatic-profile")), data == NULL);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Accept the first candidate in the comparison chooser and check the saved pair and diff. data is unused.
 * RU: Принимает первого кандидата и проверяет сохранённую пару и дифф. data не используется. */
static gboolean verify_comparison(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *pair = top("insight-ai-automatic-pair");
	if (!pair)
	{
		GtkWidget *chooser = top("insight-ai-automatic-pair-chooser");
		if (chooser)
		{
			GtkComboBox *choices = GTK_COMBO_BOX(named(chooser, "insight-ai-automatic-pair-choices"));
			g_assert_true(gtk_combo_box_set_active_id(choices, "trial-1"));
			gtk_dialog_response(GTK_DIALOG(chooser), GTK_RESPONSE_ACCEPT);
		}
		return G_SOURCE_CONTINUE;
	}
	GtkWidget *diff = top("insight-project-history-diff");
	if (diff)
	{
		gtk_widget_destroy(diff);
		gtk_dialog_response(GTK_DIALOG(pair), GTK_RESPONSE_CLOSE);
		return G_SOURCE_REMOVE;
	}
	g_assert_nonnull(strstr(gtk_label_get_text(GTK_LABEL(named(pair, "insight-ai-automatic-pair-timing"))), "Paired median"));
	GtkTreeView *hotspots = GTK_TREE_VIEW(named(pair, "insight-ai-trial-profile-comparison"));
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(hotspots), NULL), ==, 2);
	gtk_dialog_response(GTK_DIALOG(pair), 1);
	return G_SOURCE_CONTINUE;
}

/* EN: Choose the source hunk then verify the resulting variant before opening its saved review. data is unused.
 * RU: Выбирает фрагмент, проверяет собранный вариант и открывает его просмотр. data не используется. */
static gboolean verify_composition(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *check = top("insight-ai-composition-check");
	if (check)
	{
		GtkWidget *review_button = gtk_dialog_get_widget_for_response(GTK_DIALOG(check), GTK_RESPONSE_ACCEPT);
		if (!gtk_widget_get_sensitive(review_button))
			return G_SOURCE_CONTINUE;
		gtk_dialog_response(GTK_DIALOG(check), GTK_RESPONSE_ACCEPT);
		return G_SOURCE_REMOVE;
	}
	GtkWidget *dialog = top("insight-ai-compose-trials");
	if (dialog)
	{
		GtkTreeView *table = GTK_TREE_VIEW(named(dialog, "insight-ai-compose-hunks"));
		GtkTreeModel *model = gtk_tree_view_get_model(table);
		GtkTreeIter row;
		guint selected = 0;
		for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
			have = gtk_tree_model_iter_next(model, &row))
		{
			guint line;
			gchar *attempt;
			gtk_tree_model_get(model, &row, 1, &attempt, 3, &line, -1);
			if ((!strcmp(attempt, "Attempt 1") && line == 3) || (!strcmp(attempt, "Attempt 2") && line > 6))
			{
				gtk_list_store_set(GTK_LIST_STORE(model), &row, 0, TRUE, -1);
				selected++;
			}
			g_free(attempt);
		}
		g_assert_cmpuint(selected, ==, 2);
		gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	}
	return G_SOURCE_CONTINUE;
}

/* EN: Set bisect endpoints from data and verify the first failing candidate is reported.
 * RU: Устанавливает границы data и проверяет, что найден первый сбойный кандидат. */
static gboolean verify_bisect(gpointer data)
{
	gchar **commits = data;
	GtkWidget *options = top("insight-ai-bisect-options");
	if (options)
	{
		const gchar *names[] = {"insight-ai-bisect-good", "insight-ai-bisect-bad"};
		for (guint n = 0; n < G_N_ELEMENTS(names); n++)
		{
			GtkWidget *entry = gtk_bin_get_child(GTK_BIN(named(options, names[n])));
			gtk_entry_set_text(GTK_ENTRY(entry), commits[n]);
		}
		g_assert_true(gtk_combo_box_set_active_id(GTK_COMBO_BOX(named(options, "insight-ai-bisect-check")), "2"));
		gtk_dialog_response(GTK_DIALOG(options), GTK_RESPONSE_ACCEPT);
		return G_SOURCE_CONTINUE;
	}
	GtkWidget *result = top("insight-ai-bisect-result");
	if (!result)
		return G_SOURCE_CONTINUE;
	const gchar *status = gtk_label_get_text(GTK_LABEL(named(result, "insight-ai-bisect-status")));
	if (!strcmp(status, "Checking saved revisions…"))
		return G_SOURCE_CONTINUE;
	g_assert_cmpstr(status, ==, commits[1]);
	gchar *output = report_diff_text(result, "insight-ai-bisect-log");
	g_assert_nonnull(strstr(output, "1/3"));
	gchar *classified = g_strdup_printf("%.12s · bad", commits[1]);
	g_assert_nonnull(strstr(output, classified));
	g_free(classified);
	g_free(output);
	experiment_click(result, "insight-ai-bisect-fix");
	return G_SOURCE_REMOVE;
}

/* EN: Return the path of the first and only automatic report at this point of the fixture.
 * RU: Возвращает путь первого и единственного отчёта автоматики на этом этапе теста. */
static gchar *first_automatic_path(void)
{
	gchar *parent = fixture_history_directory();
	gchar *folder = g_build_filename(parent, "automatic-runs", NULL);
	GDir *files = g_dir_open(folder, 0, NULL);
	g_assert_nonnull(files);
	const gchar *name = g_dir_read_name(files);
	g_assert_nonnull(name);
	gchar *file = g_build_filename(folder, name, NULL);
	g_dir_close(files);
	g_free(folder);
	g_free(parent);
	return file;
}

/* EN: Read the sole report written by the fixture before testing saved-run actions.
 * RU: Читает единственный записанный отчёт перед проверкой действий истории запусков. */
static GKeyFile *first_automatic_record(void)
{
	gchar *file = first_automatic_path();
	GKeyFile *record = g_key_file_new();
	g_assert_true(g_key_file_load_from_file(record, file, G_KEY_FILE_NONE, NULL));
	g_free(file);
	return record;
}

/* EN: Create the on-disk fixture state left when the editor closes before a committed candidate's check.
 * RU: Создаёт состояние на диске, остающееся при закрытии редактора до проверки коммита кандидата. */
static gchar *seed_pending_checkpoint(void)
{
	gchar *file = first_automatic_path();
	GKeyFile *record = first_automatic_record();
	gchar *commit = g_key_file_get_string(record, "trial-2", "commit", NULL);
	gchar *id = g_key_file_get_string(record, "trial-2", "id", NULL);
	g_key_file_set_integer(record, "run", "count", 2);
	g_key_file_set_integer(record, "run", "selected", 1);
	g_key_file_set_boolean(record, "run", "complete", FALSE);
	g_key_file_set_string(record, "run", "pending-id", id);
	g_key_file_set_string(record, "run", "pending-tip", commit);
	g_key_file_set_string(record, "run", "pending-summary", "Existing candidate from before restart");
	g_assert_true(g_key_file_save_to_file(record, file, NULL));
	g_key_file_unref(record);
	g_free(file);
	g_free(id);
	return commit;
}

/* EN: Open the catalog's first report for the checkpoint test. data is unused.
 * RU: Открывает первый отчёт каталога для теста контрольной точки. data не используется. */
static gboolean open_checkpoint_catalog(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *catalog = top("insight-ai-run-catalog");
	if (!catalog)
		return G_SOURCE_CONTINUE;
	gtk_dialog_response(GTK_DIALOG(catalog), 1);
	return G_SOURCE_REMOVE;
}

/* EN: Compare both saved runs through the catalog and close the resulting dialogs. data is unused.
 * RU: Сравнивает два сохранённых запуска в каталоге и закрывает диалоги. data не используется. */
static gboolean verify_run_history(G_GNUC_UNUSED gpointer data)
{
	static gboolean compared;
	GtkWidget *comparison = top("insight-ai-independent-runs");
	if (comparison)
	{
		compared = TRUE;
		gtk_dialog_response(GTK_DIALOG(comparison), GTK_RESPONSE_CLOSE);
		return G_SOURCE_CONTINUE;
	}
	GtkWidget *catalog = top("insight-ai-run-catalog");
	if (!catalog)
		return G_SOURCE_CONTINUE;
	gtk_dialog_response(GTK_DIALOG(catalog), compared ? GTK_RESPONSE_CLOSE : 2);
	return compared ? G_SOURCE_REMOVE : G_SOURCE_CONTINUE;
}

/* EN: Check attempts, preferred timing and no writes to the original project, then verify cancellation.
 * data is unused. Return G_SOURCE_REMOVE when the GTK fixture is complete.
 * RU: Проверяет попытки, лучший замер, сохранность проекта и отмену. data не используется.
 * Возвращает G_SOURCE_REMOVE при завершении GTK-сценария. */
static gboolean automatic_step(G_GNUC_UNUSED gpointer data)
{
	static guint stage;
	static GtkWidget *assistant, *resume_window;
	static gchar *pending_commit;
	if (stage == 0)
	{
		source = document_find_by_filename(path);
		gchar *saved = private_git_object("refs/heads/project-state:files/source.c");
		if (!DOC_VALID(source) || !saved)
		{
			g_free(saved);
			return G_SOURCE_CONTINUE;
		}
		g_free(saved);
		window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
		project_menu_action("insight-ai-edit-project", "insight-ai-window");
		assistant = review;
		GtkComboBox *mode = GTK_COMBO_BOX(named(assistant, "insight-ai-run-mode"));
		g_assert_cmpstr(gtk_combo_box_get_active_id(mode), ==, "review");
		g_assert_true(gtk_combo_box_set_active_id(mode, "automatic"));
		g_timeout_add(50, accept_automatic, NULL);
		project_send("automatic", "Repair the fixture and optimize the benchmark.");
	}
	else if (stage == 1)
		experiment_click(assistant, "insight-ai-automatic-pause");
	else if (stage == 2)
	{
		GtkWidget *manual = named(assistant, "insight-ai-automatic-manual");
		if (!gtk_widget_get_sensitive(manual))
			return G_SOURCE_CONTINUE;
		experiment_click(assistant, "insight-ai-automatic-manual");
	}
	else if (stage == 3)
	{
		GtkWidget *manual = top("insight-gdb-saved-check");
		if (!manual)
			return G_SOURCE_CONTINUE;
		gtk_widget_destroy(manual);
		experiment_click(assistant, "insight-ai-automatic-pause");
	}
	else if (stage == 4)
	{
		GtkWidget *report = top("insight-ai-automatic-report");
		if (!report)
			return G_SOURCE_CONTINUE;
		GtkTreeView *table = GTK_TREE_VIEW(named(report, "insight-ai-automatic-trials"));
		GtkTreeModel *model = gtk_tree_view_get_model(table);
		g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 4);
		GtkTreeIter row;
		for (gint n = 0; n < 4; n++)
		{
			g_assert_true(gtk_tree_model_iter_nth_child(model, &row, NULL, n));
			gchar *gdb, *test, *elapsed, *selected, *regression;
			gtk_tree_model_get(model, &row, 3, &gdb, 4, &test, 5, &elapsed, 6, &selected, 7, &regression, -1);
			g_assert_cmpstr(gdb, ==, n == 1 || n == 2 ? "Passed" : "Failed");
			g_assert_cmpstr(test, ==, n == 1 || n == 2 ? "Passed" : "Failed");
			g_assert_cmpstr(selected, ==, n == 2 ? "Selected" : "");
			g_assert_true((n == 1 || n == 2) == (strstr(elapsed, "ms") != NULL));
			g_free(gdb);
			g_free(test);
			g_free(elapsed);
			g_free(selected);
			if (n < 3)
				g_assert_cmpstr(regression, ==, n == 0 ? "Reproduced" : "Passed");
			g_free(regression);
		}
		GKeyFile *run = first_automatic_record();
		gchar *endpoints[] = {g_key_file_get_string(run, "trial-1", "commit", NULL),
			g_key_file_get_string(run, "trial-3", "commit", NULL)};
		gchar *environment = g_key_file_get_string(run, "run", "environment-sha", NULL);
		g_assert_nonnull(environment);
		g_free(environment);
		g_timeout_add(50, verify_bisect, endpoints);
		experiment_click(report, "insight-ai-automatic-bisect");
		GtkWidget *repair = top("insight-ai-window");
		g_assert_cmpstr(g_object_get_data(G_OBJECT(repair), "insight-automatic-resume"), ==, endpoints[1]);
		g_assert_nonnull(g_object_get_data(G_OBJECT(repair), "insight-automatic-saved-recipe"));
		gtk_widget_destroy(repair);
		gchar *cause_base = g_key_file_get_string(run, "trial-2", "commit", NULL);
		run_fixture_investigation(report, INVESTIGATE_CAUSE, cause_base, endpoints[1], NULL, "Retained fragments", FALSE);
		run_fixture_investigation(report, INVESTIGATE_REPAIR, NULL, cause_base, NULL, "Retained fragments\n2 ·", FALSE);
		g_free(cause_base);
		g_free(endpoints[0]);
		g_free(endpoints[1]);
		g_key_file_unref(run);
		GtkTreeSelection *selection = gtk_tree_view_get_selection(table);
		GtkTreePath *first = gtk_tree_path_new_from_indices(1, -1);
		gtk_tree_selection_select_path(selection, first);
		gtk_tree_path_free(first);
		gchar *output = report_diff_text(report, "insight-ai-automatic-output");
		g_assert_nonnull(strstr(output, "Fixture frames: line 3 after next"));
		g_assert_nonnull(strstr(output, "Fixture selected frame 1"));
		g_assert_nonnull(strstr(output, "Measured runs"));
		g_free(output);
		GtkTreePath *preferred = gtk_tree_path_new_from_indices(2, -1);
		gtk_tree_selection_select_path(selection, preferred);
		gtk_tree_path_free(preferred);
		output = report_diff_text(report, "insight-ai-automatic-output");
		g_assert_nonnull(strstr(output, "Paired reference runs"));
		g_free(output);
		g_timeout_add(50, verify_comparison, NULL);
		experiment_click(report, "insight-ai-automatic-compare");
		g_timeout_add(50, verify_composition, NULL);
		experiment_click(report, "insight-ai-automatic-compose");
		GtkWidget *assembled = top("insight-ai-experiment-review");
		g_assert_nonnull(assembled);
		gtk_widget_destroy(assembled);
		GtkTreeView *hotspots = GTK_TREE_VIEW(named(report, "insight-ai-automatic-hotspots"));
		g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(hotspots), NULL), ==, 2);
		GtkTreePath *hotspot = gtk_tree_path_new_from_indices(0, -1);
		gtk_tree_view_row_activated(hotspots, hotspot, gtk_tree_view_get_column(hotspots, 0));
		gtk_tree_path_free(hotspot);
		GtkWidget *saved_code = top("insight-ai-automatic-hotspot-source");
		g_assert_nonnull(saved_code);
		gtk_widget_destroy(saved_code);
		experiment_click(report, "insight-ai-automatic-resume");
		GtkWidget *continued = top("insight-ai-window");
		g_assert_true(continued != assistant);
		g_assert_nonnull(g_object_get_data(G_OBJECT(continued), "insight-automatic-resume"));
		gtk_widget_destroy(continued);
		experiment_click(report, "insight-ai-automatic-review");
		GtkWidget *diff = top("insight-ai-experiment-review");
		g_assert_nonnull(diff);
		gtk_widget_destroy(diff);
		gtk_widget_destroy(report);
		assert_source(automatic_source);
		gchar *saved = NULL;
		g_assert_true(g_file_get_contents(path, &saved, NULL, NULL));
		g_assert_cmpstr(saved, ==, automatic_source);
		g_free(saved);

		project_menu_action("insight-ai-experiments-menu", "insight-project-experiments");
		gchar *branch = roadmap_branch(review, "Automatic AI · attempt 2");
		g_assert_nonnull(branch);
		g_free(branch);
		experiment_click(review, "insight-experiment-automatic-report");
		report = top("insight-ai-automatic-report");
		g_assert_nonnull(report);
		gtk_widget_destroy(report);
		gtk_widget_destroy(review);

		pending_commit = seed_pending_checkpoint();
		g_timeout_add(50, open_checkpoint_catalog, NULL);
		experiment_click(assistant, "insight-ai-automatic-catalog");
		report = top("insight-ai-automatic-report");
		g_assert_nonnull(report);
		experiment_click(report, "insight-ai-automatic-checkpoint-resume");
		resume_window = top("insight-ai-window");
		g_assert_nonnull(g_object_get_data(G_OBJECT(resume_window), "insight-automatic-checkpoint"));
		gtk_widget_destroy(report);
		review = resume_window;
		project_send("automatic-policy", "Repair the fixture and optimize the benchmark.");
	}
	else if (stage == 5)
	{
		GtkWidget *report = top("insight-ai-automatic-report");
		if (!report)
			return G_SOURCE_CONTINUE;
		GKeyFile *record = first_automatic_record();
		g_assert_true(g_key_file_get_boolean(record, "run", "complete", NULL));
		g_assert_cmpint(g_key_file_get_integer(record, "run", "count", NULL), ==, 4);
		gchar *commit = g_key_file_get_string(record, "trial-2", "commit", NULL);
		g_assert_cmpstr(commit, ==, pending_commit);
		gchar *rejection = g_key_file_get_string(record, "trial-3", "log", NULL);
		g_assert_nonnull(strstr(rejection, "Candidate rejected by file rules: helper.c"));
		g_free(rejection);
		g_free(commit);
		g_clear_pointer(&pending_commit, g_free);
		g_key_file_unref(record);
		gtk_widget_destroy(report);
		gtk_widget_destroy(resume_window);
		review = assistant;
		g_timeout_add(50, accept_automatic, GINT_TO_POINTER(1));
		project_send("automatic", "Cancel this long build.");
	}
	else if (stage == 6)
		experiment_click(assistant, "insight-ai-stop");
	else
	{
		GtkWidget *report = top("insight-ai-automatic-report");
		if (!report)
			return G_SOURCE_CONTINUE;
		GtkWidget *status = named(report, "insight-ai-automatic-result");
		g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(status)), ==,
			"Automatic experiment cancelled. Completed trials are saved.");
		g_assert_true(gtk_widget_get_sensitive(named(assistant, "insight-ai-run-mode")));
		g_timeout_add(50, verify_run_history, NULL);
		experiment_click(assistant, "insight-ai-automatic-catalog");
		GtkWidget *resume = named(report, "insight-ai-automatic-checkpoint-resume");
		g_assert_nonnull(resume);
		gtk_button_clicked(GTK_BUTTON(resume));
		GtkWidget *reopened = top("insight-ai-window");
		g_assert_nonnull(reopened);
		g_assert_nonnull(g_object_get_data(G_OBJECT(reopened), "insight-automatic-checkpoint"));
		gtk_widget_destroy(reopened);
		assert_source(automatic_source);
		gtk_widget_destroy(report);
		gtk_widget_destroy(assistant);
		g_subprocess_force_exit(server);
		g_subprocess_wait(server, NULL, NULL);
		g_object_unref(server);
		gtk_main_quit();
		return G_SOURCE_REMOVE;
	}
	stage++;
	return G_SOURCE_CONTINUE;
}
