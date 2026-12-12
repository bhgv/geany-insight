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

/* EN: Verify the original request in the journal's single-record history dialog. data is unused.
 * RU: Проверяет исходный запрос в диалоге одной записи журнала. data не используется. */
static gboolean open_journal_ai(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-change-history");
	g_assert_nonnull(dialog);
	gchar *request = report_diff_text(dialog, "insight-ai-change-request");
	g_assert_cmpstr(request, ==, "Add a comment to the process branch.");
	g_free(request);
	GtkComboBox *records = GTK_COMBO_BOX(named(dialog, "insight-ai-change-records"));
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(records), NULL), ==, 1);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Check report's journal ordering and operation types, then open the exact removal snapshot.
 * RU: Проверяет порядок и виды операций журнала report, затем открывает снимок удаления. */
static void assert_report_journal(GtkWidget *report)
{
	GtkTreeView *list = GTK_TREE_VIEW(named(report, "insight-ai-work-report-journal"));
	GtkTreeView *files = GTK_TREE_VIEW(named(report, "insight-ai-work-report-journal-files"));
	GtkWidget *page = gtk_widget_get_ancestor(GTK_WIDGET(list), GTK_TYPE_NOTEBOOK);
	gtk_notebook_set_current_page(GTK_NOTEBOOK(page), 2);
	g_assert_true(gtk_widget_get_mapped(GTK_WIDGET(list)));
	GtkTreeModel *model = gtk_tree_view_get_model(list);
	GtkTreeIter row;
	GtkComboBox *filter = GTK_COMBO_BOX(named(report, "insight-ai-work-report-journal-filter"));
	gtk_combo_box_set_active(filter, 4);
	g_assert_true(gtk_tree_model_get_iter_first(model, &row));
	g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 1);
	gchar *filtered;
	gtk_tree_model_get(model, &row, 1, &filtered, -1);
	g_assert_cmpstr(filtered, ==, "AI change");
	g_free(filtered);
	GtkWidget *search = named(report, "insight-ai-work-report-journal-search");
	gtk_entry_set_text(GTK_ENTRY(search), "SOURCE.C");
	g_signal_emit_by_name(search, "search-changed");
	g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 1);
	gtk_entry_set_text(GTK_ENTRY(search), "ВРЕМЕННЫЙ");
	g_signal_emit_by_name(search, "search-changed");
	g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 0);
	gtk_combo_box_set_active(filter, 3);
	g_signal_emit_by_name(search, "search-changed");
	g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 1);
	gtk_entry_set_text(GTK_ENTRY(search), "");
	g_signal_emit_by_name(search, "search-changed");
	gtk_combo_box_set_active(filter, 0);
	GtkTreePath *removal = NULL;
	gboolean saw_save = FALSE, saw_add = FALSE;
	guint ai_changes = 0;
	gchar *previous = NULL;
	for (gboolean have_row = gtk_tree_model_get_iter_first(model, &row); have_row;
		have_row = gtk_tree_model_iter_next(model, &row))
	{
		gchar *time, *activity;
		guint saves, additions, removals;
		gtk_tree_model_get(model, &row, 0, &time, 1, &activity, 2, &saves, 3, &additions, 4, &removals, -1);
		if (previous)
			g_assert_cmpstr(previous, >=, time);
		g_free(previous);
		previous = time;
		saw_save |= saves > 0;
		saw_add |= additions > 0;
		if (removals && !removal)
			removal = gtk_tree_model_get_path(model, &row);
		if (!g_strcmp0(activity, "AI change"))
			ai_changes++;
		g_free(activity);
	}
	g_free(previous);
	g_assert_true(saw_save);
	g_assert_true(saw_add);
	g_assert_cmpuint(ai_changes, ==, 1);
	g_assert_nonnull(removal);
	gtk_tree_view_set_cursor(list, removal, NULL, FALSE);
	gtk_tree_path_free(removal);
	GtkTreeModel *file_model = gtk_tree_view_get_model(files);
	g_assert_true(gtk_tree_model_get_iter_first(file_model, &row));
	gchar *path, *operation;
	gtk_tree_model_get(file_model, &row, 0, &path, 1, &operation, -1);
	g_assert_cmpstr(path, ==, report_temporary_name);
	g_assert_cmpstr(operation, ==, "Removed");
	g_free(path);
	g_free(operation);
	GtkTreePath *first = gtk_tree_path_new_first();
	gtk_tree_view_row_activated(files, first, gtk_tree_view_get_column(files, 0));
	gtk_tree_path_free(first);
}

/* EN: Open the AI history record from report's journal and let open_journal_ai compare it.
 * RU: Открывает правку ИИ из журнала report и передаёт сравнение в open_journal_ai. */
