/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises selected snapshots, interactive stdin and diagnostic navigation in Geany.
 * RU: Проверяет запуск выделения, интерактивный stdin и переход к ошибкам в Geany. */

static const gchar lua_interaction[] =
	"error('Outside Lua selection')\n"
	"print('Ready for a line')\n"
	"local name = io.read()\n"
	"watch(name)\n"
	"print('Hello, ' .. name)\n"
	"assert(io.read() == nil)\n"
	"print('Lua input ended')\n"
	"error('After Lua selection')\n";
static const gchar python_interaction[] =
	"raise AssertionError('Outside Python selection')\n"
	"if True:\n"
	"    import sys\n"
	"    name = input('Your name? ')\n"
	"    poem = \"\"\"one\n"
	"    two\"\"\"\n"
	"    watch(name)\n"
	"    print(f'Hello, {name}')\n"
	"    assert poem == 'one\\n    two'\n"
	"    print('Rest of input:', len(sys.stdin.read()))\n"
	"raise AssertionError('After Python selection')\n";

enum
{
	INTERACTION_LUA_OPEN,
	INTERACTION_LUA_PROMPT,
	INTERACTION_LUA_VALUE,
	INTERACTION_LUA_EOF,
	INTERACTION_LUA_ERROR,
	INTERACTION_LUA_SYNTAX,
	INTERACTION_PYTHON_PROMPT,
	INTERACTION_PYTHON_VALUE,
	INTERACTION_PYTHON_EOF,
	INTERACTION_PYTHON_ERROR,
	INTERACTION_PYTHON_SELECT,
	INTERACTION_PYTHON_SYNTAX,
	INTERACTION_PYTHON_CANCEL_INPUT,
	INTERACTION_PYTHON_STOPPED,
};

static GtkEntry *stdin_entry;
static GtkWidget *send_input;
static GtkWidget *send_eof;
static GtkWidget *goto_error;
static GeanyDocument *lua_document;
static GeanyDocument *python_document;

/* EN: Select the exact range of doc beginning offset bytes into first line
 * through last, using zero-based line numbers.
 * RU: Выделяет в doc диапазон от offset байтов строки first по last
 * включительно. Нумерация строк от нуля. */
static void select_lines(GeanyDocument *doc, gint first, gint last, gint offset)
{
	ScintillaObject *sci = doc->editor->sci;
	gint begin = sci_get_position_from_line(sci, first) + offset;
	gint end = sci_get_line_end_position(sci, last);
	scintilla_send_message(sci, SCI_SETSEL, begin, end);
}

/* EN: Send text through the editor input; enter activates the entry and false uses Send.
 * RU: Отправляет text через поле редактора: enter активирует поле, false нажимает Send. */
static void send_line(const gchar *text, gboolean enter)
{
	g_assert_true(gtk_widget_get_sensitive(GTK_WIDGET(stdin_entry)));
	gtk_entry_set_text(stdin_entry, text);
	if (enter)
		g_signal_emit_by_name(stdin_entry, "activate");
	else
		gtk_button_clicked(GTK_BUTTON(send_input));
	g_assert_cmpstr(gtk_entry_get_text(stdin_entry), ==, "");
}

/* EN: End standard input using the Playground EOF button.
 * RU: Закрывает стандартный ввод кнопкой EOF в Playground. */
static void end_input(void)
{
	g_assert_true(gtk_widget_get_sensitive(send_eof));
	gtk_button_clicked(GTK_BUTTON(send_eof));
	g_assert_false(gtk_widget_get_sensitive(GTK_WIDGET(stdin_entry)));
}

/* EN: Jump to the error from the active document and verify destination doc and zero-based line.
 * RU: Переходит к ошибке из активного документа и проверяет назначение doc и строку line от нуля. */
static void check_jump(GeanyDocument *doc, gint line)
{
	g_assert_cmpstr(gtk_label_get_text(status), ==, "Script exited with status 1");
	g_assert_true(gtk_widget_get_sensitive(goto_error));
	gtk_button_clicked(GTK_BUTTON(goto_error));
	g_assert_true(document_get_current() == doc);
	ScintillaObject *sci = doc->editor->sci;
	g_assert_cmpint(sci_get_current_position(sci), ==, sci_get_position_from_line(sci, line));
}

/* EN: Run the interactive native scenarios. data is unused. The timer ends after success.
 * RU: Выполняет интерактивные сценарии редактора. data не используется, таймер завершается при успехе. */
