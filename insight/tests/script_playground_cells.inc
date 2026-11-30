/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Tests native Playground cell boundaries, results and guarded advancement.
 * RU: Проверяет границы ячеек, результаты и переход между ячейками Playground. */

static const gchar lua_cells[] =
	"watch(10)\r\n"
	"-- %% First\r\n"
	"local text = [[\r\n"
	"-- %% Inside a string\r\n"
	"]]\r\n"
	"assert(text:find('Inside a string'))\r\n"
	"watch(41)\r\n"
	"print('Lua first')\r\n"
	"-- %% Second\r\n"
	"assert(text == nil)\r\n"
	"watch(99)\r\n"
	"print('Lua second')\r\n"
	"-- %% Error\r\n"
	"error('cell failure')\r\n"
	"-- %% End\r\n"
	"error('outside the failed cell')\r\n";

static const gchar python_cells[] =
	"# %% Squares\n"
	"quote = \"\"\"First line\n"
	"# %% Inside a string\n"
	"Second line\"\"\"\n"
	"assert 'Inside a string' in quote\n"
	"[1, 4, 9]\n"
	"# %% Watch\n"
	"assert 'quote' not in globals()\n"
	"watch(123)\n"
	"# %% Prompt\n"
	"input('Cell input? ')\n"
	"# %% End\n"
	"error_outside_the_prompt()\n";

static const gchar python_replay[] =
	"# %% Setup\n"
	"from math import sqrt\n"
	"number = 81\n"
	"# %% Result\n"
	"watch(sqrt(number))\n"
	"# %% Unreached\n"
	"raise RuntimeError('executed a later cell')\n";

static const gchar lua_replay[] =
	"local count = 3\n"
	"-- %% Double\n"
	"local result = count * 2\n"
	"watch(result)\n"
	"-- %% Unreached\n"
	"error('executed a later cell')\n";

/* EN: Set the caret in doc to the beginning of zero-based line.
 * RU: Ставит курсор doc в начало строки line от нуля. */
static void choose_cell_line(GeanyDocument *doc, gint line)
{
	ScintillaObject *sci = doc->editor->sci;
	sci_set_current_position(sci, sci_get_position_from_line(sci, line), FALSE);
}

/* EN: Assert that doc's caret is on zero-based line.
 * RU: Проверяет, что курсор doc находится на строке line от нуля. */
static void assert_cell_line(GeanyDocument *doc, gint line)
{
	ScintillaObject *sci = doc->editor->sci;
	g_assert_cmpint(sci_get_line_from_position(sci, sci_get_current_position(sci)), ==, line);
}

/* EN: Invoke the cell action by name from the panel's native popup menu.
 * RU: Выполняет команду ячейки по name из штатного меню панели. */
static void panel_cell_command(const gchar *name)
{
	GtkWidget *button = named(page, "insight-script-playground-cell");
	g_assert_true(GTK_IS_MENU_BUTTON(button));
	GtkMenu *popup = gtk_menu_button_get_popup(GTK_MENU_BUTTON(button));
	GtkWidget *item = named(GTK_WIDGET(popup), name);
	g_assert_true(GTK_IS_MENU_ITEM(item));
	gtk_menu_item_activate(GTK_MENU_ITEM(item));
}

/* EN: Select the second row in the native chooser. data is its expected title.
 * RU: Выбирает вторую строку в штатном списке. data содержит ожидаемый заголовок. */
static gboolean choose_second_cell(gpointer data)
{
	GList *windows = gtk_window_list_toplevels();
	GtkWidget *dialog = NULL;
	for (GList *item = windows; item && !dialog; item = item->next)
		if (g_strcmp0(gtk_widget_get_name(item->data), "insight-playground-cell-picker") == 0)
			dialog = item->data;
	g_list_free(windows);
	g_assert_true(GTK_IS_DIALOG(dialog));
	GtkTreeView *tree = GTK_TREE_VIEW(named(dialog, "insight-playground-cell-list"));
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 3);
	GtkTreeIter iter;
	g_assert_true(gtk_tree_model_iter_nth_child(model, &iter, NULL, 1));
	gchar *title = NULL;
	gtk_tree_model_get(model, &iter, 1, &title, -1);
	g_assert_cmpstr(title, ==, data);
	g_free(title);
	gtk_tree_selection_select_iter(gtk_tree_view_get_selection(tree), &iter);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Exercise both interpreters and finish through the native quit action. data is unused.
 * RU: Проверяет оба интерпретатора и завершает редактор штатной командой. data не используется. */
