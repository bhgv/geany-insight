/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run the isolated AI, graph impact, regression replay and selective inverse workflows in GTK.
 * RU: Проверяет изолированный ИИ, влияние графа, поиск регрессии и выборочный откат в GTK. */

static const gchar *roadmap_source =
	"#include \"old.h\"\n"
	"int marker = 0;\n"
	"int score(void)\n"
	"{\n"
	"    return helper_function();\n"
	"}\n"
	"\n"
	"int keep_one;\n"
	"int keep_two;\n"
	"int keep_three;\n"
	"\n"
	"int debug_value(void)\n"
	"{\n"
	"    return 7;\n"
	"}\n";
static const gchar *roadmap_command = "grep -q 'int marker = 0;' source.c";

/* EN: Populate test sources and saved build commands in project for the roadmap scenario.
 * RU: Наполняет project исходниками и командами проверки для сценария роадмапа. */
static void ai_roadmap_prepare(const gchar *project)
{
	g_assert_true(g_file_set_contents(path, roadmap_source, -1, NULL));
	const gchar *names[] = {"old.h", "new.h", "test_score.c"};
	const gchar *sources[] = {"int helper_function(void);\n", "int score(void);\n",
		"int test_score(void)\n{\n    return score();\n}\n"};
	for (guint n = 0; n < G_N_ELEMENTS(names); n++)
	{
		gchar *name = g_build_filename(root, names[n], NULL);
		g_assert_true(g_file_set_contents(name, sources[n], -1, NULL));
		g_free(name);
	}
	gchar *config = g_strdup_printf("[project]\nname=Roadmap fixture\nbase_path=%s\n"
		"[build-menu]\nNF_00_LB=Marker check\nNF_00_CM=%s\nNF_00_WD=%%p\n"
		"NF_01_LB=Test check\nNF_01_CM=grep -q 'return score()' test_score.c\nNF_01_WD=%%p\n",
		root, roadmap_command);
	g_assert_true(g_file_set_contents(project, config, -1, NULL));
	g_free(config);
}

/* EN: Accept the isolated assistant dialog after giving it a stable branch label. data is unused.
 * RU: Подтверждает окно изолированного помощника и даёт ветке постоянную подпись. data не используется. */
static gboolean open_roadmap_assistant(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-experiment-start");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	gtk_entry_set_text(GTK_ENTRY(named(dialog, "insight-ai-experiment-name")), "Roadmap repair");
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Return branch UUID of name from the experiment selector window.
 * RU: Возвращает UUID ветки name из выбора эксперимента в window. */
static gchar *roadmap_branch(GtkWidget *window, const gchar *name)
{
	GtkComboBox *combo = GTK_COMBO_BOX(named(window, "insight-experiment-branches"));
	GtkTreeModel *model = gtk_combo_box_get_model(combo);
	GtkTreeIter row;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *label;
		gtk_tree_model_get(model, &row, 0, &label, -1);
		gboolean found = !g_strcmp0(label, name);
		g_free(label);
		if (found)
		{
			gtk_combo_box_set_active_iter(combo, &row);
			return g_strdup(gtk_combo_box_get_active_id(combo));
		}
	}
	return NULL;
}

/* EN: Save a real GTK capture of widget to env's path when requested by the fixture runner.
 * RU: По запросу тестового запуска сохраняет снимок GTK-виджета widget по пути из env. */
static void capture_roadmap(GtkWidget *widget, const gchar *env)
{
	const gchar *destination = g_getenv(env);
	if (!destination)
		return;
	GdkPixbuf *pix = gdk_pixbuf_get_from_window(gtk_widget_get_window(widget), 0, 0,
		gtk_widget_get_allocated_width(widget), gtk_widget_get_allocated_height(widget));
	g_assert_nonnull(pix);
	g_assert_true(gdk_pixbuf_save(pix, destination, "jpeg", NULL, "quality", "88", NULL));
	g_object_unref(pix);
}

/* EN: Verify graph's committed call/dependency/write differences plus candidate tests.
 * RU: Проверяет изменения вызовов, зависимостей, записей и кандидатов в тесты в graph. */
