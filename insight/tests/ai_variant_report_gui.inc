/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Helpers for opening, naming and comparing source variants in project report GUI tests.
 * RU: Вспомогательные проверки открытия, именования и сравнения вариантов из отчёта. */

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
	const gchar *format = "\\[[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2} · [0-9a-f]{12}\\]$";
	g_assert_true(g_regex_match_simple(format, a, 0, 0));
	g_assert_true(g_regex_match_simple(format, b, 0, 0));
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

/* EN: Open the AI search assistant from entry and verify its draft contains query and expected_scope.
 * RU: Открывает поиск ИИ из entry и проверяет query и expected_scope в черновике. */
static GtkWidget *open_ai_search_draft(GtkEntry *entry, const gchar *query, const gchar *expected_scope)
{
	gtk_entry_set_text(entry, query);
	GtkWidget *menu = gtk_menu_new();
	g_object_ref_sink(menu);
	g_signal_emit_by_name(entry, "populate-popup", menu);
	GtkWidget *item = named(menu, "insight-ai-search-popup");
	g_assert_nonnull(item);
	gtk_menu_item_activate(GTK_MENU_ITEM(item));
	GtkWidget *assistant = top("insight-ai-search-window");
	g_assert_nonnull(assistant);
	gchar *prompt = report_diff_text(assistant, "insight-ai-answer");
	gchar *context = report_diff_text(assistant, "insight-ai-context");
	g_assert_nonnull(strstr(prompt, query));
	if (!strstr(context, expected_scope))
		g_error("AI search context lacks %s: %s", expected_scope, context);
	g_assert_false(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(assistant), "insight-ai-busy")));
	g_free(context);
	g_free(prompt);
	gtk_widget_destroy(menu);
	g_object_unref(menu);
	return assistant;
}

/* EN: Verify the AI search draft from entry with query and expected_scope, then close it.
 * RU: Проверяет черновик ИИ из entry с query и expected_scope, затем закрывает его. */
static void assert_ai_search_draft(GtkEntry *entry, const gchar *query, const gchar *expected_scope)
{
	gtk_widget_destroy(open_ai_search_draft(entry, query, expected_scope));
}

/* EN: Return to source, activate first in list and check whether it jumps to helper at line (zero based).
 * A negative line verifies that the current tab stays at source.
 * RU: Возвращается к source, активирует first в list и проверяет переход к строке line от нуля в helper.
 * Отрицательная строка проверяет, что открытая вкладка source сохраняется. */
static void check_search_navigation(GtkTreeView *list, GtkTreePath *first, GeanyDocument *helper, gint line)
{
	g_assert_true(document_open_file(path, FALSE, NULL, NULL) == source);
	gtk_tree_view_row_activated(list, first, gtk_tree_view_get_column(list, 0));
	g_assert_true(document_get_current() == (line < 0 ? source : helper));
	if (line >= 0)
		g_assert_cmpint(sci_get_current_line(helper->editor->sci), ==, line);
}

/* EN: Choose an experiment if data is set and launch the pinned search draft.
 * RU: При заданном data выбирает эксперимент и открывает повторный запрос. */
static gboolean choose_search_scope(gpointer data)
{
	GtkWidget *dialog = top("insight-pinned-search-repeat-dialog");
	g_assert_nonnull(dialog);
	if (data)
	{
		GtkComboBox *scope = GTK_COMBO_BOX(named(dialog, "insight-pinned-search-scope"));
		GtkTreeModel *model = gtk_combo_box_get_model(scope);
		GtkTreeIter row;
		gboolean found = FALSE;
		for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
			have = gtk_tree_model_iter_next(model, &row))
		{
			gchar *label;
			gtk_tree_model_get(model, &row, 0, &label, -1);
			found = !g_strcmp0(label, data);
			g_free(label);
			if (found)
			{
				gtk_combo_box_set_active_iter(scope, &row);
				break;
			}
		}
		g_assert_true(found);
	}
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Launch the pinned query from page against experiment or the working project with mock model.
 * RU: Запускает сохранённый запрос из page по experiment или проекту через тестовую модель. */
static GtkWidget *repeat_search(GtkWidget *page, const gchar *experiment, const gchar *model)
{
	g_timeout_add(50, choose_search_scope, (gpointer)experiment);
	gtk_button_clicked(GTK_BUTTON(named(page, "insight-pinned-search-repeat")));
	GtkWidget *assistant = top("insight-ai-search-window");
	g_assert_nonnull(assistant);
	gtk_entry_set_text(GTK_ENTRY(named(assistant, "insight-ai-model")), model);
	gtk_button_clicked(GTK_BUTTON(named(assistant, "insight-ai-send")));
	return assistant;
}

