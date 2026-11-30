/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Adds language-specific Playground examples and menu entry points.
 * RU: Добавляет примеры Playground и команды меню для каждого языка. */

typedef struct
{
	const gchar *filetype;
	const gchar *sample;
	const gchar *labels[8];
	const gchar *names[8];
} PlaygroundMenu;

static const PlaygroundMenu playground_menus[] = {
	[INSIGHT_PLAYGROUND_SWIFT] = {
		"Swift",
		"let numbers = [1, 2, 3, 4]\n"
		"print(numbers.map { $0 * $0 })\n",
		{"New Swift Playground", "Run Swift Buffer in Playground", "Run Swift Playground to Cursor"},
		{"insight-tools-new-swift-playground", "insight-tools-run-swift-playground", "insight-tools-swift-playground-to-cursor"},
	},
	[INSIGHT_PLAYGROUND_LUA] = {
		"Lua",
		"-- %% Squares\n"
		"local squares = {}\n"
		"for index, value in ipairs({1, 2, 3, 4}) do\n"
		"    squares[index] = value * value\n"
		"end\n"
		"watch(squares)\n"
		"print(\"Squares:\", table.concat(squares, \", \"))\n"
		"\n-- %% Count\n"
		"watch(#squares)\n",
		{"New Lua Playground", "Run Lua Buffer in Playground", "Run Lua Playground to Cursor",
			"Run Lua Selection in Playground", "Run Lua Cell in Playground", "Run Lua Cell and Advance",
			"Run Through Lua Cell", "Go to Lua Cell…"},
		{"insight-tools-new-lua-playground", "insight-tools-run-lua-playground", "insight-tools-lua-playground-to-cursor",
			"insight-tools-lua-playground-selection", "insight-tools-lua-playground-cell",
			"insight-tools-lua-playground-advance", "insight-tools-lua-playground-through-cell",
			"insight-tools-lua-playground-pick-cell"},
	},
	[INSIGHT_PLAYGROUND_PYTHON] = {
		"Python",
		"# %% Squares\n"
		"numbers = [1, 2, 3, 4]\n"
		"squares = [number * number for number in numbers]\n"
		"squares\n"
		"watch(sum(squares))\n"
		"print(\"Squares:\", squares)\n"
		"\n# %% Largest\n"
		"max(squares)\n",
		{"New Python Playground", "Run Python Buffer in Playground", "Run Python Playground to Cursor",
			"Run Python Selection in Playground", "Run Python Cell in Playground", "Run Python Cell and Advance",
			"Run Through Python Cell", "Go to Python Cell…"},
		{"insight-tools-new-python-playground", "insight-tools-run-python-playground", "insight-tools-python-playground-to-cursor",
			"insight-tools-python-playground-selection", "insight-tools-python-playground-cell",
			"insight-tools-python-playground-advance", "insight-tools-python-playground-through-cell",
			"insight-tools-python-playground-pick-cell"},
	},
};

/* EN: Handle widget's action for the language passed in data.
 * RU: Выполняет команду widget для языка, переданного в data. */
static void menu_action(GtkWidget *widget, gpointer data)
{
	InsightPlaygroundLanguage language = GPOINTER_TO_INT(data);
	PlaygroundView *view = language == INSIGHT_PLAYGROUND_SWIFT ? &swift_playground : &script_playground;
	const PlaygroundMenu *menu = &playground_menus[language];
	PlaygroundAction action = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(widget), "insight-playground-action"));
	if (action == PLAYGROUND_NEW)
	{
		GeanyFiletype *filetype = filetypes_lookup_by_name(menu->filetype);
		if (filetype)
		{
			document_new_file(NULL, filetype, menu->sample);
			reveal_page(view);
			update_buttons(view);
		}
		return;
	}
	GeanyDocument *doc = document_get_current();
	if (playground_language(doc) != language)
	{
		const gchar *keys[] = {
			[INSIGHT_PLAYGROUND_SWIFT] = "Open a Swift buffer to run Playground",
			[INSIGHT_PLAYGROUND_LUA] = "Open a Lua buffer to run Playground",
			[INSIGHT_PLAYGROUND_PYTHON] = "Open a Python buffer to run Playground",
		};
		ui_set_statusbar(FALSE, "%s", insight_tr(keys[language]));
		return;
	}
	run_buffer(view, doc, action);
}

/* EN: Append the Playground commands for language to the specified GTK menu.
 * RU: Добавляет команды Playground языка language в указанное меню GTK menu. */
void insight_playground_menu(GtkWidget *menu, InsightPlaygroundLanguage language)
{
	const PlaygroundMenu *items = &playground_menus[language];
	for (guint i = 0; i < G_N_ELEMENTS(items->labels) && items->labels[i]; i++)
	{
		GtkWidget *item = gtk_menu_item_new();
		gtk_widget_set_name(item, items->names[i]);
		insight_i18n_key(G_OBJECT(item), "label", items->labels[i]);
		g_object_set_data(G_OBJECT(item), "insight-playground-action", GUINT_TO_POINTER(i));
		g_signal_connect(item, "activate", G_CALLBACK(menu_action), GINT_TO_POINTER(language));
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
		gtk_widget_show(item);
	}
}
