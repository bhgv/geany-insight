/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Native table and details for experiment checks in the work report and build window.
 * RU: Таблица и подробности проверок экспериментов в отчёте и окне сборки. */

/* EN: Add directory's checks between first and last to table, optionally restricted to experiment.
 * RU: Добавляет в table проверки directory от first до last с необязательным отбором по experiment. */
static void fill_checks(GtkListStore *table, const gchar *directory, gint64 first, gint64 last,
	const gchar *experiment)
{
	GPtrArray *ids = insight_experiment_records(directory, "checks");
	for (guint n = 0; n < ids->len; n++)
	{
		const gchar *id = ids->pdata[n];
		GKeyFile *record = insight_experiment_load(directory, "checks", id);
		if (!record)
			continue;
		gint64 timestamp = g_key_file_get_int64(record, "run", "time", NULL);
		gchar *branch = g_key_file_get_string(record, "run", "experiment", NULL);
		GDateTime *time = timestamp >= first && timestamp <= last &&
			(!experiment || !g_strcmp0(branch, experiment)) ? g_date_time_new_from_unix_local(timestamp) : NULL;
		if (time)
		{
			GKeyFile *metadata = insight_experiment_load(directory, "experiment-records", branch);
			gchar *name = metadata ? g_key_file_get_string(metadata, "experiment", "name", NULL) : NULL;
			gchar *tip = g_key_file_get_string(record, "run", "commit", NULL);
			gchar *short_tip = g_strndup(tip ? tip : "", 12);
			gchar *date = g_date_time_format(time, "%Y-%m-%d %H:%M:%S");
			gint exit_code = g_key_file_get_integer(record, "run", "status", NULL);
			const gchar *status = exit_code == 0 ? "Passed" : exit_code < 0 ? "Stopped" : "Failed";
			gtk_list_store_insert_with_values(table, NULL, -1, CHECK_TIME, date, CHECK_NAME, name ? name : branch,
				CHECK_STATUS, insight_tr(status), CHECK_COMMIT, short_tip, CHECK_ID, id, CHECK_SORT,
				g_key_file_get_int64(record, "run", "time-us", NULL), -1);
			g_free(date);
			g_free(short_tip);
			g_free(tip);
			g_free(name);
			g_clear_pointer(&metadata, g_key_file_unref);
			g_date_time_unref(time);
		}
		g_free(branch);
		g_key_file_unref(record);
	}
	g_ptr_array_unref(ids);
}

/* EN: Wrap child in a scroll view of at least height for a check page.
 * RU: Помещает child в область прокрутки высотой от height для страницы проверок. */
static GtkWidget *audit_scroll(GtkWidget *child, gint height)
{
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_size_request(scroll, -1, height);
	gtk_container_add(GTK_CONTAINER(scroll), child);
	return scroll;
}

/* EN: Pack a command with label into bar and connect its callback to data.
 * RU: Добавляет в bar команду label и подключает callback к data. */
static GtkWidget *audit_button(GtkWidget *bar, const gchar *label, GCallback callback, gpointer data)
{
	GtkWidget *button = gtk_button_new_with_label(insight_tr(label));
	gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
	g_signal_connect(button, "clicked", callback, data);
	return button;
}

/* EN: Build a check browser for directory and inclusive timestamps first to last, or just experiment if given.
 * RU: Создаёт просмотр проверок directory за время от first до last включительно либо только для experiment. */
