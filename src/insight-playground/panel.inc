/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Builds native Playground tabs and binds their controls and editor signals.
 * RU: Создаёт штатные вкладки Playground и подключает команды и сигналы редактора. */

/* EN: Give widget a stable name using view's tab type and the supplied suffix.
 * RU: Задаёт widget стабильное имя по типу вкладки view и суффиксу suffix. */
static void panel_widget_name(PlaygroundView *view, GtkWidget *widget, const gchar *suffix)
{
	const gchar *prefix = view->swift ? "insight-swift-playground" : "insight-script-playground";
	gchar *name = g_strconcat(prefix, suffix, NULL);
	gtk_widget_set_name(widget, name);
	g_free(name);
}

/* EN: Create a control for view with suffix and localized label. toggle
 * requests a checkbox, which starts enabled.
 * RU: Создаёт элемент view с суффиксом suffix и переводимой подписью label.
 * toggle выбирает изначально включённый флажок. */
static GtkWidget *panel_control(PlaygroundView *view, const gchar *suffix, const gchar *label, gboolean toggle)
{
	GtkWidget *widget = toggle ? gtk_check_button_new() : gtk_button_new();
	panel_widget_name(view, widget, suffix);
	insight_i18n_key(G_OBJECT(widget), "label", label);
	if (toggle)
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(widget), TRUE);
	return widget;
}

/* EN: Start the cell action attached to item in the panel from data.
 * RU: Запускает команду ячейки item в панели из data. */
static void cell_action(GtkMenuItem *item, gpointer data)
{
	PlaygroundAction action = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "insight-playground-action"));
	run_buffer(data, document_get_current(), action);
}

/* EN: Create view's cell menu with execution and navigation commands.
 * RU: Создаёт меню ячеек view с командами выполнения и перехода. */
static GtkWidget *panel_cell_menu(PlaygroundView *view)
{
	GtkWidget *button = gtk_menu_button_new();
	GtkWidget *menu = gtk_menu_new();
	panel_widget_name(view, button, "-cell");
	insight_i18n_key(G_OBJECT(button), "label", "Cell");
	static const struct
	{
		const gchar *name;
		const gchar *label;
		PlaygroundAction action;
	} commands[] = {
		{"-run-cell", "Run Cell", PLAYGROUND_CELL},
		{"-run-cell-advance", "Run Cell and Advance", PLAYGROUND_CELL_ADVANCE},
		{"-run-through-cell", "Run Through Cell", PLAYGROUND_THROUGH_CELL},
		{"-pick-cell", "Go to Cell…", PLAYGROUND_PICK_CELL},
	};
	for (guint i = 0; i < G_N_ELEMENTS(commands); i++)
	{
		GtkWidget *item = gtk_menu_item_new();
		panel_widget_name(view, item, commands[i].name);
		insight_i18n_key(G_OBJECT(item), "label", commands[i].label);
		g_object_set_data(G_OBJECT(item), "insight-playground-action", GINT_TO_POINTER(commands[i].action));
		g_signal_connect(item, "activate", G_CALLBACK(cell_action), view);
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
	}
	gtk_widget_show_all(menu);
	gtk_menu_button_set_popup(GTK_MENU_BUTTON(button), menu);
	return button;
}

/* EN: Build view's header controls and return their container widget.
 * RU: Создаёт команды заголовка view и возвращает их контейнер. */