static void assert_roadmap_graph(GtkWidget *graph)
{
	GtkTreeView *relations = GTK_TREE_VIEW(named(graph, "insight-graph-comparison-edges"));
	GtkTreeModel *model = gtk_tree_view_get_model(relations);
	GtkTreeIter row;
	guint changes = 0;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *kind, *state, *to;
		gtk_tree_model_get(model, &row, 0, &state, 1, &kind, 3, &to, -1);
		if (!g_strcmp0(kind, "Call") && !g_strcmp0(state, "Removed") && !g_strcmp0(to, "helper_function"))
			changes |= 1;
		if (!g_strcmp0(kind, "Dependency") && !g_strcmp0(state, "Added") && !g_strcmp0(to, "new.h"))
			changes |= 2;
		if (!g_strcmp0(kind, "Variable write") && !g_strcmp0(state, "Added") && !g_strcmp0(to, "value"))
			changes |= 4;
		g_free(kind);
		g_free(state);
		g_free(to);
	}
	g_assert_cmpuint(changes, ==, 7);
	GtkTreeView *impact = GTK_TREE_VIEW(named(graph, "insight-graph-impact-list"));
	model = gtk_tree_view_get_model(impact);
	gboolean test = FALSE;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *kind, *position;
		gtk_tree_model_get(model, &row, 1, &kind, 4, &position, -1);
		if (!g_strcmp0(kind, "Related test") && g_str_has_prefix(position, "test_score.c:"))
			test = TRUE;
		g_free(kind);
		g_free(position);
	}
	g_assert_true(test);
	GtkWidget *lane_box = named(graph, "insight-graph-comparison-diagram");
	GList *lanes = gtk_container_get_children(GTK_CONTAINER(lane_box));
	g_assert_cmpuint(g_list_length(lanes), ==, 2);
	GList *nodes = gtk_container_get_children(GTK_CONTAINER(lanes->data));
	gtk_button_clicked(GTK_BUTTON(g_list_nth_data(nodes, 1)));
	g_list_free(nodes);
	g_list_free(lanes);
	GtkWidget *snapshot = top("insight-graph-snapshot");
	g_assert_nonnull(snapshot);
	gchar *committed = report_diff_text(snapshot, "insight-graph-snapshot-text");
	g_assert_nonnull(strstr(committed, "helper_function"));
	g_free(committed);
	gtk_widget_destroy(snapshot);
}

/* EN: Set the marker in the saved branch file at live. Other source changes stay intact.
 * RU: Меняет маркер сохранённого файла ветки live, сохраняя остальные изменения. */
static void roadmap_marker(const gchar *live, gchar marker)
{
	gchar *content = NULL;
	g_assert_true(g_file_get_contents(live, &content, NULL, NULL));
	gchar *at = strstr(content, "int marker = ");
	g_assert_nonnull(at);
	at[strlen("int marker = ")] = marker;
	g_assert_true(g_file_set_contents(live, content, -1, NULL));
	g_free(content);
}

/* EN: Return the current HEAD of fixture experiment id.
 * RU: Возвращает HEAD тестового эксперимента id. */
static gchar *roadmap_tip(const gchar *id)
{
	gchar *ref = g_strconcat("refs/heads/experiments/", id, NULL);
	gchar *commit = private_git_object(ref);
	g_assert_nonnull(commit);
	gchar *end = strchr(commit, '\n');
	g_assert_nonnull(end);
	*end = '\0';
	gchar *tip = g_strdup(commit + strlen("commit "));
	g_free(commit);
	g_free(ref);
	return tip;
}

/* EN: Stamp the final failure in window's branch id after an earlier failure and a fix.
 * RU: Создаёт последний сбой ветки id в window после раннего сбоя и исправления. */
static gchar *roadmap_regressions(GtkWidget *window, const gchar *id)
{
	gchar *history = fixture_history_directory();
	gchar *live = g_build_filename(history, "experiments", id, "files", "source.c", NULL);
	roadmap_marker(live, '1');
	experiment_click(window, "insight-experiment-commit");
	gchar *first = roadmap_tip(id);
	roadmap_marker(live, '0');
	experiment_click(window, "insight-experiment-commit");
	roadmap_marker(live, '2');
	experiment_click(window, "insight-experiment-commit");
	g_free(live);
	g_free(history);
	return first;
}

