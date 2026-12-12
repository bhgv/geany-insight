/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise multi-file Git experiments, builds, AI corrections and check history through GTK.
 * RU: Проверяет многофайловые ветки, сборки, правки ИИ и журнал через GTK. */

/* EN: Enter data in the visible experiment dialog and accept it.
 * RU: Вводит data в открытом диалоге эксперимента и подтверждает его. */
static gboolean experiment_dialog_text(gpointer data)
{
	GtkWidget *entry = NULL;
	GList *windows = gtk_window_list_toplevels();
	for (GList *item = windows; item && !entry; item = item->next)
		if (gtk_widget_get_visible(item->data))
			entry = named(item->data, "insight-experiment-entry");
	g_list_free(windows);
	g_assert_nonnull(entry);
	gtk_entry_set_text(GTK_ENTRY(entry), data);
	gtk_dialog_response(GTK_DIALOG(gtk_widget_get_toplevel(entry)), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Click command button name in window.
 * RU: Нажимает кнопку команды name в window. */
static void experiment_click(GtkWidget *window, const gchar *name)
{
	GtkWidget *button = named(window, name);
	g_assert_nonnull(button);
	g_assert_true(gtk_widget_get_sensitive(button));
	gtk_button_clicked(GTK_BUTTON(button));
}

/* EN: Select the two experiment fixture paths in list. Return their selected count.
 * RU: Выбирает два тестовых пути эксперимента в list. Возвращает число выделенных строк. */
static guint select_experiment_files(GtkTreeView *list)
{
	GtkTreeModel *model = gtk_tree_view_get_model(list);
	GtkTreeSelection *selection = gtk_tree_view_get_selection(list);
	GtkTreeIter row;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *name;
		gtk_tree_model_get(model, &row, 0, &name, -1);
		if (!g_strcmp0(name, "source.c") || !g_strcmp0(name, "helper.c"))
			gtk_tree_selection_select_iter(selection, &row);
		g_free(name);
	}
	return gtk_tree_selection_count_selected_rows(selection);
}

/* EN: Compare the editor doc with expected text.
 * RU: Проверяет текст редактора doc по expected. */
static void assert_experiment_text(GeanyDocument *doc, const gchar *expected)
{
	g_assert_nonnull(doc);
	gchar *text = sci_get_contents(doc->editor->sci, -1);
	g_assert_cmpstr(text, ==, expected);
	g_free(text);
}

/* EN: Verify report includes the saved experiment check without rerunning it.
 * RU: Проверяет наличие сохранённой проверки в report без повторного запуска. */
static void assert_report_has_check(GtkWidget *report)
{
	GtkTreeView *table = GTK_TREE_VIEW(named(report, "insight-experiment-checks"));
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(table), NULL), >=, 1);
}

#include "ai_experiment_transfer_gui.inc"

/* EN: Drive an isolated experiment through a failed build and an applied AI edit, then reopen its history.
 * Return TRUE at completion. Run from the report fixture after its private Git has populated.
 * RU: Проверяет изолированный эксперимент через ошибку сборки и применение правки ИИ, затем открывает журнал.
 * Возвращает TRUE при завершении. Запускается после заполнения закрытого Git тестового проекта. */