static GtkWidget *panel_controls(PlaygroundView *view)
{
	GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	view->run_button = panel_control(view, "-run", "Run", FALSE);
	view->cursor_button = panel_control(view, "-cursor-button", "Run to Cursor", FALSE);
	view->stop_button = panel_control(view, "-stop", "Stop", FALSE);
	view->inline_values = panel_control(view, "-inline-values", "Inline values", TRUE);
	view->clear_values = panel_control(view, "-clear-values", "Clear values", FALSE);
	gtk_box_pack_start(GTK_BOX(row), view->run_button, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), view->cursor_button, FALSE, FALSE, 0);
	if (!view->swift)
	{
		view->selection_button = panel_control(view, "-run-selection", "Run Selection", FALSE);
		gtk_box_pack_start(GTK_BOX(row), view->selection_button, FALSE, FALSE, 0);
		view->cell_button = panel_cell_menu(view);
		gtk_box_pack_start(GTK_BOX(row), view->cell_button, FALSE, FALSE, 0);
	}
	gtk_box_pack_start(GTK_BOX(row), view->stop_button, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), view->inline_values, FALSE, FALSE, 0);
	if (!view->swift)
	{
		view->expressions = panel_control(view, "-expressions", "Expressions", TRUE);
		insight_i18n_key(G_OBJECT(view->expressions), "tooltip-text", "Show Python expression results beside the code");
		gtk_widget_set_no_show_all(view->expressions, TRUE);
		gtk_box_pack_start(GTK_BOX(row), view->expressions, FALSE, FALSE, 0);
	}
	gtk_box_pack_start(GTK_BOX(row), view->clear_values, FALSE, FALSE, 0);

	view->source = GTK_LABEL(gtk_label_new(NULL));
	view->status = GTK_LABEL(gtk_label_new(NULL));
	panel_widget_name(view, GTK_WIDGET(view->source), "-source");
	panel_widget_name(view, GTK_WIDGET(view->status), "-status");
	set_status(view, "Ready to run Swift", "Ready to run a script");
	gtk_label_set_xalign(view->source, 0);
	gtk_label_set_ellipsize(view->source, PANGO_ELLIPSIZE_START);
	gtk_label_set_ellipsize(view->status, PANGO_ELLIPSIZE_END);
	gtk_box_pack_start(GTK_BOX(row), GTK_WIDGET(view->source), TRUE, TRUE, 0);
	GtkWidget *help = insight_panel_help_button(view->swift ? "swift-playground.md" : "script-playground.md");
	gtk_box_pack_end(GTK_BOX(row), help, FALSE, FALSE, 0);
	gtk_box_pack_end(GTK_BOX(row), GTK_WIDGET(view->status), FALSE, FALSE, 0);
	return row;
}

/* EN: Construct view's scrollable, read-only output and its follow mark.
 * RU: Создаёт прокручиваемый вывод view только для чтения и метку прокрутки. */
static GtkWidget *panel_output(PlaygroundView *view)
{
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *output = gtk_text_view_new();
	view->output = GTK_TEXT_VIEW(output);
	view->scroll = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll));
	panel_widget_name(view, output, "-output");
	gtk_text_view_set_monospace(view->output, TRUE);
	gtk_text_view_set_editable(view->output, FALSE);
	gtk_text_view_set_cursor_visible(view->output, FALSE);
	gtk_text_view_set_wrap_mode(view->output, GTK_WRAP_WORD_CHAR);
	gtk_text_view_set_left_margin(view->output, 6);
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view->output);
	GtkTextIter end;
	gtk_text_buffer_get_end_iter(buffer, &end);
	view->end = gtk_text_buffer_create_mark(buffer, NULL, &end, FALSE);
	gtk_container_add(GTK_CONTAINER(scroll), output);
	return scroll;
}

/* EN: Build the stdin and error controls for view. Return their container.
 * RU: Создаёт элементы stdin и перехода к ошибке для view. Возвращает контейнер. */
