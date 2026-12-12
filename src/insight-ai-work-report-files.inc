/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Present the report's file details and safely open current project sources.
 * RU: Показывает сведения о файлах в отчёте и безопасно открывает текущие исходники проекта. */

/* EN: Fill view's file list with day or all recorded dates when day is NULL.
 * RU: Заполняет список файлов view за day либо за весь период при day равном NULL. */
static void show_report_files(WorkReport *view, const ReportDay *day)
{
	view->file_day = day;
	GHashTable *files = day ? day->files : view->files;
	GtkTreeSortable *sortable = GTK_TREE_SORTABLE(view->file_table);
	gint column = 0;
	GtkSortType direction = GTK_SORT_ASCENDING;
	gtk_tree_sortable_get_sort_column_id(sortable, &column, &direction);
	gtk_tree_sortable_set_sort_column_id(sortable, GTK_TREE_SORTABLE_UNSORTED_SORT_COLUMN_ID, direction);
	gtk_list_store_clear(view->file_table);
	GHashTableIter iter;
	gpointer key, value;
	g_hash_table_iter_init(&iter, files);
	while (g_hash_table_iter_next(&iter, &key, &value))
	{
		const gchar *path = key;
		const ReportFileActivity *activity = value;
		const guint *counts = activity->counts;
		const gchar *label = *path ? path : insight_tr("Other project entries");
		GtkTreeIter row;
		gtk_list_store_insert_with_values(view->file_table, &row, -1, 0, label,
			1, counts[SAVED], 2, counts[ADDED], 3, counts[REMOVED], 4, path, -1);
	}
	gtk_tree_sortable_set_sort_column_id(sortable, column, direction);
	gtk_label_set_text(GTK_LABEL(view->file_scope), day ? day->date : insight_tr("All dates in report"));
	const gchar *message = "";
	if (view->limited_details)
		message = "The file list reached its detail limit.";
	else if (!g_hash_table_size(files))
		message = "No file operations were recorded for these dates.";
	gtk_label_set_text(GTK_LABEL(view->file_status), insight_tr(message));
	report_diff_controls(view);
}

/* EN: Switch from list's day at path to its file details in data. column is unused.
 * RU: Открывает сведения о файлах за день path в list. data хранит отчёт, column не используется. */
static void report_day_activated(GtkTreeView *list, GtkTreePath *path,
	G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer data)
{
	WorkReport *view = data;
	GtkTreeModel *model = gtk_tree_view_get_model(list);
	GtkTreeIter row;
	if (!gtk_tree_model_get_iter(model, &row, path))
		return;
	gchar *date;
	gtk_tree_model_get(model, &row, 0, &date, -1);
	const ReportDay *day = g_hash_table_lookup(view->days, date);
	g_free(date);
	if (!day)
		return;
	show_report_files(view, day);
	gtk_notebook_set_current_page(GTK_NOTEBOOK(view->notebook), 1);
}

/* EN: Reset data's file list to the complete period. button is unused.
 * RU: Возвращает список файлов data ко всему периоду. button не используется. */
static void report_all_files(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	WorkReport *view = data;
	if (view->rows)
		show_report_files(view, NULL);
}

/* EN: Open list's file at path in the active project from data. column is unused.
 * Deleted, out-of-project or renamed-root paths stay in the report without navigation.
 * RU: Открывает файл path из list в активном проекте data. column не используется.
 * Удалённые и чужие пути остаются в отчёте без перехода. */
