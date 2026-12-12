/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise committed check comparison, three-way merge and full-batch Git restore in GTK.
 * RU: Проверяет сравнение проверок, трёхстороннее слияние и полный откат пакета из Git в GTK. */

/* EN: Confirm the dialog identified by data.
 * RU: Подтверждает окно с идентификатором data. */
static gboolean accept_transfer_dialog(gpointer data)
{
	GtkWidget *dialog = top(data);
	g_assert_nonnull(dialog);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Verify that the snapshot viewer shows the previously committed source. data is unused.
 * RU: Проверяет просмотр ранее закоммиченного файла. data не используется. */
static gboolean assert_committed_check_source(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-check-committed-source");
	g_assert_nonnull(dialog);
	gchar *text = report_diff_text(dialog, "insight-check-source-text");
	g_assert_cmpstr(text, ==, "int experiment_a = 9;\n");
	g_free(text);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
	return G_SOURCE_REMOVE;
}

static gboolean close_check_comparison(gpointer data);

/* EN: Open the resolved diagnostic in the old run and check its snapshot. data is unused.
 * RU: Открывает устранённую диагностику старого запуска и проверяет снимок. data не используется. */
static gboolean assert_resolved_check(G_GNUC_UNUSED gpointer data)
{
	GtkTreeView *tree = GTK_TREE_VIEW(named(top("insight-check-comparison"), "insight-check-diff"));
	g_assert_nonnull(tree);
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter row;
	g_assert_true(gtk_tree_model_get_iter_first(model, &row));
	g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 1);
	gchar *status, *name;
	gtk_tree_model_get(model, &row, 0, &status, 1, &name, -1);
	g_assert_cmpstr(status, ==, "Resolved diagnostic");
	g_assert_cmpstr(name, ==, "source.c");
	g_free(status);
	g_free(name);
	gtk_tree_selection_select_iter(gtk_tree_view_get_selection(tree), &row);
	GtkWidget *dialog = gtk_widget_get_toplevel(GTK_WIDGET(tree));
	g_timeout_add(50, assert_committed_check_source, NULL);
	g_timeout_add(120, close_check_comparison, NULL);
	gtk_dialog_response(GTK_DIALOG(dialog), 1);
	return G_SOURCE_REMOVE;
}

/* EN: Close the run comparison after the older source has been verified. data is unused.
 * RU: Закрывает сравнение после проверки старого исходника. data не используется. */
static gboolean close_check_comparison(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-check-comparison");
	if (top("insight-check-committed-source"))
		return G_SOURCE_CONTINUE;
	g_assert_nonnull(dialog);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
	return G_SOURCE_REMOVE;
}

/* EN: Review the planned additions, removals and renames before applying the batch. data is unused.
 * RU: Проверяет добавления, удаления и переименования перед переносом. data не используется. */
static gboolean assert_merge_plan(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-experiment-merge-dialog");
	GtkTreeView *table = GTK_TREE_VIEW(named(dialog, "insight-experiment-merge-plan"));
	GtkTreeModel *model = gtk_tree_view_get_model(table);
	GtkTreeIter row;
	guint categories = 0;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *status;
		gtk_tree_model_get(model, &row, 2, &status, -1);
		if (!strcmp(status, "Modify"))
			categories |= 1;
		else if (!strcmp(status, "Add"))
			categories |= 2;
		else if (!strcmp(status, "Delete"))
			categories |= 4;
		else if (!strcmp(status, "Rename"))
			categories |= 8;
		g_free(status);
	}
	g_assert_cmpuint(categories, ==, 15);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Verify that the overlapping edit is a conflict excluded from the plan. data is unused.
 * RU: Проверяет, что пересекающаяся правка отмечена конфликтом и исключена. data не используется. */
static gboolean assert_merge_conflict(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-experiment-merge-dialog");
	GtkTreeView *table = GTK_TREE_VIEW(named(dialog, "insight-experiment-merge-plan"));
	GtkTreeModel *model = gtk_tree_view_get_model(table);
	GtkTreeIter row;
	gboolean conflict = FALSE;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *path, *status;
		gboolean include;
		gtk_tree_model_get(model, &row, 0, &include, 1, &path, 2, &status, -1);
		if (!strcmp(path, "merge-contents.c"))
		{
			g_assert_cmpstr(status, ==, "Resolve conflict…");
			g_assert_false(include);
			conflict = TRUE;
		}
		g_free(path);
		g_free(status);
	}
	g_assert_true(conflict);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);
	return G_SOURCE_REMOVE;
}

/* EN: Accept the newest restore point and then its file review. data is unused.
 * RU: Выбирает последнюю точку восстановления и подтверждает список файлов. data не используется. */
static gboolean restore_transfer_choice(G_GNUC_UNUSED gpointer data)
{
	g_timeout_add(50, accept_transfer_dialog, "insight-experiment-restore-preview");
	return accept_transfer_dialog("insight-experiment-restore-dialog");
}