static gboolean assert_experiment_workflow(void)
{
	static guint stage;
	static GtkWidget *experiments, *run, *assistant;
	static GeanyDocument *branch_source, *branch_helper;
	static gchar *original, *original_helper;
	const gchar *branch_a = "int experiment_a = 9;\n";
	const gchar *branch_b = "int experiment_b = 13;\n";
	if (stage == 0)
	{
		GtkWidget *previous_review = review;
		project_menu_action("insight-ai-experiments-menu", "insight-project-experiments");
		experiments = review;
		review = previous_review;
		g_timeout_add(50, experiment_dialog_text, (gpointer)"Two-file experiment");
		experiment_click(experiments, "insight-experiment-new");
		GtkTreeView *list = GTK_TREE_VIEW(named(experiments, "insight-experiment-files"));
		g_assert_cmpuint(select_experiment_files(list), ==, 2);
		experiment_click(experiments, "insight-experiment-open");
		GeanyDocument *branch_tab = document_get_current();
		g_assert_nonnull(strstr(branch_tab->file_name, ".pdb.history"));
		gchar *branch_root = g_path_get_dirname(branch_tab->file_name);
		gchar *a = g_build_filename(branch_root, "source.c", NULL);
		gchar *b = g_build_filename(branch_root, "helper.c", NULL);
		branch_source = document_open_file(a, FALSE, NULL, NULL);
		branch_helper = document_open_file(b, FALSE, NULL, NULL);
		g_assert_true(branch_source != source);
		g_assert_nonnull(branch_helper);
		sci_set_text(branch_source->editor->sci, branch_a);
		sci_set_text(branch_helper->editor->sci, branch_b);
		g_assert_true(document_save_file(branch_source, FALSE));
		g_assert_true(document_save_file(branch_helper, FALSE));
		experiment_click(experiments, "insight-experiment-commit");
		g_assert_nonnull(strstr(gtk_label_get_text(GTK_LABEL(named(experiments, "insight-experiment-status"))),
			"recorded in Git"));
		GtkComboBox *branches = GTK_COMBO_BOX(named(experiments, "insight-experiment-branches"));
		GtkComboBox *against = GTK_COMBO_BOX(named(experiments, "insight-experiment-compare-with"));
		gchar *first_id = g_strdup(gtk_combo_box_get_active_id(branches));
		g_timeout_add(50, experiment_dialog_text, (gpointer)"Baseline experiment");
		experiment_click(experiments, "insight-experiment-new");
		gchar *second_id = g_strdup(gtk_combo_box_get_active_id(branches));
		g_assert_cmpstr(first_id, !=, second_id);
		g_assert_true(gtk_combo_box_set_active_id(branches, first_id));
		g_assert_true(gtk_combo_box_set_active_id(against, second_id));
		GtkToggleButton *differences = GTK_TOGGLE_BUTTON(named(experiments, "insight-experiment-differences"));
		gtk_toggle_button_set_active(differences, TRUE);
		g_assert_cmpuint(select_experiment_files(list), ==, 2);
		g_assert_false(gtk_widget_get_sensitive(named(experiments, "insight-experiment-apply")));
		experiment_click(experiments, "insight-experiment-compare");
		GtkWidget *comparison = top("insight-project-history-diff");
		g_assert_nonnull(comparison);
		gtk_widget_destroy(comparison);
		gtk_combo_box_set_active_id(against, "working");
		gtk_toggle_button_set_active(differences, FALSE);
		g_free(second_id);
		g_free(first_id);
		g_assert_cmpuint(select_experiment_files(list), ==, 2);

		gchar *helper_path = g_build_filename(root, "helper.c", NULL);
		GeanyDocument *helper = document_open_file(helper_path, FALSE, NULL, NULL);
		original = sci_get_contents(source->editor->sci, -1);
		original_helper = sci_get_contents(helper->editor->sci, -1);
		experiment_click(experiments, "insight-experiment-apply");
		assert_experiment_text(source, branch_a);
		assert_experiment_text(helper, branch_b);
		SEND(source->editor->sci, SCI_UNDO, 0, 0);
		SEND(helper->editor->sci, SCI_UNDO, 0, 0);
		assert_experiment_text(source, original);
		assert_experiment_text(helper, original_helper);

		g_timeout_add(50, experiment_dialog_text,
			(gpointer)"if grep -q 'experiment_a = 17' source.c; then echo 'fixture passed'; exit 0; fi; test -f helper.c && printf 'source.c:1: error: fixture failure\\n'; exit 2");
		experiment_click(experiments, "insight-experiment-build");
		run = top("insight-experiment-run");
		g_assert_nonnull(run);
		g_free(helper_path);
		g_free(branch_root);
		g_free(a);
		g_free(b);
		stage++;
		return FALSE;
	}
	if (stage == 1)
	{
		GtkWidget *diagnostics = named(run, "insight-experiment-diagnostics");
		if (!diagnostics)
			return FALSE;
		gchar *output = report_diff_text(run, "insight-experiment-output");
		g_assert_nonnull(strstr(output, "error: fixture failure"));
		g_free(output);
		experiment_click(run, "insight-experiment-fix");
		g_assert_true(document_get_current() == branch_source);
		assistant = top("insight-editor-ai-window");
		g_assert_nonnull(assistant);
		gtk_combo_box_set_active(GTK_COMBO_BOX(named(assistant, "insight-editor-ai-provider")), 4);
		gtk_entry_set_text(GTK_ENTRY(named(assistant, "insight-editor-ai-endpoint")), endpoint);
		gtk_entry_set_text(GTK_ENTRY(named(assistant, "insight-editor-ai-model")), "experiment-fix");
		stage++;
		return FALSE;
	}
	if (stage < 4 && gtk_widget_get_sensitive(named(assistant, "insight-diff-cancel")))
		return FALSE;
	if (stage == 2)
	{
		experiment_click(assistant, "insight-editor-ai-send");
		stage++;
		return FALSE;
	}
	if (stage == 3)
	{
		GtkWidget *apply = named(assistant, "insight-diff-ai-apply");
		if (!gtk_widget_get_sensitive(apply) ||
			GPOINTER_TO_INT(g_object_get_data(G_OBJECT(assistant), "insight-editor-ai-busy")))
			return FALSE;
		gtk_button_clicked(GTK_BUTTON(apply));
		assert_experiment_text(branch_source, "int experiment_a = 17;\n");
		assert_experiment_text(source, original);
		gtk_widget_destroy(assistant);
		experiment_click(run, "insight-experiment-refresh-check");
		experiment_click(run, "insight-experiment-view-edit");
		GtkWidget *diff = top("insight-ai-change-diff");
		g_assert_nonnull(diff);
		gchar *request = report_diff_text(diff, "insight-diff-ai-explanation");
		g_assert_nonnull(strstr(request, "experiment build error"));
		g_free(request);
		gtk_widget_destroy(diff);

		g_assert_true(document_save_file(branch_source, FALSE));
		experiment_click(experiments, "insight-experiment-commit");
		experiment_click(run, "insight-experiment-rerun");
		gtk_widget_destroy(run);
		run = top("insight-experiment-run");
		g_assert_nonnull(run);
		stage++;
		return FALSE;
	}
	if (!named(run, "insight-experiment-checks"))
		return FALSE;
	assert_report_has_check(run);
	gchar *output = report_diff_text(run, "insight-experiment-output");
	g_assert_nonnull(strstr(output, "Previous check:"));
	g_assert_nonnull(strstr(output, "fixture passed"));
	g_free(output);
	g_timeout_add(50, accept_transfer_dialog, "insight-check-baseline-dialog");
	g_timeout_add(100, assert_resolved_check, NULL);
	experiment_click(run, "insight-experiment-compare-checks");
	gtk_widget_destroy(run);
	assert_merge_restore(experiments);
	gtk_widget_destroy(experiments);
	g_assert_true(document_open_file(path, FALSE, NULL, NULL) == source);
	g_free(original_helper);
	g_free(original);
	return TRUE;
}
