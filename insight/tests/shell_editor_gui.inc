/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises shell filetypes, debugger controls, syntax checking and execution.
 * RU: Проверяет типы файлов оболочки, команды отладки, синтаксис и запуск. */

static const gchar shell_source[] =
	"# a dirty buffer\n"
	"set -uC; value=4; empty=; display=$(printf 'first\\nsecond')\n"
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
	"speak \"$name\"\n"
	"printf 'args:%s|%s|%s|%s|%s\\n' \"$#\" \"$1\" \"$2\" \"$3\" \"$4\"\n"
	"printf 'cwd:%s\\n' \"${PWD##*/}\"\n";

static const gchar shell_run_source[] =
	"printf 'args:%s|%s|%s|%s|%s\\n' \"$#\" \"$1\" \"$2\" \"$3\" \"$4\"\n"
	"printf 'cwd:%s\\n' \"${PWD##*/}\"\n";

static gboolean shell_fixture_ash;
static GtkWidget *shell_dialog;
static gchar *shell_fixture_directory;

enum { ERROR_MARKER_MASK = 1u << 15, PAUSE_MARKER_MASK = 1u << 16, BREAKPOINT_MASK = 1u << 17 };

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

/* EN: Invoke action in the editor's current shell menu.
 * RU: Выполняет action в меню текущей оболочки. */
static void shell_menu_action(const gchar *action)
{
	gchar *name = g_strdup_printf("insight-tools-%s-%s", shell_fixture_ash ? "ash" : "bash", action);
	command(name);
	g_free(name);
}

/* EN: Apply fixture arguments and directory. When data is true, verify and disable an existing profile.
 * RU: Задаёт тестовые аргументы и каталог. Если data истинно, проверяет и отключает существующий профиль. */
static gboolean shell_apply_settings(gpointer data)
{
	GList *windows = gtk_window_list_toplevels();
	GtkWidget *dialog = NULL;
	for (GList *item = windows; item && !dialog; item = item->next)
		if (g_str_equal(gtk_widget_get_name(item->data), "insight-shell-settings"))
			dialog = item->data;
	g_list_free(windows);
	g_assert_true(GTK_IS_DIALOG(dialog));
	GtkWidget *arguments = named(dialog, "insight-shell-settings-arguments");
	GtkWidget *directory = named(dialog, "insight-shell-settings-directory");
	GtkToggleButton *remember = GTK_TOGGLE_BUTTON(named(dialog, "insight-shell-settings-remember"));
	g_assert_cmpint(gtk_toggle_button_get_active(remember), ==, GPOINTER_TO_INT(data));
	if (data)
	{
		g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(arguments)), ==, "'two words' '-n' '' '$HOME'");
		g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(directory)), ==, "shell fixture");
	}
	gtk_entry_set_text(GTK_ENTRY(arguments), "'two words' '-n' '' '$HOME'");
	gtk_entry_set_text(GTK_ENTRY(directory), "shell fixture");
	gtk_toggle_button_set_active(remember, !data);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_APPLY);
	return G_SOURCE_REMOVE;
}

/* EN: Open action through the editor's shell menu and locate its native window.
 * RU: Запускает action из меню оболочки и находит штатное окно. */