static void compare_journal_ai(GtkWidget *report)
{
	GtkTreeView *list = GTK_TREE_VIEW(named(report, "insight-ai-work-report-journal"));
	GtkTreeModel *model = gtk_tree_view_get_model(list);
	GtkTreeIter row;
	for (gboolean have_row = gtk_tree_model_get_iter_first(model, &row); have_row;
		have_row = gtk_tree_model_iter_next(model, &row))
	{
		gchar *activity;
		gtk_tree_model_get(model, &row, 1, &activity, -1);
		gboolean ai = !g_strcmp0(activity, "AI change");
		g_free(activity);
		if (ai)
		{
			GtkTreePath *path = gtk_tree_model_get_path(model, &row);
			gtk_tree_view_set_cursor(list, path, NULL, FALSE);
			gtk_tree_path_free(path);
			GtkWidget *button = named(report, "insight-ai-work-report-journal-ai");
			g_assert_true(gtk_widget_get_sensitive(button));
			GtkTreeView *files = GTK_TREE_VIEW(named(report, "insight-ai-work-report-journal-files"));
			GtkTreeModel *file_model = gtk_tree_view_get_model(files);
			GtkTreeIter file_row;
			g_assert_true(gtk_tree_model_get_iter_first(file_model, &file_row));
			gchar *file;
			gtk_tree_model_get(file_model, &file_row, 0, &file, -1);
			g_assert_true(g_str_has_suffix(file, "source.c"));
			g_free(file);
			GtkTreePath *first = gtk_tree_path_new_first();
			g_timeout_add(50, open_journal_ai, NULL);
			gtk_tree_view_row_activated(files, first, gtk_tree_view_get_column(files, 0));
			gtk_tree_path_free(first);
			return;
		}
	}
	g_error("Project work report is missing the AI journal record");
}

typedef struct
{
	const gchar *left, *right;
	gint response;
} ReportVariantSelection;

/* EN: Select name in combo, accepting backup- as a prefix, or fail if the variant is missing.
 * RU: Выбирает name в combo, допуская префикс backup-, или прерывает тест, если варианта нет. */
static void pick_variant(GtkComboBoxText *combo, const gchar *name)
{
	GtkTreeModel *model = gtk_combo_box_get_model(GTK_COMBO_BOX(combo));
	gint count = gtk_tree_model_iter_n_children(model, NULL);
	for (gint n = 0; n < count; n++)
	{
		gtk_combo_box_set_active(GTK_COMBO_BOX(combo), n);
		gchar *label = gtk_combo_box_text_get_active_text(combo);
		gboolean found = !g_strcmp0(label, name) || (!strcmp(name, "backup-") && g_str_has_prefix(label, name));
		g_free(label);
		if (found)
			return;
	}
	g_error("Variant %s is missing from the selector", name);
}

/* EN: Open or compare saved variants using the requested choices and response from data.
 * RU: Открывает или сравнивает сохранённые варианты по выбранным именам и ответу из data. */
static gboolean open_variant_comparison(gpointer data)
{
	const ReportVariantSelection *selection = data;
	GtkWidget *dialog = top("insight-variant-chooser");
	g_assert_nonnull(dialog);
	if (selection->left)
		pick_variant(GTK_COMBO_BOX_TEXT(named(dialog, "insight-variant-left")), selection->left);
	pick_variant(GTK_COMBO_BOX_TEXT(named(dialog, "insight-variant-right")), selection->right);
	GtkWidget *button = gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), selection->response);
	g_assert_true(gtk_widget_get_sensitive(button));
	gtk_dialog_response(GTK_DIALOG(dialog), selection->response);
	return G_SOURCE_REMOVE;
}

/* EN: Verify that expanding data's branch selects two committed revisions, then fork the earlier one.
 * RU: Проверяет выбор двух сохранённых версий ветки data и создаёт ветку из более старой. */
static gboolean fork_saved_revision(gpointer data)
{
	const gchar *branch = data;
	GtkWidget *dialog = top("insight-variant-chooser");
	g_assert_nonnull(dialog);
	GtkComboBoxText *left = GTK_COMBO_BOX_TEXT(named(dialog, "insight-variant-left"));
	GtkComboBoxText *right = GTK_COMBO_BOX_TEXT(named(dialog, "insight-variant-right"));
	gint earlier = gtk_combo_box_get_active(GTK_COMBO_BOX(left));
	gint latest = gtk_combo_box_get_active(GTK_COMBO_BOX(right));
	g_assert_cmpint(earlier, ==, latest + 1);
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(GTK_COMBO_BOX(right)), NULL),
		==, latest + 2);
	gchar *a = gtk_combo_box_text_get_active_text(left);
	gchar *b = gtk_combo_box_text_get_active_text(right);
	g_assert_true(g_str_has_prefix(a, branch));
	g_assert_true(g_str_has_prefix(b, branch));
	g_assert_cmpstr(a, !=, b);
	g_free(a);
	g_free(b);
	gtk_combo_box_set_active(GTK_COMBO_BOX(right), earlier);
	g_assert_true(gtk_widget_get_sensitive(gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), 3)));
	gtk_dialog_response(GTK_DIALOG(dialog), 3);
	return G_SOURCE_REMOVE;
}

