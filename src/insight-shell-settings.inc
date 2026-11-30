/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Keeps per-buffer argument and working-directory settings for shell execution.
 * RU: Хранит настройки аргументов и рабочего каталога для буфера оболочки. */

typedef struct
{
	gchar *argument_text;
	gchar **arguments;
	gchar *directory_text;
	gchar *directory;
} ShellSettings;

#define SHELL_SETTINGS_KEY "insight-shell-launch-settings"

/* EN: Release the ShellSettings stored as data on an editor.
 * RU: Освобождает настройки ShellSettings из data редактора. */
static void shell_settings_free(gpointer data)
{
	ShellSettings *settings = data;
	g_free(settings->argument_text);
	g_strfreev(settings->arguments);
	g_free(settings->directory_text);
	g_free(settings->directory);
	g_free(settings);
}

/* EN: Return an owned working directory for doc using the optional path in filename encoding.
 * RU: Возвращает выделенный рабочий каталог doc с учётом необязательного path в кодировке файловой системы. */
static gchar *shell_working_directory(GeanyDocument *doc, const gchar *path)
{
	gchar *base = doc->real_path ? g_path_get_dirname(doc->real_path) : NULL;
	if (!path)
		return base;
	if (g_path_is_absolute(path))
	{
		g_free(base);
		return g_strdup(path);
	}
	if (!base)
		base = g_get_current_dir();
	gchar *directory = g_build_filename(base, path, NULL);
	g_free(base);
	return directory;
}

/* EN: Parse arguments as words and directory as a path for doc, returning new settings.
 * Return NULL with error for invalid quoting, path conversion or a missing directory.
 * RU: Разбирает arguments как слова, а directory как путь для doc. Возвращает настройки
 * либо NULL с error при ошибке кавычек, кодировки или отсутствии каталога. */
static ShellSettings *shell_settings_parse(GeanyDocument *doc, const gchar *arguments,
	const gchar *directory, GError **error)
{
	ShellSettings *settings = g_new0(ShellSettings, 1);
	settings->argument_text = g_strdup(arguments);
	settings->directory_text = g_strdup(directory);
	if (arguments[strspn(arguments, " \t\r\n")] &&
		!g_shell_parse_argv(arguments, NULL, &settings->arguments, error))
	{
		shell_settings_free(settings);
		return NULL;
	}
	if (*directory)
	{
		settings->directory = g_filename_from_utf8(directory, -1, NULL, NULL, error);
		if (!settings->directory)
		{
			shell_settings_free(settings);
			return NULL;
		}
		gchar *resolved = shell_working_directory(doc, settings->directory);
		gboolean exists = g_file_test(resolved, G_FILE_TEST_IS_DIR);
		g_free(resolved);
		if (!exists)
		{
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_DIRECTORY,
				insight_tr("The working directory does not exist"));
			shell_settings_free(settings);
			return NULL;
		}
	}
	return settings;
}

/* EN: Add a labeled entry to grid at row using label, test name and optional initial value.
 * RU: Добавляет в grid на строку row поле с подписью label, именем name и начальным value. */
static GtkEntry *shell_settings_field(GtkGrid *grid, gint row, const gchar *label,
	const gchar *name, const gchar *value)
{
	GtkWidget *caption = gtk_label_new(NULL);
	insight_i18n_key(G_OBJECT(caption), "label", label);
	gtk_label_set_xalign(GTK_LABEL(caption), 0.0f);
	gtk_grid_attach(grid, caption, 0, row, 1, 1);
	GtkWidget *entry = gtk_entry_new();
	gtk_widget_set_name(entry, name);
	gtk_widget_set_hexpand(entry, TRUE);
	gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
	gtk_entry_set_text(GTK_ENTRY(entry), value ? value : "");
	gtk_label_set_mnemonic_widget(GTK_LABEL(caption), entry);
	gtk_grid_attach(grid, entry, 1, row, 1, 1);
	return GTK_ENTRY(entry);
}

/* EN: Edit launch settings for doc's buffer. Save them only after a successful Apply.
 * RU: Редактирует настройки запуска буфера doc. Сохраняет после успешного применения. */
static void shell_configure(GeanyDocument *doc)
{
	guint document = doc->id;
	ScintillaObject *sci = doc->editor->sci;
	ShellSettings *saved = g_object_get_data(G_OBJECT(sci), SHELL_SETTINGS_KEY);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Shell Run Settings"),
		GTK_WINDOW(main_widgets.window), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Apply"), GTK_RESPONSE_APPLY, NULL);
	gtk_widget_set_name(dialog, "insight-shell-settings");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 510, -1);
	gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_APPLY);
	GtkWidget *grid = gtk_grid_new();
	gtk_container_set_border_width(GTK_CONTAINER(grid), 12);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
	gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), grid);
	GtkEntry *arguments = shell_settings_field(GTK_GRID(grid), 0, "Arguments",
		"insight-shell-settings-arguments", saved ? saved->argument_text : NULL);
	GtkEntry *directory = shell_settings_field(GTK_GRID(grid), 1, "Working directory",
		"insight-shell-settings-directory", saved ? saved->directory_text : NULL);
	insight_i18n_key(G_OBJECT(directory), "placeholder-text", "Default working directory");
	GtkWidget *message = gtk_label_new(NULL);
	gtk_label_set_line_wrap(GTK_LABEL(message), TRUE);
	gtk_label_set_xalign(GTK_LABEL(message), 0.0f);
	gtk_grid_attach(GTK_GRID(grid), message, 0, 2, 2, 1);
	gtk_widget_show_all(dialog);

	while (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_APPLY)
	{
		doc = document_find_by_id(document);
		if (!DOC_VALID(doc))
			break;
		GError *error = NULL;
		ShellSettings *settings = shell_settings_parse(doc, gtk_entry_get_text(arguments),
			gtk_entry_get_text(directory), &error);
		if (settings)
		{
			g_object_set_data_full(G_OBJECT(doc->editor->sci), SHELL_SETTINGS_KEY, settings, shell_settings_free);
			break;
		}
		gtk_label_set_text(GTK_LABEL(message), error->message);
		g_clear_error(&error);
	}
	gtk_widget_destroy(dialog);
}