GtkWidget *insight_experiment_runs_page(const gchar *directory, gint64 first, gint64 last, const gchar *experiment)
{
	AuditView *view = g_new0(AuditView, 1);
	view->directory = g_strdup(directory);
	view->experiment = g_strdup(experiment);
	view->first = first;
	view->last = last;
	view->page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	g_object_set_data_full(G_OBJECT(view->page), "experiment-audit", view, free_audit);
	GtkListStore *table = gtk_list_store_new(CHECK_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT64);
	view->checks_model = table;
	fill_checks(table, directory, first, last, experiment);
	gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(table), CHECK_SORT, GTK_SORT_DESCENDING);
	view->checks = gtk_tree_view_new_with_model(GTK_TREE_MODEL(table));
	gtk_widget_set_name(view->checks, "insight-experiment-checks");
	const gchar *columns[] = {"Time", "Experiment", "Status", "Commit"};
	for (guint n = 0; n < G_N_ELEMENTS(columns); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view->checks), -1,
			insight_tr(columns[n]), gtk_cell_renderer_text_new(), "text", n, NULL);
	gtk_box_pack_start(GTK_BOX(view->page), audit_scroll(view->checks, 115), FALSE, TRUE, 0);

	GtkWidget *pane = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
	gtk_box_pack_start(GTK_BOX(view->page), pane, TRUE, TRUE, 0);
	view->log = gtk_text_view_new();
	gtk_widget_set_name(view->log, "insight-experiment-output");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view->log), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view->log), TRUE);
	gtk_paned_pack1(GTK_PANED(pane), audit_scroll(view->log, 120), TRUE, FALSE);
	view->diagnostics = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_INT);
	view->locations = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view->diagnostics));
	gtk_widget_set_name(view->locations, "insight-experiment-diagnostics");
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view->locations), -1,
		insight_tr("File"), gtk_cell_renderer_text_new(), "text", 0, NULL);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view->locations), -1,
		insight_tr("Line"), gtk_cell_renderer_text_new(), "text", 1, NULL);
	gtk_paned_pack2(GTK_PANED(pane), audit_scroll(view->locations, 90), TRUE, FALSE);

	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(view->page), bar, FALSE, FALSE, 0);
	view->fix = audit_button(bar, "Review diagnostic with AI…", G_CALLBACK(fix_diagnostic), view);
	gtk_widget_set_name(view->fix, "insight-experiment-fix");
	view->rerun = audit_button(bar, "Rerun check", G_CALLBACK(rerun_check), view);
	gtk_widget_set_name(view->rerun, "insight-experiment-rerun");
	GtkWidget *compare = audit_button(bar, "Compare check runs…", G_CALLBACK(compare_checks), view);
	gtk_widget_set_name(compare, "insight-experiment-compare-checks");
	GtkWidget *regression = audit_button(bar, "Find first failing revision…", G_CALLBACK(locate_regression), view);
	gtk_widget_set_name(regression, "insight-experiment-find-regression");
	view->edits = gtk_combo_box_text_new();
	gtk_box_pack_start(GTK_BOX(bar), view->edits, TRUE, TRUE, 0);
	GtkWidget *correction = audit_button(bar, "View applied AI edit", G_CALLBACK(open_correction), view);
	gtk_widget_set_name(correction, "insight-experiment-view-edit");
	GtkWidget *refresh = audit_button(bar, "Refresh", G_CALLBACK(refresh_check), view);
	gtk_widget_set_name(refresh, "insight-experiment-refresh-check");
	GtkWidget *replay = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(view->page), replay, FALSE, FALSE, 0);
	GtkWidget *debug = audit_button(replay, "Debug saved check…", G_CALLBACK(debug_saved_check), view);
	gtk_widget_set_name(debug, "insight-check-debug");
	GtkWidget *languages = audit_button(replay, "Debug Swift / JS / TS / Web…", G_CALLBACK(debug_language_check), view);
	gtk_widget_set_name(languages, "insight-check-language-debug");
	GtkWidget *repeat = audit_button(replay, "Repeat saved revision", G_CALLBACK(rerun_check), view);
	g_object_set_data(G_OBJECT(repeat), "check-repeat-exact", GINT_TO_POINTER(1));
	GtkWidget *environment = audit_button(replay, "Saved check environment", G_CALLBACK(check_environment), view);
	gtk_widget_set_name(environment, "insight-check-show-environment");
	audit_button(replay, "Check environment settings…", G_CALLBACK(configure_environment), view);
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->checks));
	g_signal_connect(selection, "changed", G_CALLBACK(select_check), view);
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->locations)), "changed",
		G_CALLBACK(select_diagnostic), view);
	g_signal_connect(view->locations, "row-activated", G_CALLBACK(activate_diagnostic), view);
	GtkTreeIter row;
	if (gtk_tree_model_get_iter_first(GTK_TREE_MODEL(table), &row))
		gtk_tree_selection_select_iter(selection, &row);
	else
		select_check(selection, view);
	return view->page;
}