static GtkWidget *panel_interaction(PlaygroundView *view)
{
	GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	view->stdin_entry = gtk_entry_new();
	panel_widget_name(view, view->stdin_entry, "-stdin");
	gtk_entry_set_width_chars(GTK_ENTRY(view->stdin_entry), 12);
	gtk_entry_set_max_length(GTK_ENTRY(view->stdin_entry), 4095);
	insight_i18n_key(G_OBJECT(view->stdin_entry), "placeholder-text", "Script input");
	view->send_input = panel_control(view, "-send", "Send", FALSE);
	view->send_eof = panel_control(view, "-eof", "Send EOF", FALSE);
	view->goto_error = panel_control(view, "-goto-error", "Go to Error", FALSE);
	insight_i18n_key(G_OBJECT(view->send_eof), "tooltip-text", "Close the script's standard input");
	gtk_box_pack_start(GTK_BOX(row), view->stdin_entry, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(row), view->send_input, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), view->send_eof, FALSE, FALSE, 0);
	gtk_box_pack_end(GTK_BOX(row), view->goto_error, FALSE, FALSE, 0);
	g_signal_connect(view->stdin_entry, "activate", G_CALLBACK(send_clicked), view);
	g_signal_connect(view->send_input, "clicked", G_CALLBACK(send_clicked), view);
	g_signal_connect(view->send_eof, "clicked", G_CALLBACK(eof_clicked), view);
	g_signal_connect(view->goto_error, "clicked", G_CALLBACK(goto_error_clicked), view);
	return row;
}

/* EN: Create view's message page and subscribe to its controls and editor events.
 * RU: Создаёт вкладку сообщений view и подключает элементы управления и события редактора. */
static void create_page(PlaygroundView *view)
{
	view->page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	panel_widget_name(view, view->page, "");
	g_object_set_data(G_OBJECT(view->page), "insight-message-keep-active", GINT_TO_POINTER(1));
	gtk_container_set_border_width(GTK_CONTAINER(view->page), 4);
	gtk_box_pack_start(GTK_BOX(view->page), panel_controls(view), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(view->page), panel_output(view), TRUE, TRUE, 0);
	if (!view->swift)
	{
		gtk_box_pack_start(GTK_BOX(view->page), panel_interaction(view), FALSE, FALSE, 0);
		g_signal_connect(view->selection_button, "clicked", G_CALLBACK(run_clicked), view);
	}
	GtkWidget *tab = gtk_label_new(NULL);
	insight_i18n_key(G_OBJECT(tab), "label", view->swift ? "Swift Playground" : "Script Playground");
	gtk_notebook_append_page(GTK_NOTEBOOK(main_widgets.message_window_notebook), view->page, tab);
	g_signal_connect(view->run_button, "clicked", G_CALLBACK(run_clicked), view);
	g_signal_connect(view->cursor_button, "clicked", G_CALLBACK(run_clicked), view);
	g_signal_connect(view->stop_button, "clicked", G_CALLBACK(stop_clicked), view);
	g_signal_connect(view->inline_values, "toggled", G_CALLBACK(inline_toggled), view);
	g_signal_connect(view->clear_values, "clicked", G_CALLBACK(clear_values_clicked), view);
	g_signal_connect(view->page, "destroy", G_CALLBACK(page_destroyed), view);
	view->handlers[0] = g_signal_connect_after(geany_object, "document-activate",
		G_CALLBACK(document_activated), view);
	view->handlers[1] = g_signal_connect_after(geany_object, "document-filetype-set",
		G_CALLBACK(filetype_changed), view);
	view->handlers[2] = g_signal_connect(geany_object, "editor-notify", G_CALLBACK(editor_notice), view);
	view->handlers[3] = g_signal_connect(geany_object, "document-close", G_CALLBACK(snapshot_document_changed), view);
	view->handlers[4] = g_signal_connect(geany_object, "document-reload", G_CALLBACK(snapshot_document_changed), view);
	gtk_widget_show(tab);
	gtk_widget_show_all(view->page);
	update_buttons(view);
}

/* EN: Lazily create view's page and reveal it in the message notebook.
 * RU: При необходимости создаёт вкладку view и показывает её в панели сообщений. */
static void reveal_page(PlaygroundView *view)
{
	if (!view->page)
		create_page(view);
	GtkNotebook *notebook = GTK_NOTEBOOK(main_widgets.message_window_notebook);
	msgwin_switch_tab(gtk_notebook_page_num(notebook, view->page), TRUE);
}
