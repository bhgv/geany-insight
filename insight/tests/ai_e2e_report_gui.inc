/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Import a portable end-to-end report and follow a request across browser and server rows.
 * RU: Открывает переносимый сквозной отчёт и прослеживает запрос между браузером и сервером. */

typedef struct { const gchar *file; guint stage; } TraceFixture;

/* EN: Respond to the chooser and verify correlation filtering and source navigation for data's trace.
 * RU: Выбирает файл и проверяет фильтрацию по запросу и переход к исходнику в трассе data. */
static gboolean trace_fixture_step(gpointer data)
{
	TraceFixture *fixture = data;
	GtkWidget *chooser = top("insight-ai-e2e-file");
	if (fixture->stage == 0 && chooser)
	{
		g_assert_true(gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(chooser), fixture->file));
		fixture->stage++;
		return G_SOURCE_CONTINUE;
	}
	if (fixture->stage == 1 && chooser)
	{
		gtk_dialog_response(GTK_DIALOG(chooser), GTK_RESPONSE_ACCEPT);
		return G_SOURCE_CONTINUE;
	}
	GtkWidget *dialog = top("insight-ai-e2e-report");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	GtkTreeView *table = GTK_TREE_VIEW(named(dialog, "insight-ai-e2e-events"));
	GtkTreeModel *model = gtk_tree_view_get_model(table);
	GtkTreeSelection *selection = gtk_tree_view_get_selection(table);
	GtkTreeIter row;
	if (fixture->stage == 1)
	{
		g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 5);
		g_assert_nonnull(named(dialog, "insight-ai-e2e-save-race"));
		g_assert_nonnull(named(dialog, "insight-ai-e2e-timeline"));
		g_assert_nonnull(named(dialog, "insight-ai-e2e-compare"));
		g_assert_cmpstr(gtk_tree_view_column_get_title(gtk_tree_view_get_column(table, 0)), ==, "Elapsed (ms)");
		g_assert_true(gtk_tree_model_get_iter_first(model, &row));
		gchar *elapsed = NULL;
		gtk_tree_model_get(model, &row, 8, &elapsed, -1);
		g_assert_cmpstr(elapsed, ==, "12");
		g_free(elapsed);
		gtk_tree_selection_select_iter(selection, &row);
		fixture->stage++;
		gtk_dialog_response(GTK_DIALOG(dialog), 1);
		return G_SOURCE_CONTINUE;
	}
	g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 3);
	g_assert_true(gtk_tree_model_iter_nth_child(model, &row, NULL, 2));
	gtk_tree_selection_select_iter(selection, &row);
	fixture->stage++;
	gtk_dialog_response(GTK_DIALOG(dialog), 2);
	return G_SOURCE_REMOVE;
}

/* EN: Run the real toolbar import with sanitized TSV fixture and verify a source jump in the active project.
 * RU: Открывает тестовый TSV через тулбар и проверяет переход в исходник открытого проекта. */
static void check_trace_import(void)
{
	gchar *file = g_build_filename(root, "portable-trace.tsv", NULL);
	const gchar *report = "E2E-REPORT\t1\t\tfixture\n"
		"E2E\tBROWSER\tSubmit\t1\tr1\t200\t\t0\tleft · POST /entries\t12\n"
		"E2E\tSERVER\tSubmit\t1\tr1\thandler\tsource.ts\t3\tprocess entry\n"
		"E2E\tWORKER\tSubmit\t1\tr1\tworker\tsource.ts\t3\tdeliver\t14\n"
		"E2E\tRECEIVER\tSubmit\t2\tr1\tlog\t\t0\tseparate repeat\n"
		"E2E\tDATABASE\tSubmit\t1\t\tpass\t\t0\trows 2/2\nE2E-RACE-PLAN\t1\teyJ2ZXJzaW9uIjoxfQo=\nE2E-END\t0\n";
	g_assert_true(g_file_set_contents(file, report, -1, NULL));
	TraceFixture fixture = {file, 0};
	g_timeout_add(50, trace_fixture_step, &fixture);
	GtkWidget *button = named(window, "insight-ai-main-toolbar");
	g_signal_emit_by_name(button, "clicked");
	GtkWidget *menu = g_object_get_data(G_OBJECT(button), "insight-ai-action-menu");
	gtk_menu_popdown(GTK_MENU(menu));
	gtk_menu_item_activate(GTK_MENU_ITEM(named(menu, "insight-ai-e2e-open")));
	g_assert_cmpuint(fixture.stage, ==, 3);
	g_assert_cmpint(sci_get_current_line(source->editor->sci), ==, 2);
	g_free(file);
}