static gboolean interaction_step(gpointer data)
{
	(void)data;
	GeanyDocument *doc = document_get_current();
	gboolean completed = run_button && gtk_widget_get_sensitive(run_button);
	switch (phase)
	{
		case INTERACTION_LUA_OPEN:
			if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, lua_path))
				return G_SOURCE_CONTINUE;
			lua_document = doc;
			window = gtk_widget_get_toplevel(GTK_WIDGET(doc->editor->sci));
			gtk_window_resize(GTK_WINDOW(window), 1260, 720);
			edit(lua_interaction);
			select_lines(doc, 1, 6, 0);
			command("insight-tools-lua-playground-selection");
			find_controls();
			stdin_entry = GTK_ENTRY(named(page, "insight-script-playground-stdin"));
			send_input = named(page, "insight-script-playground-send");
			send_eof = named(page, "insight-script-playground-eof");
			goto_error = named(page, "insight-script-playground-goto-error");
			g_assert_true(GTK_IS_ENTRY(stdin_entry));
			g_assert_true(GTK_IS_BUTTON(goto_error));
			break;
		case INTERACTION_LUA_PROMPT:
			if (!output_contains("Ready for a line"))
				return G_SOURCE_CONTINUE;
			g_assert_false(completed);
			send_line("Луна", FALSE);
			break;
		case INTERACTION_LUA_VALUE:
			if (!output_contains("Hello, Луна") || !annotation_contains(3, "Луна") ||
				!gtk_widget_get_sensitive(send_eof))
				return G_SOURCE_CONTINUE;
			end_input();
			break;
		case INTERACTION_LUA_EOF:
			if (!completed)
				return G_SOURCE_CONTINUE;
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			g_assert_true(output_contains("Lua input ended"));
			g_assert_false(output_contains("Outside Lua selection"));
			g_assert_false(output_contains("After Lua selection"));
			g_assert_false(gtk_widget_get_sensitive(send_eof));
			check_snapshot(lua_path, lua_disk, lua_interaction);
			edit("error('outside')\n\nlocal function fail()\n    error('Lua failure')\nend\nfail()\n");
			select_lines(doc, 2, 5, 0);
			command("insight-tools-lua-playground-selection");
			break;
		case INTERACTION_LUA_ERROR:
			if (!completed)
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("Lua failure"));
			check_jump(lua_document, 3);
			gtk_toggle_button_set_active(inline_values, FALSE);
			edit("print('ok')\nlocal x = @\n");
			gtk_button_clicked(GTK_BUTTON(run_button));
			break;
		case INTERACTION_LUA_SYNTAX:
			if (!completed)
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("unexpected symbol"));
			check_jump(lua_document, 1);
			document_set_text_changed(lua_document, FALSE);
			python_document = document_open_file(python_path, FALSE, NULL, NULL);
			g_assert_true(DOC_VALID(python_document));
			g_assert_true(document_get_current() == python_document);
			edit(python_interaction);
			gtk_toggle_button_set_active(inline_values, TRUE);
			select_lines(python_document, 2, 9, 4);
			command("insight-tools-python-playground-selection");
			break;
		case INTERACTION_PYTHON_PROMPT:
			if (!output_contains("Your name?"))
				return G_SOURCE_CONTINUE;
			g_assert_false(completed);
			send_line("Мир", TRUE);
			break;
		case INTERACTION_PYTHON_VALUE:
			if (!output_contains("Hello, Мир") || !annotation_contains(6, "Мир") ||
				!gtk_widget_get_sensitive(send_eof))
				return G_SOURCE_CONTINUE;
			g_assert_true(gtk_widget_get_sensitive(send_eof));
			g_assert_false(gtk_widget_get_sensitive(goto_error));
			capture("GEANY_SCRIPT_INTERACTION_SCREENSHOT");
			end_input();
			break;
		case INTERACTION_PYTHON_EOF:
			if (!completed)
				return G_SOURCE_CONTINUE;
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			g_assert_true(output_contains("Rest of input: 0"));
			g_assert_false(output_contains("Outside Python selection"));
			g_assert_false(output_contains("After Python selection"));
			check_snapshot(python_path, python_disk, python_interaction);
			edit("raise AssertionError('outside')\nif True:\n    def fail():\n        raise ValueError('Python failure')\n    fail()\n");
			select_lines(doc, 2, 4, 4);
			command("insight-tools-python-playground-selection");
			break;
		case INTERACTION_PYTHON_ERROR:
			if (!completed)
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("Python failure"));
			gtk_notebook_set_current_page(GTK_NOTEBOOK(ui_lookup_widget(window, "notebook1")),
				document_get_notebook_page(lua_document));
			check_jump(python_document, 3);
			edit("print('before')\n\n>>>\n");
			g_assert_false(gtk_widget_get_sensitive(goto_error));
			gtk_toggle_button_set_active(inline_values, FALSE);
			select_lines(python_document, 2, 2, 0);
			break;
		case INTERACTION_PYTHON_SELECT:
		{
			GtkWidget *selection = named(page, "insight-script-playground-run-selection");
			g_assert_true(gtk_widget_get_sensitive(selection));
			gtk_button_clicked(GTK_BUTTON(selection));
			break;
		}
		case INTERACTION_PYTHON_SYNTAX:
			if (!completed)
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("SyntaxError"));
			check_jump(python_document, 2);
			edit("# the previous error is stale\n");
			g_assert_false(gtk_widget_get_sensitive(goto_error));
			edit("print('Waiting for Stop')\nwhile True:\n    pass\n");
			gtk_button_clicked(GTK_BUTTON(run_button));
			break;
		case INTERACTION_PYTHON_CANCEL_INPUT:
		{
			if (!output_contains("Waiting for Stop"))
				return G_SOURCE_CONTINUE;
			GString *line = g_string_sized_new(4095 * 4);
			for (guint i = 0; i < 4095; i++)
				g_string_append_unichar(line, 0x1f642);
			send_line(line->str, TRUE);
			g_string_free(line, TRUE);
			g_assert_false(gtk_widget_get_sensitive(send_input));
			g_assert_true(gtk_widget_get_sensitive(GTK_WIDGET(stdin_entry)));
			gtk_button_clicked(GTK_BUTTON(stop_button));
			break;
		}
		case INTERACTION_PYTHON_STOPPED:
			if (!completed)
				return G_SOURCE_CONTINUE;
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground stopped");
			g_assert_false(gtk_widget_get_sensitive(GTK_WIDGET(stdin_entry)));
			document_set_text_changed(python_document, FALSE);
			g_print("Lua and Python passed interactive stdin, EOF, selected source positions, syntax and runtime navigation\n");
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
			return G_SOURCE_REMOVE;
	}
	phase++;
	return G_SOURCE_CONTINUE;
}