/* EN: Check a repeated search in assistant for moved/new rows or, for experiment, a removed row.
 * RU: Проверяет переместившиеся и новые совпадения в assistant, при experiment — исчезнувшую строку. */
static void assert_search_comparison(GtkWidget *assistant, gboolean experiment)
{
	GtkTreeView *tree = GTK_TREE_VIEW(named(assistant, "insight-ai-source-search-results"));
	g_assert_true(gtk_widget_get_mapped(GTK_WIDGET(tree)));
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter row, child;
	g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, experiment ? 1 : 2);
	g_assert_true(gtk_tree_model_get_iter_first(model, &row));
	gchar *change;
	if (experiment)
	{
		gtk_tree_model_get(model, &row, 8, &change, -1);
		g_assert_cmpstr(change, ==, "Removed match");
	}
	else
	{
		g_assert_true(gtk_tree_model_iter_children(model, &child, &row));
		gtk_tree_model_get(model, &child, 8, &change, -1);
		g_assert_cmpstr(change, ==, "Moved from helper.c:2");
		g_free(change);
		g_assert_true(gtk_tree_model_iter_next(model, &row));
		g_assert_true(gtk_tree_model_iter_children(model, &child, &row));
		gtk_tree_model_get(model, &child, 8, &change, -1);
		g_assert_cmpstr(change, ==, "New match");
	}
	g_free(change);
}

/* EN: Run project AI search and check its result opens, relocates and rejects ambiguous source lines.
 * Return TRUE once the mock request and navigation have both completed.
 * RU: Выполняет поиск ИИ и проверяет переход, поиск смещённой строки и отказ при неоднозначности.
 * Возвращает TRUE после завершения запроса и проверки переходов. */
static gboolean assert_project_search_matches(void)
{
	static GtkWidget *assistant;
	static GeanyDocument *helper;
	static gchar *original;
	static gboolean was_changed;
	static guint repeat_stage;
	const gchar *fixture = "/* before helper */\nint helper_function(void) { return 7; }\n/* after helper */\n";
	if (!assistant)
	{
		gchar *helper_path = g_build_filename(root, "helper.c", NULL);
		helper = document_open_file(helper_path, FALSE, NULL, NULL);
		g_free(helper_path);
		g_assert_nonnull(helper);
		original = sci_get_contents(helper->editor->sci, -1);
		was_changed = helper->changed;
		sci_set_text(helper->editor->sci, fixture);
		g_assert_true(document_open_file(path, FALSE, NULL, NULL) == source);
		GtkEntry *query = GTK_ENTRY(named(window, "insight-project-query"));
		gchar *previous = g_strdup(gtk_entry_get_text(query));
		assistant = open_ai_search_draft(query, "Find helper_function", "Search project:");
		gtk_entry_set_text(query, previous);
		g_free(previous);
		gtk_combo_box_set_active(GTK_COMBO_BOX(named(assistant, "insight-ai-provider")), 4);
		gtk_entry_set_text(GTK_ENTRY(named(assistant, "insight-ai-endpoint")), endpoint);
		gtk_entry_set_text(GTK_ENTRY(named(assistant, "insight-ai-model")), "project-search-locations");
		gtk_button_clicked(GTK_BUTTON(named(assistant, "insight-ai-send")));
		return FALSE;
	}
	if (GPOINTER_TO_INT(g_object_get_data(G_OBJECT(assistant), "insight-ai-busy")))
		return FALSE;
	if (repeat_stage)
	{
		assert_search_comparison(assistant, repeat_stage == 2);
		gtk_widget_destroy(assistant);
		assistant = NULL;
		if (repeat_stage == 1)
		{
			sci_set_text(helper->editor->sci, original);
			document_set_text_changed(helper, was_changed);
			g_clear_pointer(&original, g_free);
			assistant = repeat_search(named(window, "insight-pinned-ai-searches"), "Baseline experiment",
				"project-search-repeat-experiment");
			repeat_stage++;
			return FALSE;
		}
		return TRUE;
	}
	GtkTreeView *list = GTK_TREE_VIEW(named(assistant, "insight-ai-source-search-results"));
	g_assert_true(gtk_widget_get_mapped(GTK_WIDGET(list)));
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(list), NULL), ==, 1);
	GtkTreePath *first = gtk_tree_path_new_from_indices(0, 0, -1);
	check_search_navigation(list, first, helper, 1);

	gchar *changed = g_strconcat("/* inserted */\r\n", fixture, NULL);
	sci_set_text(helper->editor->sci, changed);
	g_free(changed);
	check_search_navigation(list, first, helper, 2);
	GtkWidget *status = named(assistant, "insight-ai-source-search-status");
	g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(status)), ==, "Source match moved to line 3.");

	changed = g_strconcat("/* decoy before */\nint helper_function(void) { return 7; }\n",
		"/* decoy after */\n", fixture, NULL);
	sci_set_text(helper->editor->sci, changed);
	g_free(changed);
	check_search_navigation(list, first, helper, 4);

	changed = g_strconcat(fixture, fixture, NULL);
	sci_set_text(helper->editor->sci, changed);
	g_free(changed);
	check_search_navigation(list, first, helper, -1);
	g_assert_nonnull(strstr(gtk_label_get_text(GTK_LABEL(status)), "source has changed"));

	sci_set_text(helper->editor->sci, "int changed_search_fixture;\n");
	check_search_navigation(list, first, helper, -1);
	sci_set_text(helper->editor->sci, original);
	document_set_text_changed(helper, was_changed);
	gtk_tree_path_free(first);
	gtk_button_clicked(GTK_BUTTON(named(assistant, "insight-ai-search-pin")));
	gtk_widget_destroy(assistant);
	assistant = NULL;
	GtkWidget *toolbar = named(window, "insight-ai-main-toolbar");
	g_signal_emit_by_name(toolbar, "clicked");
	GtkWidget *menu = g_object_get_data(G_OBJECT(toolbar), "insight-ai-action-menu");
	gtk_menu_popdown(GTK_MENU(menu));
	gtk_menu_item_activate(GTK_MENU_ITEM(named(menu, "insight-ai-pinned-searches-menu")));
	GtkWidget *page = named(window, "insight-pinned-ai-searches");
	GtkTreeView *pinned = GTK_TREE_VIEW(named(page, "insight-ai-source-search-results"));
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(pinned), NULL), ==, 1);
	changed = g_strconcat("/* moved match */\n", fixture, NULL);
	sci_set_text(helper->editor->sci, changed);
	g_free(changed);
	assistant = repeat_search(page, NULL, "project-search-repeat");
	repeat_stage++;
	return FALSE;
}

