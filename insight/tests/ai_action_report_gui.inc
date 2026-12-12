/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify report detail from real saved and removed files in the private project history.
 * RU: Проверяет подробности отчёта по реальным сохранённым и удалённым файлам закрытой истории проекта. */

static const gchar *report_temporary_name = "временный file.c";

/* EN: Remove the disposable report fixture after its first snapshot, then wait for the removal record.
 * RU: Удаляет временный файл теста после первого снимка, затем ждёт запись об удалении. */
static gboolean remove_report_fixture(void)
{
	static gboolean removed;
	gchar *object = g_strconcat("refs/heads/project-state:files/", report_temporary_name, NULL);
	gchar *stored = private_git_object(object);
	g_free(object);
	gboolean present = stored != NULL;
	g_free(stored);
	if (!removed && present)
	{
		gchar *temporary = g_build_filename(root, report_temporary_name, NULL);
		g_assert_cmpint(g_unlink(temporary), ==, 0);
		g_free(temporary);
		removed = TRUE;
	}
	return removed && !present;
}

/* EN: Find name in list and verify the counts of changed/added/removed records. Caller owns the resulting row path.
 * RU: Ищет name в list и проверяет числа changed/added/removed. Найденная строка принадлежит вызывающему. */
static GtkTreePath *report_file_path(GtkTreeView *list, const gchar *name, guint changed, guint added, guint removed)
{
	GtkTreeModel *model = gtk_tree_view_get_model(list);
	GtkTreeIter row;
	for (gboolean have_row = gtk_tree_model_get_iter_first(model, &row); have_row;
		have_row = gtk_tree_model_iter_next(model, &row))
	{
		gchar *path;
		guint saves, additions, removals;
		gtk_tree_model_get(model, &row, 0, &path, 1, &saves, 2, &additions, 3, &removals, -1);
		gboolean found = !g_strcmp0(path, name);
		g_free(path);
		if (found)
		{
			g_assert_cmpuint(saves, ==, changed);
			g_assert_cmpuint(additions, ==, added);
			g_assert_cmpuint(removals, ==, removed);
			return gtk_tree_model_get_path(model, &row);
		}
	}
	g_error("Project work report is missing %s", name);
}

/* EN: Verify report's complete and daily file tables and their source navigation through table.
 * RU: Проверяет общий и дневной список файлов report и переход из table к исходникам. */
static void assert_report_files(GtkWidget *report, GtkTreeView *table)
{
	GtkTreeView *files = GTK_TREE_VIEW(named(report, "insight-ai-work-report-files"));
	GtkTreePath *saved = report_file_path(files, "source.c", 1, 1, 0);
	gtk_tree_path_free(saved);
	GtkTreePath *today = gtk_tree_path_new_first();
	gtk_tree_view_row_activated(table, today, gtk_tree_view_get_column(table, 0));
	gtk_tree_path_free(today);
	GtkWidget *scope = named(report, "insight-ai-work-report-file-scope");
	g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(scope)), !=, "All dates in report");
	g_assert_true(gtk_widget_get_mapped(GTK_WIDGET(files)));

	GtkTreePath *gone = report_file_path(files, report_temporary_name, 0, 1, 1);
	GeanyDocument *previous = document_get_current();
	gtk_tree_view_row_activated(files, gone, gtk_tree_view_get_column(files, 0));
	gtk_tree_path_free(gone);
	g_assert_true(document_get_current() == previous);
	GtkWidget *status = named(report, "insight-ai-work-report-file-status");
	g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(status)), ==, "This file is unavailable in the current project.");

	GtkTreePath *helper = report_file_path(files, "helper.c", 0, 1, 0);
	gtk_tree_view_row_activated(files, helper, gtk_tree_view_get_column(files, 0));
	gtk_tree_path_free(helper);
	g_assert_true(g_str_has_suffix(document_get_current()->file_name, "helper.c"));
	gtk_button_clicked(GTK_BUTTON(named(report, "insight-ai-work-report-all-dates")));
	g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(scope)), ==, "All dates in report");
}


/* EN: Return a copy of the comparison buffer named name in window.
 * RU: Возвращает копию буфера сравнения name из window. */
static gchar *report_diff_text(GtkWidget *window, const gchar *name)
{
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(window, name)));
	GtkTextIter first, last;
	gtk_text_buffer_get_bounds(buffer, &first, &last);
	return gtk_text_buffer_get_text(buffer, &first, &last, TRUE);
}

/* EN: Run the report navigation and compare exact private snapshots over successive GUI ticks.
 * report and table are the existing file/day controls, and TRUE completes the report checks.
 * RU: Проверяет переходы и сравнивает точные снимки за несколько шагов GUI.
 * report и table содержат список файлов и дней; TRUE завершает проверки отчёта. */
static gboolean assert_report_history(GtkWidget *report, GtkTreeView *table)
{
	static guint stage;
	GtkTreeView *files = GTK_TREE_VIEW(named(report, "insight-ai-work-report-files"));
	if (stage == 0)
	{
		assert_report_files(report, table);
		GtkTreePath *path = report_file_path(files, "source.c", 1, 1, 0);
		gtk_tree_view_set_cursor(files, path, NULL, FALSE);
		gtk_tree_path_free(path);
		GtkWidget *compare = named(report, "insight-ai-work-report-compare-last");
		g_assert_true(gtk_widget_get_sensitive(compare));
		gtk_button_clicked(GTK_BUTTON(compare));
		stage++;
		return FALSE;
	}

	GtkWidget *diff = top("insight-project-history-diff");
	if (!diff || gtk_widget_get_sensitive(named(diff, "insight-diff-cancel")))
		return FALSE;
	gchar *before = report_diff_text(diff, "insight-diff-left");
	gchar *after = report_diff_text(diff, "insight-diff-right");
	g_assert_cmpstr(before, ==, stage == 1 ? base : stage == 2 ? "" : "int transient_value;\n");
	g_assert_cmpstr(after, ==, stage == 3 ? "" : flow_source);
	g_free(before);
	g_free(after);
	gtk_widget_destroy(diff);

	if (stage == 3)
		return TRUE;
	if (stage == 2)
	{
		GtkTreePath *path = report_file_path(files, report_temporary_name, 0, 1, 1);
		gtk_tree_view_set_cursor(files, path, NULL, FALSE);
		gtk_tree_path_free(path);
	}
	GtkWidget *compare = named(report, stage == 1 ? "insight-ai-work-report-compare-period" :
		"insight-ai-work-report-compare-last");
	g_assert_true(gtk_widget_get_sensitive(compare));
	gtk_button_clicked(GTK_BUTTON(compare));
	stage++;
	return FALSE;
}