/* EN: Compare the newest immutable revision of branch in data against the already selected right-hand alternative.
 * RU: Сравнивает новый сохранённый коммит ветки из data с выбранным вариантом справа. */
static gboolean compare_saved_revision(gpointer data)
{
	const ReportVariantSelection *selection = data;
	GtkWidget *dialog = top("insight-variant-chooser");
	g_assert_nonnull(dialog);
	GtkComboBox *right = GTK_COMBO_BOX(named(dialog, "insight-variant-right"));
	GtkComboBox *left = GTK_COMBO_BOX(named(dialog, "insight-variant-left"));
	gtk_combo_box_set_active(left, gtk_combo_box_get_active(right));
	pick_variant(GTK_COMBO_BOX_TEXT(right), selection->right);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Click button in diff, verify the historical text in a separate tab and edit it to changed.
 * RU: Нажимает button в diff, проверяет snapshot в отдельной вкладке и заменяет его на changed. */
static GeanyDocument *edit_variant(GtkWidget *diff, const gchar *button, const gchar *snapshot, const gchar *changed)
{
	gtk_button_clicked(GTK_BUTTON(named(diff, button)));
	GeanyDocument *variant = document_get_current();
	g_assert_true(variant != source);
	g_assert_false(variant->changed);
	g_assert_nonnull(variant->file_name);
	g_assert_false(g_path_is_absolute(variant->file_name));
	g_assert_null(variant->real_path);
	g_assert_true(variant->file_type == source->file_type);
	gchar *text = sci_get_contents(variant->editor->sci, -1);
	g_assert_cmpstr(text, ==, snapshot);
	g_free(text);
	sci_set_text(variant->editor->sci, changed);
	return variant;
}

/* EN: Run the report navigation and compare exact private snapshots over successive GUI ticks.
 * report and table are the existing file/day controls, and TRUE completes the report checks.
 * RU: Проверяет переходы и сравнивает точные снимки за несколько шагов GUI.
 * report и table содержат список файлов и дней; TRUE завершает проверки отчёта. */
static gboolean assert_report_history(GtkWidget *report, GtkTreeView *table)
{
	static guint stage;
	static gchar *first_variant_name;
	static GeanyDocument *second_variant;
	const gchar *first_text = "int first_experiment;\n";
	const gchar *second_text = "int second_experiment;\n";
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

	GtkWidget *diff = top(stage == 7 ? "insight-variant-diff" :
		stage >= 5 ? "insight-ai-change-diff" : "insight-project-history-diff");
	if (!diff || gtk_widget_get_sensitive(named(diff, "insight-diff-cancel")))
		return FALSE;
	gchar *before = report_diff_text(diff, "insight-diff-left");
	gchar *after = report_diff_text(diff, "insight-diff-right");
	if (stage == 7)
	{
		g_assert_cmpstr(before, ==, first_text);
		g_assert_cmpstr(after, ==, second_text);
	}
	else if (stage >= 5)
	{
		g_assert_cmpstr(before, ==, flow_source);
		g_assert_nonnull(strstr(after, "// Return the active value only in enabled mode."));
	}
	else
	{
		g_assert_cmpstr(before, ==, stage == 1 ? base : stage == 2 ? "" : "int transient_value;\n");
		g_assert_cmpstr(after, ==, stage >= 3 ? "" : flow_source);
	}
	if (stage == 1)
	{
		GeanyDocument *first = edit_variant(diff, "insight-variant-fork-left", before, first_text);
		first_variant_name = g_strdup(first->file_name);
		g_assert_true(document_save_file(first, FALSE));
		g_assert_false(first->changed);
		g_assert_null(first->real_path);
		g_assert_true(document_close(first));
	}
	if (stage == 3 || stage == 4)
		g_assert_false(gtk_widget_get_sensitive(named(diff, "insight-variant-fork-right")));
	if (stage == 6)
	{
		gchar *original = sci_get_contents(source->editor->sci, -1);
		second_variant = edit_variant(diff, "insight-variant-fork-left", before, second_text);
		g_assert_cmpstr(first_variant_name, !=, second_variant->file_name);
		gchar *current = sci_get_contents(source->editor->sci, -1);
		g_assert_cmpstr(current, ==, original);
		g_free(current);
		ReportVariantSelection reopen = {NULL, first_variant_name, 1};
		GtkButton *choose = GTK_BUTTON(named(diff, "insight-variant-compare"));
		g_timeout_add(50, open_variant_comparison, &reopen);
		gtk_button_clicked(choose);
		GeanyDocument *reopened = document_get_current();
		g_assert_cmpstr(reopened->file_name, ==, first_variant_name);
		gchar *saved = sci_get_contents(reopened->editor->sci, -1);
		g_assert_cmpstr(saved, ==, first_text);
		g_free(saved);
		g_assert_true(document_close(reopened));

		ReportVariantSelection expand = {NULL, first_variant_name, 2};
		g_timeout_add(50, open_variant_comparison, &expand);
		g_timeout_add(200, fork_saved_revision, first_variant_name);
		gtk_button_clicked(choose);
		GeanyDocument *forked = document_get_current();
		g_assert_cmpstr(forked->file_name, !=, first_variant_name);
		saved = sci_get_contents(forked->editor->sci, -1);
		g_assert_cmpstr(saved, ==, base);
		g_free(saved);
		g_assert_true(document_close(forked));

		ReportVariantSelection apply = {NULL, first_variant_name, 4};
		g_timeout_add(50, open_variant_comparison, &apply);
		gtk_button_clicked(choose);
		current = sci_get_contents(source->editor->sci, -1);
		g_assert_cmpstr(current, ==, first_text);
		g_free(current);
		saved = private_git_object("refs/heads/project-state:files/source.c");
		g_assert_cmpstr(saved, ==, flow_source);
		g_free(saved);
		SEND(source->editor->sci, SCI_UNDO, 0, 0);
		current = sci_get_contents(source->editor->sci, -1);
		g_assert_cmpstr(current, ==, original);
		g_free(current);
		ReportVariantSelection backup = {NULL, "backup-", 1};
		g_timeout_add(50, open_variant_comparison, &backup);
		GtkWidget *editor_menu = g_object_get_data(G_OBJECT(window), "insight-editor-menu");
		GtkWidget *variants = named(editor_menu, "insight-source-variants-popup");
		g_assert_nonnull(variants);
		gtk_menu_item_activate(GTK_MENU_ITEM(variants));
		GeanyDocument *backup_tab = document_get_current();
		g_assert_true(backup_tab != source);
		saved = sci_get_contents(backup_tab->editor->sci, -1);
		g_assert_cmpstr(saved, ==, original);
		g_free(saved);
		g_assert_true(document_close(backup_tab));
		g_assert_true(document_open_file(path, FALSE, NULL, NULL) == source);
		GtkWidget *fork_buffer = named(editor_menu, "insight-source-fork-popup");
		gtk_menu_item_activate(GTK_MENU_ITEM(fork_buffer));
		GeanyDocument *buffer_variant = document_get_current();
		g_assert_true(buffer_variant != source && !buffer_variant->changed);
		saved = sci_get_contents(buffer_variant->editor->sci, -1);
		g_assert_cmpstr(saved, ==, original);
		g_free(saved);
		g_free(original);
		g_assert_true(document_close(buffer_variant));

		ReportVariantSelection compare = {first_variant_name, second_variant->file_name, GTK_RESPONSE_ACCEPT};
		g_timeout_add(50, open_variant_comparison, &expand);
		g_timeout_add(200, compare_saved_revision, &compare);
		gtk_button_clicked(choose);
	}
	g_free(before);
	g_free(after);
	gtk_widget_destroy(diff);

	if (stage == 7)
	{
		g_clear_pointer(&first_variant_name, g_free);
		document_set_text_changed(second_variant, FALSE);
		g_assert_true(document_close(second_variant));
		return TRUE;
	}
	if (stage == 6)
	{
		stage++;
		return FALSE;
	}
	if (stage == 5)
	{
		GtkTreeView *list = GTK_TREE_VIEW(named(report, "insight-ai-work-report-journal-files"));
		GtkTreePath *first = gtk_tree_path_new_first();
		gtk_tree_view_set_cursor(list, first, NULL, FALSE);
		gtk_tree_path_free(first);
		GtkWidget *compare = named(report, "insight-ai-work-report-journal-compare-ai");
		g_assert_true(gtk_widget_get_sensitive(compare));
		gtk_button_clicked(GTK_BUTTON(compare));
		g_assert_nonnull(top("insight-ai-change-diff"));
		stage++;
		return FALSE;
	}
	if (stage >= 3)
	{
		if (stage == 3)
			assert_report_journal(report);
		else
			compare_journal_ai(report);
		stage++;
		return FALSE;
	}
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
