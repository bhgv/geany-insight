/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise both report export formats and their privacy options in the native save dialog.
 * RU: Проверяет оба формата отчёта и параметры конфиденциальности в штатном диалоге сохранения. */

/* EN: Accept the report saver after it has loaded the destination folder. data is unused.
 * RU: Подтверждает сохранение после загрузки каталога назначения. data не используется. */
static gboolean accept_report_export(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-work-report-export-dialog");
	g_assert_nonnull(dialog);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Set the export options and filename from data in the native save dialog.
 * RU: Задаёт параметры и имя файла из data в штатном диалоге сохранения. */
static gboolean choose_report_export(gpointer data)
{
	GtkWidget *dialog = top("insight-work-report-export-dialog");
	g_assert_nonnull(dialog);
	const gchar *name = data;
	gboolean html = g_str_has_suffix(name, ".html");
	if (html)
	{
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-work-report-export-html")), TRUE);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-work-report-export-requests")), TRUE);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-work-report-export-source")), TRUE);
	}
	gchar *folder = g_path_get_dirname(root);
	gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), folder);
	gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), name);
	g_free(folder);
	g_timeout_add(400, accept_report_export, NULL);
	return G_SOURCE_REMOVE;
}

/* EN: Export report to local Markdown and HTML fixtures and verify data inclusion.
 * RU: Экспортирует report в локальные Markdown и HTML и проверяет включённые данные. */
static void assert_report_exports(GtkWidget *report)
{
	const gchar *names[] = {"fixture-report.md", "fixture-report.html"};
	for (guint n = 0; n < G_N_ELEMENTS(names); n++)
	{
		g_timeout_add(80, choose_report_export, (gpointer)names[n]);
		experiment_click(report, "insight-work-report-export");
		gchar *directory = g_path_get_dirname(root);
		gchar *file = g_build_filename(directory, names[n], NULL);
		gchar *text = NULL;
		g_assert_true(g_file_get_contents(file, &text, NULL, NULL));
		g_assert_nonnull(strstr(text, "Activity journal"));
		g_assert_nonnull(strstr(text, "Experiment checks"));
		g_assert_nonnull(strstr(text, "source.c"));
		if (n)
		{
			g_assert_true(g_str_has_prefix(text, "<!doctype html>"));
			g_assert_nonnull(strstr(text, "Add a comment to the process branch."));
			g_assert_nonnull(strstr(text, "Return the active value"));
			g_assert_nonnull(strstr(text, "<meter"));
		}
		else
		{
			g_assert_true(g_str_has_prefix(text, "# Project work report"));
			g_assert_null(strstr(text, "Add a comment to the process branch."));
			g_assert_null(strstr(text, "Return the active value"));
		}
		g_free(text);
		g_free(file);
		g_free(directory);
	}
}
