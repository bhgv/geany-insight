/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Present the project history as a timeline with exact file and AI comparisons.
 * RU: Показывает историю проекта по времени с точным сравнением файлов и правок ИИ. */

static const gchar *journal_operations[] = {"Saved", "Added", "Removed"};

/* EN: Sort event pointers left and right newest first, keeping the Git order for ties within each branch.
 * RU: Сортирует указатели left и right от новых к старым, сохраняя порядок Git внутри каждой ветки при совпадении времени. */
static gint compare_events(gconstpointer left, gconstpointer right)
{
	const ReportEvent *a = *(ReportEvent *const *) left, *b = *(ReportEvent *const *) right;
	if (a->timestamp != b->timestamp)
		return a->timestamp > b->timestamp ? -1 : 1;
	return (a->order > b->order) - (a->order < b->order);
}

/* EN: Format the event time in the user's local time zone. The caller owns the label.
 * RU: Форматирует время event в местном часовом поясе. Владение строкой переходит к вызывающему. */
static gchar *journal_time(const ReportEvent *event)
{
	GDateTime *time = g_date_time_new_from_unix_local(event->timestamp);
	gchar *label = g_date_time_format(time, "%Y-%m-%d %H:%M:%S");
	g_date_time_unref(time);
	return label;
}

/* EN: Return the event selected in view's journal, or NULL if the list has no selection.
 * RU: Возвращает выбранное событие журнала view или NULL при отсутствии выбора. */
static const ReportEvent *journal_selected(WorkReport *view)
{
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->journal_list));
	GtkTreeIter row;
	GtkTreeModel *model;
	ReportEvent *event = NULL;
	if (gtk_tree_selection_get_selected(selection, &model, &row))
		gtk_tree_model_get(model, &row, 5, &event, -1);
	return event;
}

/* EN: Rebuild the file details for selection in data and enable opening the AI request when available.
 * RU: Обновляет список файлов для selection в data и включает просмотр запроса ИИ, когда он доступен. */
static void journal_select(G_GNUC_UNUSED GtkTreeSelection *selection, gpointer data)
{
	WorkReport *view = data;
	const ReportEvent *event = journal_selected(view);
	gtk_list_store_clear(view->journal_file_table);
	gtk_widget_set_sensitive(view->journal_ai, event && event->ai);
	const gchar *hint = "";
	if (event)
	{
		if (!event->ai)
			hint = event->limited ? "Some file details are unavailable. Double-click a listed file to compare it." :
				"Double-click a file to compare its versions for this operation.";
		for (guint n = 0; event->files && n < event->files->len; n++)
		{
			const ReportEventFile *file = &g_array_index(event->files, ReportEventFile, n);
			gtk_list_store_insert_with_values(view->journal_file_table, NULL, -1,
				0, file->path, 1, insight_tr(event->ai ? "AI change" : journal_operations[file->operation]), 2, file, -1);
		}
	}
	gtk_label_set_text(GTK_LABEL(view->journal_hint), insight_tr(hint));
}

/* EN: Return the selected file for view's AI event, or NULL for other selections.
 * RU: Возвращает выбранный файл правки ИИ из view либо NULL для другого выбора. */
static const ReportEventFile *journal_selected_ai_file(WorkReport *view)
{
	const ReportEvent *event = journal_selected(view);
	GtkTreeModel *model;
	GtkTreeIter row;
	const ReportEventFile *file = NULL;
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->journal_files));
	if (event && event->ai && gtk_tree_selection_get_selected(selection, &model, &row))
		gtk_tree_model_get(model, &row, 2, &file, -1);
	return file;
}

/* EN: Update the comparison action in data for selection.
 * RU: Обновляет кнопку сравнения отчёта data при смене выбора selection. */
static void journal_file_selected(G_GNUC_UNUSED GtkTreeSelection *selection, gpointer data)
{
	WorkReport *view = data;
	gtk_widget_set_sensitive(view->journal_compare, journal_selected_ai_file(view) != NULL);
}

/* EN: Open the selected AI file comparison in data. button is unused.
 * RU: Открывает сравнение выбранного файла правки ИИ в data. button не используется. */
static void journal_compare_clicked(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	WorkReport *view = data;
	const ReportEventFile *file = journal_selected_ai_file(view);
	if (!file)
		return;
	const ReportEvent *event = journal_selected(view);
	gboolean available = insight_ai_changes_compare_commit(view->window, view->directory, event->commit,
		file->ai_file_index);
	gtk_label_set_text(GTK_LABEL(view->journal_status), insight_tr(available ? "" :
		"Could not compare the saved snapshots. Only available UTF-8 files up to 1 MiB are supported."));
}

/* EN: Open the AI request for event in view as a pinned, read-only record.
 * RU: Открывает запрос ИИ по событию event в view как зафиксированную запись только для чтения. */
static void journal_show_ai(WorkReport *view, const ReportEvent *event)
{
	if (event && event->ai)
		insight_ai_changes_show_commit(view->window, view->directory, event->commit, event->timestamp, -1);
}