static gboolean cells_step(gpointer data)
{
	(void)data;
	GeanyDocument *doc = document_get_current();
	if (phase != 0 && phase != 9 && !gtk_widget_get_sensitive(run_button))
		return G_SOURCE_CONTINUE;
	switch (phase)
	{
		case 0:
			if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, lua_path))
				return G_SOURCE_CONTINUE;
			window = gtk_widget_get_toplevel(GTK_WIDGET(doc->editor->sci));
			edit(lua_cells);
			choose_cell_line(doc, 0);
			command("insight-tools-lua-playground-advance");
			find_controls();
			break;
		case 1:
			assert_cell_line(doc, 1);
			g_assert_true(annotation_contains(0, "10"));
			g_assert_true(annotation_contains(6, ""));
			command("insight-tools-lua-playground-advance");
			break;
		case 2:
			assert_cell_line(doc, 8);
			g_assert_true(annotation_contains(6, "41"));
			g_assert_true(annotation_contains(0, "10"));
			g_assert_true(output_contains("Lua first"));
			g_assert_false(output_contains("Lua second"));
			panel_cell_command("insight-script-playground-run-cell");
			break;
		case 3:
			assert_cell_line(doc, 8);
			g_assert_true(annotation_contains(6, "41"));
			g_assert_true(annotation_contains(10, "99"));
			g_assert_true(output_contains("Lua second"));
			gtk_toggle_button_set_active(inline_values, FALSE);
			command("insight-tools-lua-playground-advance");
			break;
		case 4:
			assert_cell_line(doc, 12);
			g_assert_true(annotation_contains(6, "41"));
			g_assert_true(annotation_contains(10, ""));
			command("insight-tools-lua-playground-advance");
			break;
		case 5:
			assert_cell_line(doc, 12);
			g_assert_true(output_contains("cell failure"));
			g_assert_false(output_contains("outside the failed cell"));
			goto_error = named(page, "insight-script-playground-goto-error");
			check_jump(doc, 13);
			g_assert_true(annotation_contains(6, "41"));
			check_snapshot(lua_path, lua_disk, lua_cells);
			document_set_text_changed(doc, FALSE);
			doc = document_open_file(python_path, FALSE, NULL, NULL);
			g_assert_true(DOC_VALID(doc));
			edit(python_cells);
			gtk_toggle_button_set_active(inline_values, TRUE);
			choose_cell_line(doc, 2);
			panel_cell_command("insight-script-playground-run-cell-advance");
			break;
		case 6:
			assert_cell_line(doc, 6);
			g_assert_true(annotation_contains(5, "[1, 4, 9]"));
			g_assert_true(annotation_contains(8, ""));
			command("insight-tools-python-playground-advance");
			break;
		case 7:
			assert_cell_line(doc, 9);
			g_assert_true(annotation_contains(5, "[1, 4, 9]"));
			g_assert_true(annotation_contains(8, "123"));
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			check_snapshot(python_path, python_disk, python_cells);
			gtk_button_clicked(GTK_BUTTON(clear_values));
			g_assert_true(annotation_contains(5, ""));
			g_assert_true(annotation_contains(8, ""));
			break;
		case 8:
			command("insight-tools-python-playground-advance");
			break;
		case 9:
			if (!output_contains("Cell input?"))
				return G_SOURCE_CONTINUE;
			choose_cell_line(doc, 0);
			stdin_entry = GTK_ENTRY(named(page, "insight-script-playground-stdin"));
			send_line("continue", TRUE);
			break;
		case 10:
			assert_cell_line(doc, 0);
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			edit(python_replay);
			choose_cell_line(doc, 0);
			g_idle_add(choose_second_cell, "Result");
			panel_cell_command("insight-script-playground-pick-cell");
			assert_cell_line(doc, 3);
			panel_cell_command("insight-script-playground-run-through-cell");
			break;
		case 11:
			assert_cell_line(doc, 3);
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			g_assert_true(annotation_contains(4, "9.0"));
			g_assert_false(output_contains("executed a later cell"));
			check_snapshot(python_path, python_disk, python_replay);
			document_set_text_changed(doc, FALSE);
			doc = document_open_file(lua_path, FALSE, NULL, NULL);
			g_assert_true(DOC_VALID(doc));
			edit(lua_replay);
			choose_cell_line(doc, 0);
			g_idle_add(choose_second_cell, "Double");
			command("insight-tools-lua-playground-pick-cell");
			assert_cell_line(doc, 1);
			command("insight-tools-lua-playground-through-cell");
			break;
		case 12:
			assert_cell_line(doc, 1);
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			g_assert_true(annotation_contains(3, "6"));
			g_assert_false(output_contains("executed a later cell"));
			check_snapshot(lua_path, lua_disk, lua_replay);
			document_set_text_changed(doc, FALSE);
			g_print("Lua and Python cells passed boundaries, guarded advancement, navigation and shared-prefix execution\n");
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
			return G_SOURCE_REMOVE;
	}
	phase++;
	return G_SOURCE_CONTINUE;
}
