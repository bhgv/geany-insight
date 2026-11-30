/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Builds the native editor window for Java runs, compilation and debugging.
 * RU: Создаёт окно редактора для запуска, компиляции и отладки Java. */

/* EN: Attach a button with name and label to row for view.
 * RU: Добавляет в row кнопку view с именем name и подписью label. */
static GtkWidget *java_button(JavaView *view, GtkWidget *row, const gchar *name, const gchar *label)
{
	GtkWidget *button = gtk_button_new();
	gtk_widget_set_name(button, name);
	insight_i18n_key(G_OBJECT(button), "label", label);
	gtk_box_pack_start(GTK_BOX(row), button, FALSE, FALSE, 0);
	g_signal_connect(button, "clicked", G_CALLBACK(java_clicked), view);
	return button;
}

/* EN: Add a read-only text pane to box. name identifies it, label and height are optional.
 * RU: Добавляет область чтения в box с именем name, необязательными подписью label и высотой height. */
static GtkTextView *java_text_view(GtkWidget *box, const gchar *name, const gchar *label, gint height)
{
	if (label)
	{
		GtkWidget *heading = gtk_label_new(NULL);
		insight_i18n_key(G_OBJECT(heading), "label", label);
		gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
		gtk_box_pack_start(GTK_BOX(box), heading, FALSE, FALSE, 0);
	}
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *view = gtk_text_view_new();
	gtk_widget_set_name(view, name);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
	if (height > 0)
		gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), height);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	return GTK_TEXT_VIEW(view);
}

/* EN: Construct the session window for action with runtime, source and debugger controls.
 * RU: Создаёт окно action с управлением запуском, исходником и отладкой. */
static JavaView *java_window(JavaAction action)
{
	JavaView *view = g_new0(JavaView, 1);
	view->action = action;
	view->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(view->window, "insight-java-window");
	gtk_window_set_transient_for(GTK_WINDOW(view->window), GTK_WINDOW(main_widgets.window));
	gtk_window_set_destroy_with_parent(GTK_WINDOW(view->window), TRUE);
	gtk_window_set_default_size(GTK_WINDOW(view->window), 730, 455);
	insight_i18n_key(G_OBJECT(view->window), "title", action == JAVA_DEBUG ? "Java Debugger" : "Java");
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	gtk_container_add(GTK_CONTAINER(view->window), box);
	GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(box), buttons, FALSE, FALSE, 0);
	static const gchar *const commands[] = {"into", "over", "out", "continue"};
	static const gchar *const labels[] = {"Step Into", "Step Over", "Step Out", "Continue"};
	for (guint i = 0; i < G_N_ELEMENTS(commands); i++)
	{
		gchar *name = g_strconcat("insight-java-", commands[i], NULL);
		view->control[i] = java_button(view, buttons, name, labels[i]);
		g_object_set_data(G_OBJECT(view->control[i]), "insight-java-step", (gpointer)commands[i]);
		g_free(name);
	}
	view->stop = java_button(view, buttons, "insight-java-stop", "Stop");
	view->source = java_button(view, buttons, "insight-java-source", "Go to Source");
	view->status = GTK_LABEL(gtk_label_new(NULL));
	gtk_widget_set_name(GTK_WIDGET(view->status), "insight-java-status");
	gtk_label_set_xalign(view->status, 0);
	gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(view->status), FALSE, FALSE, 0);
	view->output = java_text_view(box, "insight-java-output", NULL, 0);
	if (action == JAVA_DEBUG)
	{
		GtkWidget *state = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
		GtkWidget *stack = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
		GtkWidget *locals = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
		gtk_paned_pack1(GTK_PANED(state), stack, TRUE, FALSE);
		gtk_paned_pack2(GTK_PANED(state), locals, TRUE, FALSE);
		gtk_box_pack_start(GTK_BOX(box), state, FALSE, TRUE, 0);
		view->stack = java_text_view(stack, "insight-java-stack", "Stack", 92);
		view->locals = java_text_view(locals, "insight-java-locals", "Locals", 92);
	}
	GtkWidget *input = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(box), input, FALSE, FALSE, 0);
	view->input = GTK_ENTRY(gtk_entry_new());
	gtk_widget_set_name(GTK_WIDGET(view->input), "insight-java-input");
	gtk_entry_set_max_length(view->input, 4095);
	insight_i18n_key(G_OBJECT(view->input), "placeholder-text", "Script input");
	gtk_box_pack_start(GTK_BOX(input), GTK_WIDGET(view->input), TRUE, TRUE, 0);
	g_signal_connect(view->input, "activate", G_CALLBACK(java_clicked), view);
	view->send = java_button(view, input, "insight-java-send", "Send");
	view->eof = java_button(view, input, "insight-java-eof", "Send EOF");
	g_signal_connect(view->window, "destroy", G_CALLBACK(java_destroyed), view);
	g_signal_connect(geany_object, "editor-notify", G_CALLBACK(java_editor_notice), view);
	g_signal_connect(geany_object, "document-close", G_CALLBACK(java_source_changed), view);
	g_signal_connect(geany_object, "document-reload", G_CALLBACK(java_source_changed), view);
	gtk_widget_show_all(view->window);
	if (action != JAVA_DEBUG)
		for (guint i = 0; i < G_N_ELEMENTS(view->control); i++)
			gtk_widget_hide(view->control[i]);
	if (action == JAVA_CHECK)
		gtk_widget_hide(input);
	return view;
}