/* EN: Open the AI request selected in data. button is unused.
 * RU: Открывает запрос ИИ, выбранный в data. button не используется. */
static void journal_ai_clicked(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	WorkReport *view = data;
	journal_show_ai(view, journal_selected(view));
}

/* EN: Open the AI request at path in list, if present. column is unused; data is the report.
 * RU: Открывает запрос ИИ по строке path в list при его наличии. column не используется; data — отчёт. */
static void journal_activate(GtkTreeView *list, GtkTreePath *path,
	G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer data)
{
	GtkTreeModel *model = gtk_tree_view_get_model(list);
	GtkTreeIter row;
	if (gtk_tree_model_get_iter(model, &row, path))
	{
		ReportEvent *event;
		gtk_tree_model_get(model, &row, 5, &event, -1);
		journal_show_ai(data, event);
	}
}

/* EN: Compare the operation at path in list, or open the AI request for that file in report data. column is unused.
 * RU: Сравнивает версии строки path списка list или открывает запрос ИИ по файлу в data. column не используется. */
static void journal_file_activate(GtkTreeView *list, GtkTreePath *path,
	G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer data)
{
	WorkReport *view = data;
	const ReportEvent *event = journal_selected(view);
	GtkTreeModel *model = gtk_tree_view_get_model(list);
	GtkTreeIter row;
	if (!event || !gtk_tree_model_get_iter(model, &row, path))
		return;
	const ReportEventFile *file;
	gtk_tree_model_get(model, &row, 2, &file, -1);
	if (event->ai)
	{
		insight_ai_changes_show_commit(view->window, view->directory, event->commit, event->timestamp,
			file->ai_file_index);
		return;
	}
	gchar *stamp = journal_time(event);
	gchar *scope = g_strdup_printf("%s\n%s", stamp, insight_tr(journal_operations[file->operation]));
	report_start_diff(view, file->path, file->operation == ADDED ? NULL : event->parent,
		file->operation == REMOVED ? NULL : event->commit, scope, TRUE);
	g_free(scope);
	g_free(stamp);
}

/* EN: Match needle against the recorded file paths of event, ignoring case.
 * RU: Ищет needle в сохранённых путях файлов event без учёта регистра. */
static gboolean journal_matches_path(const ReportEvent *event, const gchar *needle)
{
	if (!*needle)
		return TRUE;
	for (guint n = 0; event->files && n < event->files->len; n++)
	{
		const ReportEventFile *file = &g_array_index(event->files, ReportEventFile, n);
		gchar *path = g_utf8_casefold(file->path, -1);
		gboolean matches = strstr(path, needle) != NULL;
		g_free(path);
		if (matches)
			return TRUE;
	}
	return FALSE;
}

/* EN: Populate view's journal from the captured history for the selected report period.
 * RU: Заполняет журнал view по снимку истории за выбранный период отчёта. */
static void show_report_journal(WorkReport *view)
{
	gtk_list_store_clear(view->journal_table);
	gint filter = gtk_combo_box_get_active(GTK_COMBO_BOX(view->journal_filter));
	gchar *needle = g_utf8_casefold(gtk_entry_get_text(GTK_ENTRY(view->journal_search)), -1);
	g_strstrip(needle);
	for (guint n = 0; n < view->events->len; n++)
	{
		const ReportEvent *event = view->events->pdata[n];
		if (!event->day || !(event->ai || event->counts[SAVED] || event->counts[ADDED] || event->counts[REMOVED]))
			continue;
		if (filter == AI_BATCHES + 1 && !event->ai)
			continue;
		if (filter > 0 && filter <= AI_BATCHES && (event->ai || !event->counts[filter - 1]))
			continue;
		if (!journal_matches_path(event, needle))
			continue;
		gchar *stamp = journal_time(event);
		gtk_list_store_insert_with_values(view->journal_table, NULL, -1, 0, stamp,
			1, insight_tr(event->ai ? "AI change" : "Project files"),
			2, event->counts[SAVED], 3, event->counts[ADDED], 4, event->counts[REMOVED], 5, event, -1);
		g_free(stamp);
	}
	g_free(needle);
}

/* EN: Refresh the rows in data when control changes after history has loaded.
 * RU: Обновляет строки отчёта data при смене элемента control после загрузки истории. */
static void journal_filter_changed(G_GNUC_UNUSED GtkWidget *control, gpointer data)
{
	WorkReport *view = data;
	if (view->rows)
		show_report_journal(view);
}

/* EN: Build a scroll container for list with the given minimum row area height.
 * RU: Создаёт контейнер прокрутки списка list с минимальной высотой области строк height. */
static GtkWidget *journal_scroll(GtkWidget *list, gint height)
{
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_size_request(scroll, -1, height);
	gtk_container_add(GTK_CONTAINER(scroll), list);
	return scroll;
}

