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
