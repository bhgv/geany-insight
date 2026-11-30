/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Builds the native window used for shell execution, checks and debugging.
 * RU: Создаёт окно для выполнения, проверки и отладки скриптов оболочки. */

/* EN: Add a button named name with translated label in box for view.
 * RU: Добавляет в box кнопку view с именем name и переводимой подписью label. */
static GtkWidget *shell_button(ShellView *view, GtkWidget *box, const gchar *name, const gchar *label)
{
	GtkWidget *button = gtk_button_new();
	gtk_widget_set_name(button, name);
	insight_i18n_key(G_OBJECT(button), "label", label);
	gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
	g_signal_connect(button, "clicked", G_CALLBACK(shell_control), view);
	return button;
}

/* EN: Create the window and controls for ash (or Bash) and the requested action.
 * RU: Создаёт окно и команды для ash (или Bash) согласно action. */
static ShellView *shell_window(gboolean ash, ShellAction action)
{
	ShellView *view = g_new0(ShellView, 1);
	view->action = action;
	view->ash = ash;
	view->ranges = g_array_new(FALSE, FALSE, sizeof(ShellRange));
	view->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(view->window, "insight-shell-window");
	gtk_window_set_transient_for(GTK_WINDOW(view->window), GTK_WINDOW(main_widgets.window));
	gtk_window_set_destroy_with_parent(GTK_WINDOW(view->window), TRUE);
	gtk_window_set_default_size(GTK_WINDOW(view->window), 690, 380);
	insight_i18n_key(G_OBJECT(view->window), "title", ash ? "ash Script" : "Bash Script");
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	gtk_container_add(GTK_CONTAINER(view->window), box);
	GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(box), actions, FALSE, FALSE, 0);
	view->step = shell_button(view, actions, "insight-shell-step", "Step");
	view->resume = shell_button(view, actions, "insight-shell-continue", "Continue");
	view->until = shell_button(view, actions, "insight-shell-until", "Run to Cursor");
	view->stop = shell_button(view, actions, "insight-shell-stop", "Stop");
	view->restart = shell_button(view, actions, "insight-shell-restart", "Restart");
	view->source = shell_button(view, actions, "insight-shell-source", "Go to Source");
	view->status = GTK_LABEL(gtk_label_new(NULL));
	gtk_widget_set_name(GTK_WIDGET(view->status), "insight-shell-status");
	gtk_label_set_xalign(view->status, 0);
	gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(view->status), FALSE, FALSE, 0);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	view->output = GTK_TEXT_VIEW(gtk_text_view_new());
	gtk_widget_set_name(GTK_WIDGET(view->output), "insight-shell-output");
	gtk_text_view_set_editable(view->output, FALSE);
	gtk_text_view_set_monospace(view->output, TRUE);
	gtk_container_add(GTK_CONTAINER(scroll), GTK_WIDGET(view->output));
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GtkWidget *variables = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_box_pack_start(GTK_BOX(box), variables, FALSE, FALSE, 0);
	GtkWidget *variable_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(variables), variable_actions, FALSE, FALSE, 0);
	view->variable_name = GTK_ENTRY(gtk_entry_new());
	gtk_entry_set_max_length(view->variable_name, 128);
	gtk_widget_set_name(GTK_WIDGET(view->variable_name), "insight-shell-variable-name");
	insight_i18n_key(G_OBJECT(view->variable_name), "placeholder-text", "Variable name");
	gtk_box_pack_start(GTK_BOX(variable_actions), GTK_WIDGET(view->variable_name), TRUE, TRUE, 0);
	g_signal_connect(view->variable_name, "activate", G_CALLBACK(shell_control), view);
	view->inspect = shell_button(view, variable_actions, "insight-shell-inspect", "Inspect Variable");
	GtkWidget *variable_scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(variable_scroll), 58);
	GtkWidget *variable_value = gtk_text_view_new();
	gtk_widget_set_name(variable_value, "insight-shell-variable-value");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(variable_value), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(variable_value), TRUE);
	view->variable_value = gtk_text_view_get_buffer(GTK_TEXT_VIEW(variable_value));
	gtk_container_add(GTK_CONTAINER(variable_scroll), variable_value);
	gtk_box_pack_start(GTK_BOX(variables), variable_scroll, FALSE, FALSE, 0);
	GtkWidget *input = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(box), input, FALSE, FALSE, 0);
	view->stdin_entry = GTK_ENTRY(gtk_entry_new());
	gtk_widget_set_name(GTK_WIDGET(view->stdin_entry), "insight-shell-input");
	gtk_entry_set_max_length(view->stdin_entry, 4095);
	insight_i18n_key(G_OBJECT(view->stdin_entry), "placeholder-text", "Script input");
	gtk_box_pack_start(GTK_BOX(input), GTK_WIDGET(view->stdin_entry), TRUE, TRUE, 0);
	g_signal_connect(view->stdin_entry, "activate", G_CALLBACK(shell_control), view);
	view->send = shell_button(view, input, "insight-shell-send", "Send");
	view->eof = shell_button(view, input, "insight-shell-eof", "Send EOF");
	g_signal_connect(view->window, "destroy", G_CALLBACK(shell_destroyed), view);
	g_signal_connect(geany_object, "editor-notify", G_CALLBACK(shell_editor_notice), view);
	g_signal_connect(geany_object, "document-close", G_CALLBACK(shell_source_closed), view);
	g_signal_connect(geany_object, "document-reload", G_CALLBACK(shell_source_changed), view);
	gtk_widget_show_all(view->window);
	if (action != SHELL_STEP)
	{
		gtk_widget_hide(view->step);
		gtk_widget_hide(view->resume);
		gtk_widget_hide(view->until);
		gtk_widget_hide(variables);
	}
	if (action == SHELL_RUN)
		gtk_widget_hide(view->source);
	if (action == SHELL_CHECK)
		gtk_widget_hide(input);
	return view;
}
