/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Browse included experiment exercises and copy an editable fixture into a fresh user-selected work area.
 * RU: Показывает практикумы и копирует редактируемый пример в новую папку пользователя. */

typedef struct
{
	const gchar *label, *directory, *entry;
} Practice;

static const Practice practices[] = {
	{"Find the cause of a form failure", "browser-e2e", "experiment.json"},
	{"Retry a request after the server commits", "browser-recovery", "sqlite-recovery.json"},
	{"Recover a worker after delivery", "browser-delivery", "delivery.json"},
	{"Check generated lease schedules", "browser-delivery", "race-matrix.json"},
	{"Lose an acknowledgement and roll back a producer", "browser-delivery", "transport.json"}
};

/* EN: Copy regular top-level fixture files for exercise into a fresh child of parent; return the editable entry.
 * RU: Копирует обычные файлы exercise в новую подпапку parent и возвращает редактируемый файл запуска. */
static gchar *practice_copy(const Practice *exercise, const gchar *parent, GError **error)
{
	gchar *name = g_strdup_printf("%s-XXXXXX", exercise->directory);
	gchar *destination = g_build_filename(parent, name, NULL);
	gchar *source = g_build_filename(app->datadir, "insight", "examples", exercise->directory, NULL);
	GDir *files = g_dir_open(source, 0, error);
	gboolean created = files && g_mkdtemp(destination);
	if (files && !created)
		g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno), "%s", g_strerror(errno));
	gboolean success = created;
	GPtrArray *copied = g_ptr_array_new_with_free_func(g_free);
	const gchar *filename;
	while (success && (filename = g_dir_read_name(files)))
	{
		gchar *path = g_build_filename(source, filename, NULL);
		gchar *output = g_build_filename(destination, filename, NULL);
		if (g_file_test(path, G_FILE_TEST_IS_REGULAR) && !g_file_test(path, G_FILE_TEST_IS_SYMLINK))
		{
			GFile *from = g_file_new_for_path(path), *to = g_file_new_for_path(output);
			success = g_file_copy(from, to, G_FILE_COPY_NONE, NULL, NULL, NULL, error);
			if (success)
				g_ptr_array_add(copied, g_strdup(output));
			g_object_unref(from);
			g_object_unref(to);
		}
		g_free(path);
		g_free(output);
	}
	gchar *entry = success ? g_build_filename(destination, exercise->entry, NULL) : NULL;
	if (entry && !g_file_test(entry, G_FILE_TEST_IS_REGULAR))
	{
		g_clear_pointer(&entry, g_free);
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "The installed practice entry is missing.");
	}
	if (created && !entry)
	{
		for (guint n = 0; n < copied->len; n++)
			g_unlink(copied->pdata[n]);
		g_rmdir(destination);
	}
	if (files)
		g_dir_close(files);
	g_ptr_array_unref(copied);
	g_free(source);
	g_free(destination);
	g_free(name);
	return entry;
}

/* EN: Offer the bundled practice list, a local copy destination, and the guide for running each case.
 * RU: Предлагает список практикумов, папку для локальной копии и руководство по запуску. */
static void ai_practice(void)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Experiment practice labs"), GTK_WINDOW(main_widgets.window),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Open tutorial"), GTK_RESPONSE_HELP, insight_tr("Copy example…"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-practice");
	GtkWidget *choice = gtk_combo_box_text_new();
	for (guint n = 0; n < G_N_ELEMENTS(practices); n++)
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(choice), insight_tr(practices[n].label));
	gtk_combo_box_set_active(GTK_COMBO_BOX(choice), 0);
	gtk_container_set_border_width(GTK_CONTAINER(dialog), 10);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), choice);
	gtk_widget_show_all(dialog);
	gint response = gtk_dialog_run(GTK_DIALOG(dialog));
	gint selected = gtk_combo_box_get_active(GTK_COMBO_BOX(choice));
	gtk_widget_destroy(dialog);
	if (response == GTK_RESPONSE_HELP)
		insight_help_show(NULL, "automatic-ai-tutorial.md");
	if (response != GTK_RESPONSE_ACCEPT || selected < 0 || (guint)selected >= G_N_ELEMENTS(practices))
		return;

	GtkWidget *folder = gtk_file_chooser_dialog_new(insight_tr("Choose the parent folder for the practice copy"),
		GTK_WINDOW(main_widgets.window), GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
		insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Copy example…"), GTK_RESPONSE_ACCEPT, NULL);
	if (gtk_dialog_run(GTK_DIALOG(folder)) == GTK_RESPONSE_ACCEPT)
	{
		gchar *parent = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(folder));
		GError *error = NULL;
		gchar *entry = parent ? practice_copy(&practices[selected], parent, &error) : NULL;
		if (entry)
			document_open_file(entry, FALSE, NULL, NULL);
		else if (error)
			ui_set_statusbar(TRUE, "%s", error->message);
		g_free(entry);
		g_clear_error(&error);
		g_free(parent);
	}
	gtk_widget_destroy(folder);
}