/* EN: Search for data's variant, verify the draft, and open it through the completion selection.
 * RU: Ищет вариант data, проверяет черновик ИИ и открывает вариант через выбор подсказки. */
static gboolean open_named_variant_with_search(gpointer data)
{
	const gchar *label = data;
	GtkWidget *dialog = top("insight-variant-chooser");
	GtkComboBox *right = GTK_COMBO_BOX(named(dialog, "insight-variant-right"));
	GtkEntry *entry = GTK_ENTRY(gtk_bin_get_child(GTK_BIN(right)));
	assert_ai_search_draft(entry, "ОБХОДА", label);
	GtkWidget *open = gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), 1);
	g_assert_false(gtk_widget_get_sensitive(open));
	GtkEntryCompletion *completion = gtk_entry_get_completion(entry);
	g_assert_nonnull(completion);
	GtkTreeModel *model = gtk_entry_completion_get_model(completion);
	GtkTreeIter row;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *candidate;
		gtk_tree_model_get(model, &row, 0, &candidate, -1);
		gboolean found = !g_strcmp0(label, candidate);
		g_free(candidate);
		if (found)
		{
			gboolean handled = FALSE;
			g_signal_emit_by_name(completion, "match-selected", model, &row, &handled);
			g_assert_true(handled);
			g_assert_true(gtk_widget_get_sensitive(open));
			gtk_dialog_response(GTK_DIALOG(dialog), 1);
			return G_SOURCE_REMOVE;
		}
	}
	g_error("Named branch missing from completion model");
}

/* EN: Enter the proposed name from data in the naming dialog, then save it.
 * RU: Вводит имя из data в диалоге и сохраняет его. */
static gboolean save_variant_name(gpointer data)
{
	GtkWidget *dialog = top("insight-variant-name-dialog");
	g_assert_nonnull(dialog);
	gtk_entry_set_text(GTK_ENTRY(named(dialog, "insight-variant-name")), data);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Check that the chooser immediately shows the new branch label from data, then close it.
 * RU: Проверяет появление новой подписи из data в списке выбора и закрывает диалог. */
static gboolean verify_variant_name(gpointer data)
{
	GtkWidget *dialog = top("insight-variant-chooser");
	g_assert_nonnull(dialog);
	GtkComboBoxText *right = GTK_COMBO_BOX_TEXT(named(dialog, "insight-variant-right"));
	gchar *label = gtk_combo_box_text_get_active_text(right);
	g_assert_cmpstr(label, ==, data);
	g_free(label);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);
	return G_SOURCE_REMOVE;
}
