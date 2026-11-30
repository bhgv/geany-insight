/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises native shell filetypes, stepping, syntax checking and execution.
 * RU: Проверяет типы файлов оболочки, шаги, синтаксис и запуск в редакторе. */

static const gchar shell_source[] =
	"# a dirty buffer\n"
	"value=4\n"
	"false\n"
	"seen=$?\n"
	"speak() {\n"
	"    printf 'hello:%s\\n' \"$1\"\n"
	"}\n"
	"for n in 1 2; do\n"
	"    value=$((value+n))\n"
	"done\n"
	"cat <<'END'\n"
	"heredoc text\n"
	"END\n"
	"read -r name\n"
	"printf 'state:%s:%s\\n' \"$value\" \"$seen\"\n"
	"speak \"$name\"\n";

static gboolean shell_fixture_ash;
static GtkWidget *shell_dialog;

/* EN: Verify normal shell function tagging and comment highlighting in doc.
 * RU: Проверяет теги функций и подсветку комментариев оболочки в doc. */
static gboolean shell_editor_ready(GeanyDocument *doc)
{
	if (!doc->tm_file)
		return FALSE;
	const GPtrArray *tags = doc->tm_file->tags_array;
	for (guint i = 0; i < tags->len; i++)
	{
		const TMTag *tag = g_ptr_array_index(tags, i);
		if (g_str_equal(tag->name, "speak"))
		{
			ScintillaObject *sci = doc->editor->sci;
			scintilla_send_message(sci, SCI_COLOURISE, 0, -1);
			g_assert_cmpint(scintilla_send_message(sci, SCI_GETSTYLEAT, 0, 0), ==, SCE_SH_COMMENTLINE);
			return TRUE;
		}
	}
	return FALSE;
}

/* EN: Open action through the editor's shell menu and locate its native window.
 * RU: Запускает action из меню оболочки и находит штатное окно. */
static void open_shell_action(const gchar *action)
{
	gchar *name = g_strdup_printf("insight-tools-%s-%s", shell_fixture_ash ? "ash" : "bash", action);
	command(name);
	g_free(name);
	GList *windows = gtk_window_list_toplevels();
	shell_dialog = NULL;
	for (GList *item = windows; item && !shell_dialog; item = item->next)
		if (g_str_equal(gtk_widget_get_name(item->data), "insight-shell-window"))
			shell_dialog = item->data;
	g_list_free(windows);
	g_assert_true(GTK_IS_WINDOW(shell_dialog));
	status = GTK_LABEL(named(shell_dialog, "insight-shell-status"));
	output = gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(shell_dialog, "insight-shell-output")));
}

/* EN: Click the shell control named name.
 * RU: Нажимает кнопку оболочки с именем name. */
static void click_shell(const gchar *name)
{
	GtkWidget *button = named(shell_dialog, name);
	g_assert_true(GTK_IS_BUTTON(button));
	g_assert_true(gtk_widget_get_sensitive(button));
	gtk_button_clicked(GTK_BUTTON(button));
}

/* EN: Drive the editor shell scenario on a timer. data is unused.
 * RU: Выполняет проверку оболочки в редакторе по таймеру. data не используется. */
static gboolean shell_test_step(gpointer data)
{
	(void)data;
	GeanyDocument *doc = document_get_current();
	static const guint pauses[] = {2, 3, 4, 5, 8, 11, 14};
	if (phase > 0 && phase <= G_N_ELEMENTS(pauses))
	{
		guint line = pauses[phase - 1];
		gchar *expected = g_strdup_printf("Paused before line %u", line);
		gboolean ready = g_str_equal(gtk_label_get_text(status), expected);
		g_free(expected);
		if (!ready)
			return G_SOURCE_CONTINUE;
		click_shell("insight-shell-source");
		ScintillaObject *sci = doc->editor->sci;
		g_assert_cmpint(sci_get_line_from_position(sci, sci_get_current_position(sci)) + 1, ==, line);
		if (line == 14)
		{
			g_assert_true(output_contains("heredoc text"));
			GtkEntry *entry = GTK_ENTRY(named(shell_dialog, "insight-shell-input"));
			gtk_entry_set_text(entry, "Geany");
			click_shell("insight-shell-send");
			click_shell("insight-shell-continue");
		}
		else
		{
			g_assert_false(output_contains("heredoc text"));
			click_shell("insight-shell-step");
		}
		phase++;
		return G_SOURCE_CONTINUE;
	}
	switch (phase)
	{
		case 0:
			if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, lua_path))
				return G_SOURCE_CONTINUE;
			g_assert_cmpstr(doc->file_type->name, ==, shell_fixture_ash ? "Ash" : "Bash");
			window = gtk_widget_get_toplevel(GTK_WIDGET(doc->editor->sci));
			edit(shell_source);
			open_shell_action("step");
			break;
		case 8:
			if (!g_str_equal(gtk_label_get_text(status), "Shell script finished") || !shell_editor_ready(doc))
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("state:7:1"));
			g_assert_true(output_contains("hello:Geany"));
			edit("printf 'should not execute\\n'\nif then\n");
			open_shell_action("check");
			break;
		case 9:
			if (!g_str_has_prefix(gtk_label_get_text(status), "Script exited with status"))
				return G_SOURCE_CONTINUE;
			g_assert_false(output_contains("should not execute"));
			g_assert_true(output_contains("yntax error"));
			document_set_text_changed(doc, FALSE);
			doc = document_open_file(python_path, FALSE, NULL, NULL);
			g_assert_true(DOC_VALID(doc));
			g_assert_cmpstr(doc->file_type->name, ==, shell_fixture_ash ? "Ash" : "Bash");
			edit("printf 'normal run\\n'\n");
			open_shell_action("run");
			break;
		case 10:
			if (!g_str_equal(gtk_label_get_text(status), "Shell script finished"))
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("normal run"));
			edit("printf 'loop started\\n'\nsleep 30\n");
			open_shell_action("run");
			break;
		case 11:
			if (!output_contains("loop started"))
				return G_SOURCE_CONTINUE;
			click_shell("insight-shell-stop");
			break;
		case 12:
			if (!g_str_equal(gtk_label_get_text(status), "Shell script stopped"))
				return G_SOURCE_CONTINUE;
			document_set_text_changed(doc, FALSE);
			gtk_widget_destroy(shell_dialog);
			g_print("Shell editor features passed for %s\n", shell_fixture_ash ? "ash" : "Bash");
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
			return G_SOURCE_REMOVE;
		default:
			g_assert_not_reached();
	}
	phase++;
	return G_SOURCE_CONTINUE;
}