static const gchar *merge_base = "int first = 0;\nint one;\nint two;\nint three;\nint last = 0;\n";

/* EN: Exercise a disjoint text merge, a rename, deletion, addition and batch restore in experiments.
 * RU: Проверяет слияние независимых правок, переименование, удаление, добавление и откат в experiments. */
static void assert_merge_restore(GtkWidget *experiments)
{
	g_timeout_add(50, experiment_dialog_text, (gpointer)"Transfer fixture");
	experiment_click(experiments, "insight-experiment-new");
	const gchar *id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(named(experiments, "insight-experiment-branches")));
	gchar *history = fixture_history_directory();
	gchar *tree = g_build_filename(history, "experiments", id, "files", NULL);
	gchar *branch_edit = g_build_filename(tree, "merge-contents.c", NULL);
	gchar *old = g_build_filename(tree, "merge old.c", NULL);
	gchar *renamed = g_build_filename(tree, "merge renamed.c", NULL);
	gchar *added = g_build_filename(tree, "merge-added.c", NULL);
	gchar *deleted = g_build_filename(tree, "merge-drop.c", NULL);
	g_assert_true(g_file_set_contents(branch_edit, "int first = 1;\nint one;\nint two;\nint three;\nint last = 0;\n", -1, NULL));
	g_assert_cmpint(g_rename(old, renamed), ==, 0);
	g_assert_cmpint(g_unlink(deleted), ==, 0);
	g_assert_true(g_file_set_contents(added, "int added_to_project;\n", -1, NULL));
	experiment_click(experiments, "insight-experiment-commit");

	gchar *live = g_build_filename(root, "merge-contents.c", NULL);
	GeanyDocument *doc = document_open_file(live, FALSE, NULL, NULL);
	const gchar *overlap = "int first = 2;\nint one;\nint two;\nint three;\nint last = 0;\n";
	sci_set_text(doc->editor->sci, overlap);
	g_assert_true(document_save_file(doc, FALSE));
	g_timeout_add(50, assert_merge_conflict, NULL);
	experiment_click(experiments, "insight-experiment-merge");
	assert_experiment_text(doc, overlap);
	const gchar *ours = "int first = 0;\nint one;\nint two;\nint three;\nint last = 2;\n";
	sci_set_text(doc->editor->sci, ours);
	g_assert_true(document_save_file(doc, FALSE));
	g_timeout_add(50, assert_merge_plan, NULL);
	experiment_click(experiments, "insight-experiment-merge");
	gchar *live_old = g_build_filename(root, "merge old.c", NULL);
	gchar *live_renamed = g_build_filename(root, "merge renamed.c", NULL);
	gchar *live_added = g_build_filename(root, "merge-added.c", NULL);
	gchar *live_deleted = g_build_filename(root, "merge-drop.c", NULL);
	assert_experiment_text(doc, "int first = 1;\nint one;\nint two;\nint three;\nint last = 2;\n");
	g_assert_false(g_file_test(live_old, G_FILE_TEST_EXISTS));
	g_assert_true(g_file_test(live_renamed, G_FILE_TEST_IS_REGULAR));
	g_assert_true(g_file_test(live_added, G_FILE_TEST_IS_REGULAR));
	g_assert_false(g_file_test(live_deleted, G_FILE_TEST_EXISTS));

	g_assert_true(g_file_set_contents(live_added, "int later_edit;\n", -1, NULL));
	g_timeout_add(50, restore_transfer_choice, NULL);
	experiment_click(experiments, "insight-experiment-restore");
	g_assert_false(g_file_test(live_old, G_FILE_TEST_EXISTS));
	g_assert_false(g_file_test(live_deleted, G_FILE_TEST_EXISTS));
	assert_experiment_text(doc, "int first = 1;\nint one;\nint two;\nint three;\nint last = 2;\n");
	g_assert_true(g_file_set_contents(live_added, "int added_to_project;\n", -1, NULL));
	g_timeout_add(50, restore_transfer_choice, NULL);
	experiment_click(experiments, "insight-experiment-restore");
	assert_experiment_text(doc, ours);
	g_assert_true(g_file_test(live_old, G_FILE_TEST_IS_REGULAR));
	g_assert_false(g_file_test(live_renamed, G_FILE_TEST_EXISTS));
	g_assert_false(g_file_test(live_added, G_FILE_TEST_EXISTS));
	g_assert_true(g_file_test(live_deleted, G_FILE_TEST_IS_REGULAR));

	g_free(live_deleted);
	g_free(live_added);
	g_free(live_renamed);
	g_free(live_old);
	g_free(live);
	g_free(deleted);
	g_free(added);
	g_free(renamed);
	g_free(old);
	g_free(branch_edit);
	g_free(tree);
	g_free(history);
}