/* EN: Build the journal tab for view and connect its selection and comparison actions.
 * RU: Создаёт вкладку журнала для view и подключает выбор записей и сравнение. */
static GtkWidget *report_journal_page(WorkReport *view)
{
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	view->journal_filter = gtk_combo_box_text_new();
	gtk_widget_set_name(view->journal_filter, "insight-ai-work-report-journal-filter");
	const gchar *filters[] = {"All activities", "Files changed", "Files added", "Files removed", "AI batches applied"};
	for (guint n = 0; n < G_N_ELEMENTS(filters); n++)
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(view->journal_filter), insight_tr(filters[n]));
	gtk_combo_box_set_active(GTK_COMBO_BOX(view->journal_filter), 0);
	g_signal_connect(view->journal_filter, "changed", G_CALLBACK(journal_filter_changed), view);
	GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(controls), view->journal_filter, FALSE, FALSE, 0);
	view->journal_search = gtk_search_entry_new();
	gtk_widget_set_name(view->journal_search, "insight-ai-work-report-journal-search");
	gtk_entry_set_placeholder_text(GTK_ENTRY(view->journal_search), insight_tr("Find a project file path"));
	g_signal_connect(view->journal_search, "search-changed", G_CALLBACK(journal_filter_changed), view);
	gtk_box_pack_start(GTK_BOX(controls), view->journal_search, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(box), controls, FALSE, FALSE, 0);
	GtkWidget *pane = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
	gtk_box_pack_start(GTK_BOX(box), pane, TRUE, TRUE, 0);

	view->journal_table = gtk_list_store_new(6, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_UINT, G_TYPE_UINT, G_TYPE_UINT, G_TYPE_POINTER);
	insight_ai_search_add_model(view->journal_search, GTK_TREE_MODEL(view->file_table),
		(const gint[]){0, 1, 2, 3}, 4, "File | Changes | Additions | Removals");
	insight_ai_search_add_model(view->journal_search, GTK_TREE_MODEL(view->journal_table),
		(const gint[]){0, 1, 2, 3, 4}, 5, "Time | Activity | Saves | Additions | Removals");
	view->journal_list = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view->journal_table));
	gtk_widget_set_name(view->journal_list, "insight-ai-work-report-journal");
	const gchar *columns[] = {"Time", "Activity", journal_operations[SAVED],
		journal_operations[ADDED], journal_operations[REMOVED]};
	for (guint n = 0; n < G_N_ELEMENTS(columns); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view->journal_list), -1,
			insight_tr(columns[n]), gtk_cell_renderer_text_new(), "text", n, NULL);
	gtk_paned_pack1(GTK_PANED(pane), journal_scroll(view->journal_list, 155), TRUE, FALSE);

	view->journal_file_table = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_POINTER);
	view->journal_files = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view->journal_file_table));
	gtk_widget_set_name(view->journal_files, "insight-ai-work-report-journal-files");
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view->journal_files), -1,
		insight_tr("File"), gtk_cell_renderer_text_new(), "text", 0, NULL);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view->journal_files), -1,
		insight_tr("Activity"), gtk_cell_renderer_text_new(), "text", 1, NULL);
	gtk_paned_pack2(GTK_PANED(pane), journal_scroll(view->journal_files, 115), TRUE, FALSE);

	view->journal_ai = gtk_button_new_with_label(insight_tr("View AI request and changes"));
	gtk_widget_set_name(view->journal_ai, "insight-ai-work-report-journal-ai");
	gtk_widget_set_sensitive(view->journal_ai, FALSE);
	GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(actions), view->journal_ai, FALSE, FALSE, 0);
	view->journal_compare = gtk_button_new_with_label(insight_tr("Compare applied change"));
	gtk_widget_set_name(view->journal_compare, "insight-ai-work-report-journal-compare-ai");
	gtk_widget_set_sensitive(view->journal_compare, FALSE);
	gtk_box_pack_start(GTK_BOX(actions), view->journal_compare, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), actions, FALSE, FALSE, 0);
	view->journal_hint = gtk_label_new("");
	view->journal_status = gtk_label_new("");
	gtk_label_set_line_wrap(GTK_LABEL(view->journal_hint), TRUE);
	gtk_label_set_line_wrap(GTK_LABEL(view->journal_status), TRUE);
	gtk_box_pack_start(GTK_BOX(box), view->journal_hint, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), view->journal_status, FALSE, FALSE, 0);

	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->journal_list)),
		"changed", G_CALLBACK(journal_select), view);
	g_signal_connect(view->journal_list, "row-activated", G_CALLBACK(journal_activate), view);
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->journal_files)),
		"changed", G_CALLBACK(journal_file_selected), view);
	g_signal_connect(view->journal_compare, "clicked", G_CALLBACK(journal_compare_clicked), view);
	g_signal_connect(view->journal_files, "row-activated", G_CALLBACK(journal_file_activate), view);
	g_signal_connect(view->journal_ai, "clicked", G_CALLBACK(journal_ai_clicked), view);
	return box;
}
