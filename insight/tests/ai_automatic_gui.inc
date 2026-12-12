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

/* EN: Check attempts, preferred timing and no writes to the original project, then verify cancellation.
 * data is unused. Return G_SOURCE_REMOVE when the GTK fixture is complete.
 * RU: Проверяет попытки, лучший замер, сохранность проекта и отмену. data не используется.
 * Возвращает G_SOURCE_REMOVE при завершении GTK-сценария. */
static gboolean automatic_step(G_GNUC_UNUSED gpointer data)
{
	static guint stage;
	static GtkWidget *assistant;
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

		review = assistant;
		g_timeout_add(50, accept_automatic, GINT_TO_POINTER(1));
		project_send("automatic", "Cancel this long build.");
	}
	else if (stage == 5)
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