/* EN: Save AI edits via the working project review in data's test scenario.
 * RU: Сохраняет правки ИИ через просмотр рабочего проекта в тестовом сценарии data. */
static gboolean roadmap_apply_working(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-source-review");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-ai-save-edits")), TRUE);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Invert only the last archived hunk, keeping other AI and later user edits. data is unused.
 * RU: Отменяет только последний архивный блок, сохраняя остальные правки ИИ и пользователя. */
static gboolean roadmap_select_hunk(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-inverse-dialog");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	GtkTreeView *tree = GTK_TREE_VIEW(named(dialog, "insight-ai-inverse-blocks"));
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter file;
	g_assert_true(gtk_tree_model_get_iter_first(model, &file));
	gint count = gtk_tree_model_iter_n_children(model, &file);
	g_assert_cmpint(count, >=, 2);
	GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(gtk_tree_view_get_column(tree, 0)));
	gchar *block = g_strdup_printf("0:%d", count - 1);
	g_signal_emit_by_name(cells->data, "toggled", block);
	g_list_free(cells);
	g_free(block);
	g_timeout_add(60, accept_transfer_dialog, "insight-experiment-merge-dialog");
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Open inverse review from the archived AI entry. data is unused.
 * RU: Открывает обратный просмотр из архивной записи ИИ. data не используется. */
static gboolean roadmap_inverse_history(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *history = top("insight-ai-change-history");
	if (!history)
		return G_SOURCE_CONTINUE;
	g_timeout_add(60, roadmap_select_hunk, NULL);
	gtk_dialog_response(GTK_DIALOG(history), GTK_RESPONSE_APPLY);
	return G_SOURCE_REMOVE;
}

/* EN: Run the roadmap fixture in stages, stopping the model and application at completion. data is unused.
 * RU: Выполняет сценарий поэтапно, в конце останавливает модель и приложение. data не используется. */