static void open_shell_action(const gchar *action)
{
	shell_menu_action(action);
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

/* EN: Place the caret in doc on the one-based line.
 * RU: Ставит курсор в doc на строку line, считая с единицы. */
static void shell_caret(GeanyDocument *doc, guint line)
{
	ScintillaObject *sci = doc->editor->sci;
	sci_set_current_position(sci, sci_get_position_from_line(sci, line - 1), FALSE);
}

/* EN: Assert that mask identifies a single source marker on line in doc, or no marker for zero.
 * RU: Проверяет одну метку mask в doc на строке line либо отсутствие метки при нуле. */
static void shell_expect_marker(GeanyDocument *doc, guint mask, gint line)
{
	ScintillaObject *sci = doc->editor->sci;
	g_assert_cmpint(scintilla_send_message(sci, SCI_MARKERNEXT, 0, mask), ==, line - 1);
	if (line)
		g_assert_cmpint(scintilla_send_message(sci, SCI_MARKERNEXT, line, mask), ==, -1);
}

/* EN: Jump to the error from the shell window and verify its marker at line in doc.
 * RU: Переходит из окна оболочки к ошибке и проверяет её метку в doc на строке line. */
static void shell_expect_syntax_error(GeanyDocument *doc, gint line)
{
	g_assert_false(output_contains("should not execute"));
	g_assert_true(output_contains("yntax error"));
	shell_expect_marker(doc, ERROR_MARKER_MASK, line);
	click_shell("insight-shell-source");
	ScintillaObject *sci = doc->editor->sci;
	g_assert_cmpint(sci_get_line_from_position(sci, sci_get_current_position(sci)) + 1, ==, line);
}

/* EN: Send the native marker-margin notification for Shift-click on doc's one-based line.
 * RU: Передаёт штатное уведомление о Shift-щелчке по полю меток doc на строке line от единицы. */
static void shell_shift_click(GeanyDocument *doc, gint line)
{
	ScintillaObject *sci = doc->editor->sci;
	SCNotification notice = {0};
	notice.nmhdr.code = SCN_MARGINCLICK;
	notice.margin = 0;
	notice.modifiers = SCMOD_SHIFT;
	notice.position = sci_get_position_from_line(sci, line - 1);
	g_signal_emit_by_name(sci, "sci-notify", SCN_MARGINCLICK, &notice);
	g_assert_false(scintilla_send_message(sci, SCI_MARKERGET, line - 1, 0) & (1u << 1));
}

/* EN: Close an unchanged doc and reopen the same test script from disk.
 * RU: Закрывает неизменённый doc и открывает тот же тестовый скрипт с диска. */
static GeanyDocument *shell_reopen(GeanyDocument *doc)
{
	g_assert_true(document_close(doc));
	doc = document_open_file(lua_path, FALSE, NULL, NULL);
	g_assert_true(DOC_VALID(doc));
	return doc;
}

/* EN: Exercise saved markers on the original file, after a Save and after external edits.
 * RU: Проверяет сохранённые метки исходного файла, сохранения правок и внешних изменений. */
static void shell_check_persistence(void)
{
	GeanyDocument *doc = document_find_by_filename(lua_path);
	g_assert_true(DOC_VALID(doc));
	g_assert_true(document_close(doc));
	const gchar *shebang = shell_fixture_ash ? "#!/usr/bin/busybox ash\n" : "#!/usr/bin/env bash\n";
	gchar *contents = g_strconcat(shebang, ":\nprintf 'anchor\\n'\n:\n", shell_run_source, NULL);
	g_assert_true(g_file_set_contents(lua_path, contents, -1, NULL));
	doc = document_open_file(lua_path, FALSE, NULL, NULL);
	g_assert_true(DOC_VALID(doc));
	shell_expect_marker(doc, BREAKPOINT_MASK, 0);
	shell_shift_click(doc, 3);
	shell_caret(doc, 2);
	shell_menu_action("breakpoint");
	shell_caret(doc, 3);
	shell_menu_action("next-breakpoint");
	ScintillaObject *sci = doc->editor->sci;
	g_assert_cmpint(sci_get_line_from_position(sci, sci_get_current_position(sci)), ==, 1);

	doc = shell_reopen(doc);
	sci = doc->editor->sci;
	g_assert_cmpint(scintilla_send_message(sci, SCI_MARKERNEXT, 0, BREAKPOINT_MASK), ==, 1);
	g_assert_cmpint(scintilla_send_message(sci, SCI_MARKERNEXT, 2, BREAKPOINT_MASK), ==, 2);
	gint edit_position = sci_get_position_from_line(sci, 1);
	scintilla_send_message(sci, SCI_INSERTTEXT, edit_position, (sptr_t)"# saved edit\n");
	g_assert_true(document_save_file(doc, FALSE));
	doc = shell_reopen(doc);
	sci = doc->editor->sci;
	g_assert_cmpint(scintilla_send_message(sci, SCI_MARKERNEXT, 0, BREAKPOINT_MASK), ==, 2);
	g_assert_cmpint(scintilla_send_message(sci, SCI_MARKERNEXT, 3, BREAKPOINT_MASK), ==, 3);
	g_assert_true(document_close(doc));

	gchar *revision = g_strconcat(shebang, "# external edit\n# another line\n", strchr(contents, '\n') + 1, NULL);
	g_assert_true(g_file_set_contents(lua_path, revision, -1, NULL));
	g_free(revision);
	g_free(contents);
	doc = document_open_file(lua_path, FALSE, NULL, NULL);
	g_assert_true(DOC_VALID(doc));
	shell_expect_marker(doc, BREAKPOINT_MASK, 5);
	shell_menu_action("clear-breakpoints");
	doc = shell_reopen(doc);
	shell_expect_marker(doc, BREAKPOINT_MASK, 0);
}

/* EN: Request name from the current paused interpreter.
 * RU: Запрашивает переменную name у приостановленного интерпретатора. */
static void shell_inspect_name(const gchar *name)
{
	GtkWidget *entry = named(shell_dialog, "insight-shell-variable-name");
	gtk_entry_set_text(GTK_ENTRY(entry), name);
	click_shell("insight-shell-inspect");
}

/* EN: Compare the inspector contents to expected once an asynchronous request finishes.
 * RU: После завершения асинхронного запроса сравнивает результат с expected. */
static gboolean shell_inspection_ready(const gchar *expected)
{
	if (!gtk_widget_get_sensitive(named(shell_dialog, "insight-shell-inspect")))
		return FALSE;
	GtkWidget *value = named(shell_dialog, "insight-shell-variable-value");
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(value));
	GtkTextIter begin, end;
	gtk_text_buffer_get_bounds(buffer, &begin, &end);
	gchar *text = gtk_text_buffer_get_text(buffer, &begin, &end, FALSE);
	g_assert_cmpstr(text, ==, expected);
	g_free(text);
	return TRUE;
}