static void report_file_activated(GtkTreeView *list, GtkTreePath *path,
	G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer data)
{
	WorkReport *view = data;
	GtkTreeModel *model = gtk_tree_view_get_model(list);
	GtkTreeIter row;
	if (!gtk_tree_model_get_iter(model, &row, path))
		return;
	gchar *relative;
	gtk_tree_model_get(model, &row, 4, &relative, -1);
	gchar *current = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(view->project, app->project->file_name) &&
		!g_strcmp0(view->root, current);
	gchar *absolute = same ? insight_ai_action_path(view->root, relative) : NULL;
	gchar *native = absolute ? g_filename_from_utf8(absolute, -1, NULL, NULL, NULL) : NULL;
	GeanyDocument *doc = native ? document_open_file(native, FALSE, NULL, NULL) : NULL;
	if (DOC_VALID(doc))
	{
		gtk_label_set_text(GTK_LABEL(view->file_status), view->limited_details ?
			insight_tr("The file list reached its detail limit.") : "");
		gtk_window_present(GTK_WINDOW(main_widgets.window));
	}
	else
		gtk_label_set_text(GTK_LABEL(view->file_status), insight_tr("This file is unavailable in the current project."));
	g_free(native);
	g_free(absolute);
	g_free(current);
	g_free(relative);
}

/* EN: Build the report navigation and read-only file detail table for view.
 * RU: Создаёт элементы навигации и таблицу файлов только для чтения в view. */
static GtkWidget *report_file_page(WorkReport *view)
{
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 6);
	view->file_scope = gtk_label_new(insight_tr("All dates in report"));
	gtk_widget_set_name(view->file_scope, "insight-ai-work-report-file-scope");
	gtk_box_pack_start(GTK_BOX(bar), view->file_scope, FALSE, FALSE, 6);
	GtkWidget *all = gtk_button_new_with_label(insight_tr("Show all dates"));
	gtk_widget_set_name(all, "insight-ai-work-report-all-dates");
	gtk_box_pack_end(GTK_BOX(bar), all, FALSE, FALSE, 6);
	g_signal_connect(all, "clicked", G_CALLBACK(report_all_files), view);
	view->file_table = gtk_list_store_new(5, G_TYPE_STRING, G_TYPE_UINT, G_TYPE_UINT, G_TYPE_UINT, G_TYPE_STRING);
	gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(view->file_table), 0, GTK_SORT_ASCENDING);
	GtkWidget *table = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view->file_table));
	view->file_list = table;
	gtk_widget_set_name(table, "insight-ai-work-report-files");
	const gchar *titles[] = {"Project file", "Changes", "Additions", "Removals"};
	for (guint n = 0; n < G_N_ELEMENTS(titles); n++)
	{
		GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(insight_tr(titles[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
		gtk_tree_view_column_set_sort_column_id(column, n);
		gtk_tree_view_column_set_resizable(column, TRUE);
		gtk_tree_view_append_column(GTK_TREE_VIEW(table), column);
	}
	g_signal_connect(table, "row-activated", G_CALLBACK(report_file_activated), view);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), table);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_box_pack_start(GTK_BOX(box), actions, FALSE, FALSE, 4);
	view->compare_period = gtk_button_new_with_label(insight_tr("Compare period"));
	gtk_widget_set_name(view->compare_period, "insight-ai-work-report-compare-period");
	gtk_box_pack_start(GTK_BOX(actions), view->compare_period, FALSE, FALSE, 4);
	view->compare_latest = gtk_button_new_with_label(insight_tr("Compare last change"));
	gtk_widget_set_name(view->compare_latest, "insight-ai-work-report-compare-last");
	gtk_box_pack_start(GTK_BOX(actions), view->compare_latest, FALSE, FALSE, 4);
	g_signal_connect(view->compare_period, "clicked", G_CALLBACK(report_compare), view);
	g_signal_connect(view->compare_latest, "clicked", G_CALLBACK(report_compare), view);
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(table)), "changed", G_CALLBACK(report_file_selection), view);
	report_diff_controls(view);
	view->file_status = gtk_label_new(NULL);
	gtk_widget_set_name(view->file_status, "insight-ai-work-report-file-status");
	gtk_label_set_line_wrap(GTK_LABEL(view->file_status), TRUE);
	gtk_box_pack_start(GTK_BOX(box), view->file_status, FALSE, FALSE, 4);
	return box;
}