static gboolean ai_roadmap_step(G_GNUC_UNUSED gpointer data)
{
	static GtkWidget *workflow, *experiments, *run;
	static gchar *first_failure;
	static guint stage;
	if (stage == 0)
	{
		source = document_find_by_filename(path);
		gchar *saved = private_git_object("refs/heads/project-state:files/test_score.c");
		if (!DOC_VALID(source) || !saved)
		{
			g_free(saved);
			return G_SOURCE_CONTINUE;
		}
		g_free(saved);
		window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
		msgwin_compiler_add(COLOR_RED, "%s/source.c:5:2: error: score needs repair", root);
		project_menu_action("insight-ai-fix-build", "insight-ai-window");
		GtkWidget *diagnostic = review;
		g_timeout_add(60, open_roadmap_assistant, NULL);
		click("insight-ai-continue-experiment");
		gtk_widget_destroy(diagnostic);
		review = top("insight-ai-experiment-assistant");
		g_assert_nonnull(review);
		project_send("roadmap-repair", NULL);
	}
	else if (stage == 1)
	{
		workflow = top("insight-ai-experiment-review");
		if (!workflow)
			return G_SOURCE_CONTINUE;
		GtkWidget *checks = named(workflow, "insight-experiment-checks");
		GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(checks));
		if (gtk_tree_model_iter_n_children(model, NULL) < 2)
			return G_SOURCE_CONTINUE;
		assert_source(roadmap_source);
		capture_roadmap(workflow, "GEANY_AI_EXPERIMENT_CAPTURE");
		project_menu_action("insight-ai-experiments-menu", "insight-project-experiments");
		experiments = review;
		gchar *id = roadmap_branch(experiments, "Roadmap repair");
		g_assert_nonnull(id);
		gchar *object = g_strdup_printf("refs/heads/experiments/%s:files/source.c", id);
		gchar *saved = private_git_object(object);
		g_assert_nonnull(saved);
		g_assert_nonnull(strstr(saved, "int value = 2;"));
		g_free(saved);
		g_free(object);
		g_free(id);
		experiment_click(experiments, "insight-experiment-graph-button");
	}
	else if (stage == 2)
	{
		GtkWidget *graph = top("insight-experiment-graph-compare");
		g_assert_nonnull(graph);
		if (!named(graph, "insight-graph-impact-list"))
			return G_SOURCE_CONTINUE;
		assert_roadmap_graph(graph);
		capture_roadmap(graph, "GEANY_AI_GRAPH_CAPTURE");
		gtk_widget_destroy(graph);
		g_timeout_add(60, accept_transfer_dialog, "insight-experiment-merge-dialog");
		experiment_click(workflow, "insight-ai-experiment-transfer");
		gchar *merged = sci_get_contents(source->editor->sci, -1);
		g_assert_nonnull(strstr(merged, "int value = 2;"));
		g_free(merged);
		gchar *journal = private_git_object("refs/heads/ai-changes:record");
		g_assert_nonnull(journal);
		g_assert_nonnull(strstr(journal, "Find the source of these errors"));
		g_free(journal);
		g_timeout_add(60, restore_transfer_choice, NULL);
		experiment_click(experiments, "insight-experiment-restore");
		assert_source(roadmap_source);
		gtk_widget_destroy(workflow);
		gchar *id = roadmap_branch(experiments, "Roadmap repair");
		first_failure = roadmap_regressions(experiments, id);
		g_free(id);
		g_timeout_add(60, experiment_dialog_text, (gpointer)roadmap_command);
		experiment_click(experiments, "insight-experiment-build");
		run = top("insight-experiment-run");
		g_assert_nonnull(run);
	}
	else if (stage == 3)
	{
		if (!named(run, "insight-experiment-checks"))
			return G_SOURCE_CONTINUE;
		g_timeout_add(60, accept_transfer_dialog, "insight-regression-baseline");
		experiment_click(run, "insight-experiment-find-regression");
	}
	else if (stage == 4)
	{
		GtkWidget *regression = top("insight-experiment-regression");
		g_assert_nonnull(regression);
		const gchar *status = gtk_label_get_text(GTK_LABEL(named(regression, "insight-regression-status")));
		if (g_str_has_prefix(status, "Replaying"))
			return G_SOURCE_CONTINUE;
		gchar *expected = g_strdup_printf("First failing revision %.12s", first_failure);
		g_assert_cmpstr(status, ==, expected);
		g_free(expected);
		g_clear_pointer(&first_failure, g_free);
		gtk_widget_destroy(regression);
		gtk_widget_destroy(run);
		gtk_widget_destroy(experiments);
		project_menu_action("insight-ai-edit-project", "insight-ai-window");
		project_send("roadmap-working", "Repair score and update debug output.");
	}
	else if (stage == 5)
	{
		GtkWidget *button = named(review, "insight-ai-review-sources");
		if (!gtk_widget_get_sensitive(button))
			return G_SOURCE_CONTINUE;
		g_timeout_add(60, roadmap_apply_working, NULL);
		click("insight-ai-review-sources");
		gtk_widget_destroy(review);
		gchar *applied = sci_get_contents(source->editor->sci, -1);
		g_assert_nonnull(strstr(applied, "return 42;"));
		gchar *later = g_strconcat("int manual_edit = 1;\n\n", applied, NULL);
		sci_set_text(source->editor->sci, later);
		g_assert_true(document_save_file(source, FALSE));
		g_free(later);
		g_free(applied);
		GtkWidget *toolbar = named(window, "insight-ai-main-toolbar");
		g_signal_emit_by_name(toolbar, "clicked");
		GtkWidget *menu = g_object_get_data(G_OBJECT(toolbar), "insight-ai-action-menu");
		gtk_menu_popdown(GTK_MENU(menu));
		g_timeout_add(60, roadmap_inverse_history, NULL);
		gtk_menu_item_activate(GTK_MENU_ITEM(named(menu, "insight-ai-changes-menu")));
		gchar *reversed = sci_get_contents(source->editor->sci, -1);
		g_assert_nonnull(strstr(reversed, "int value = 2;"));
		g_assert_nonnull(strstr(reversed, "return 7;"));
		g_assert_nonnull(strstr(reversed, "int manual_edit = 1;"));
		g_assert_null(strstr(reversed, "return 42;"));
		g_free(reversed);
		g_subprocess_force_exit(server);
		g_subprocess_wait(server, NULL, NULL);
		g_object_unref(server);
		gtk_main_quit();
		return G_SOURCE_REMOVE;
	}
	stage++;
	return G_SOURCE_CONTINUE;
}