/* EN: Check editor selection, variable inspection, breakpoint changes and run-to-cursor in doc.
 * RU: Проверяет курсор, значения, изменение точек останова и выполнение до курсора в doc. */
static gboolean shell_loop_pause(GeanyDocument *doc)
{
	static guint inspection;
	static const gchar *const names[] = {"value", "display", "empty", "nonexistent", "invalid-name"};
	static const gchar *const values[] = {"4", "first\nsecond", "Variable is empty",
		"Variable is unset", "Enter a shell variable name"};
	if (!inspection || shell_inspection_ready(values[inspection - 1]))
	{
		if (inspection == G_N_ELEMENTS(names))
		{
			shell_caret(doc, 9);
			shell_menu_action("breakpoint");
			shell_caret(doc, 14);
			shell_menu_action("breakpoint");
			shell_caret(doc, 12);
			click_shell("insight-shell-until");
			return TRUE;
		}
		shell_inspect_name(names[inspection++]);
	}
	return FALSE;
}

/* EN: Drive the shell debugger and regular editor actions on a timer. data is unused.
 * RU: Проверяет отладчик и обычные команды оболочки по таймеру. data не используется. */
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
		shell_expect_marker(doc, PAUSE_MARKER_MASK, line);
		static gboolean restarted;
		if (line == 2 && !restarted)
		{
			static const gchar fresh[] = "printf 'fresh snapshot\\n'\n";
			ScintillaObject *sci = doc->editor->sci;
			scintilla_send_message(sci, SCI_APPENDTEXT, strlen(fresh), (sptr_t)fresh);
			shell_expect_marker(doc, PAUSE_MARKER_MASK, 0);
			g_assert_false(gtk_widget_get_sensitive(named(shell_dialog, "insight-shell-source")));
			click_shell("insight-shell-restart");
			restarted = TRUE;
			return G_SOURCE_CONTINUE;
		}
		click_shell("insight-shell-source");
		ScintillaObject *sci = doc->editor->sci;
		g_assert_cmpint(sci_get_line_from_position(sci, sci_get_current_position(sci)) + 1, ==, line);
		if (line == 14)
		{
			g_assert_true(output_contains("heredoc text"));
			shell_menu_action("clear-breakpoints");
			GtkEntry *entry = GTK_ENTRY(named(shell_dialog, "insight-shell-input"));
			gtk_entry_set_text(entry, "Geany");
			click_shell("insight-shell-send");
			click_shell("insight-shell-continue");
		}
		else if (line == 8)
		{
			if (!shell_loop_pause(doc))
				return G_SOURCE_CONTINUE;
		}
		else
		{
			g_assert_false(output_contains("heredoc text"));
			click_shell(line == 5 || line == 11 ? "insight-shell-continue" : "insight-shell-step");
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
			gchar *directory = g_path_get_dirname(lua_path);
			shell_fixture_directory = g_build_filename(directory, "shell fixture", NULL);
			g_free(directory);
			g_assert_cmpint(g_mkdir(shell_fixture_directory, 0700), ==, 0);
			g_idle_add(shell_apply_settings, NULL);
			shell_menu_action("settings");
			edit(shell_source);
			shell_caret(doc, 9);
			shell_menu_action("breakpoint");
			shell_caret(doc, 16);
			shell_menu_action("breakpoint");
			open_shell_action("step");
			break;
		case 8:
			if (!g_str_equal(gtk_label_get_text(status), "Shell script finished") || !shell_editor_ready(doc))
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("state:7:1"));
			g_assert_true(output_contains("hello:Geany"));
			g_assert_true(output_contains("args:4|two words|-n||$HOME"));
			g_assert_true(output_contains("cwd:shell fixture"));
			g_assert_true(output_contains("fresh snapshot"));
			shell_expect_marker(doc, PAUSE_MARKER_MASK, 0);
			edit("printf 'should not execute\\n'\n)\n");
			open_shell_action("check");
			break;
		case 9:
			if (!g_str_has_prefix(gtk_label_get_text(status), "Script exited with status"))
				return G_SOURCE_CONTINUE;
			shell_expect_syntax_error(doc, 2);
			edit("# incomplete conditional\nif true; then\n  :\n");
			shell_expect_marker(doc, ERROR_MARKER_MASK, 0);
			open_shell_action("step");
			break;
		case 10:
			if (!g_str_has_prefix(gtk_label_get_text(status), "Script exited with status"))
				return G_SOURCE_CONTINUE;
			shell_expect_syntax_error(doc, 4);
			edit(shell_run_source);
			open_shell_action("run");
			break;
		case 11:
			if (!g_str_equal(gtk_label_get_text(status), "Shell script finished"))
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("args:4|two words|-n||$HOME"));
			g_assert_true(output_contains("cwd:shell fixture"));
			document_set_text_changed(doc, FALSE);
			doc = document_open_file(python_path, FALSE, NULL, NULL);
			g_assert_true(DOC_VALID(doc));
			g_assert_cmpstr(doc->file_type->name, ==, shell_fixture_ash ? "Ash" : "Bash");
			edit("printf 'normal run:%s\\n' \"$#\"\n");
			open_shell_action("run");
			break;
		case 12:
			if (!g_str_equal(gtk_label_get_text(status), "Shell script finished"))
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("normal run:0"));
			edit("printf 'loop started\\n'\nsleep 30\n");
			click_shell("insight-shell-restart");
			break;
		case 13:
			if (!output_contains("loop started"))
				return G_SOURCE_CONTINUE;
			click_shell("insight-shell-stop");
			break;
		case 14:
			if (!g_str_equal(gtk_label_get_text(status), "Shell script stopped"))
				return G_SOURCE_CONTINUE;
			document_set_text_changed(doc, FALSE);
			shell_check_persistence();
			open_shell_action("run");
			break;
		case 15:
			if (!g_str_equal(gtk_label_get_text(status), "Shell script finished"))
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("args:4|two words|-n||$HOME"));
			g_assert_true(output_contains("cwd:shell fixture"));
			g_idle_add(shell_apply_settings, GINT_TO_POINTER(TRUE));
			shell_menu_action("settings");
			shell_reopen(doc);
			open_shell_action("run");
			break;
		case 16:
			if (!g_str_equal(gtk_label_get_text(status), "Shell script finished"))
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("args:0||||"));
			g_assert_cmpint(g_rmdir(shell_fixture_directory), ==, 0);
			g_clear_pointer(&shell_fixture_directory, g_free);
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
