/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Connects contextual help controls to localized documents and their viewer.
 * RU: Связывает контекстные подсказки с переведёнными документами и их просмотром. */
GtkWidget *insight_panel_help_button(const gchar *topic) {
 GtkWidget *button=gtk_button_new(); gtk_widget_set_name(button,"insight-panel-help"); gtk_button_set_image(GTK_BUTTON(button),insight_command_icon("panel-help")); gtk_button_set_relief(GTK_BUTTON(button),GTK_RELIEF_NONE); gtk_widget_set_tooltip_text(button,"Help for this panel — controls and tutorial"); gtk_widget_set_size_request(button,22,22); g_object_set_data_full(G_OBJECT(button),"insight-help-topic",g_strdup(topic),g_free); g_signal_connect(button,"clicked",G_CALLBACK(insight_help_show),g_object_get_data(G_OBJECT(button),"insight-help-topic")); return button;
}
void insight_panel_help_attach(GtkWidget *panel,const gchar *topic) {
 if(!GTK_IS_BOX(panel) || g_object_get_data(G_OBJECT(panel),"insight-panel-help-attached")) return;
 GtkWidget *header=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0),*button=insight_panel_help_button(topic); gtk_widget_set_name(header,"insight-panel-help-header"); gtk_box_pack_end(GTK_BOX(header),button,FALSE,FALSE,0); gtk_box_pack_start(GTK_BOX(panel),header,FALSE,FALSE,0); gtk_box_reorder_child(GTK_BOX(panel),header,0); g_object_set_data_full(G_OBJECT(panel),"insight-help-topic",g_strdup(topic),g_free); g_object_set_data(G_OBJECT(panel),"insight-panel-help-attached",GINT_TO_POINTER(1)); gtk_widget_show_all(header);
}
static const gchar *native_panel_topic(GtkNotebook *book,GtkWidget *page) {
 const gchar *explicit_topic=g_object_get_data(G_OBJECT(page),"insight-help-topic"); if(explicit_topic) return explicit_topic;
 const gchar *fallback=g_object_get_data(G_OBJECT(book),"insight-panel-help-default"); if(!g_strcmp0(fallback,"panel-editor.md")) return fallback;
 const gchar *label=gtk_notebook_get_tab_label_text(book,page); label=label ? insight_i18n_english(label) : "";
 if(!strcmp(label,"Symbols")) return "panel-native-symbols.md";
 if(!strcmp(label,"Documents")) return "panel-documents.md";
 if(!strcmp(label,"Status")) return "panel-status.md";
 if(!strcmp(label,"Compiler")) return "panel-compiler.md";
 if(!strcmp(label,"Messages")) return "panel-messages.md";
 if(!strcmp(label,"Scribble")) return "panel-scratchpad.md";
 if(!strcmp(label,"Terminal")) return "panel-terminal.md";
 return g_object_get_data(G_OBJECT(book),"insight-panel-help-default");
}
static void notebook_help_click(GtkWidget *widget,gpointer data) {
 (void)widget; GtkNotebook *book=GTK_NOTEBOOK(data); GtkWidget *page=gtk_notebook_get_nth_page(book,gtk_notebook_get_current_page(book)); if(page) insight_help_show(NULL,(gpointer)native_panel_topic(book,page));
}
static void notebook_help_page(GtkNotebook *book,GtkWidget *page,guint number,gpointer data) { (void)book; (void)number; gtk_widget_set_visible(data,!g_object_get_data(G_OBJECT(page),"insight-panel-help-attached")); }
void insight_panel_help_notebook(GtkNotebook *book,const gchar *fallback) {
 if(g_object_get_data(G_OBJECT(book),"insight-panel-help-default")) return;
 g_object_set_data_full(G_OBJECT(book),"insight-panel-help-default",g_strdup(fallback),g_free); GtkWidget *button=gtk_button_new(); gtk_widget_set_name(button,"insight-notebook-help"); gtk_button_set_image(GTK_BUTTON(button),insight_command_icon("panel-help")); gtk_button_set_relief(GTK_BUTTON(button),GTK_RELIEF_NONE); gtk_widget_set_tooltip_text(button,"Help for this panel — controls and tutorial"); gtk_widget_set_no_show_all(button,TRUE); gtk_widget_show(gtk_button_get_image(GTK_BUTTON(button))); GtkWidget *existing=gtk_notebook_get_action_widget(book,GTK_PACK_END);if(existing) {g_object_ref(existing);gtk_notebook_set_action_widget(book,NULL,GTK_PACK_END);GtkWidget *actions=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);gtk_box_pack_start(GTK_BOX(actions),existing,FALSE,FALSE,0);g_object_unref(existing);gtk_box_pack_start(GTK_BOX(actions),button,FALSE,FALSE,0);gtk_notebook_set_action_widget(book,actions,GTK_PACK_END);gtk_widget_show(actions);}else gtk_notebook_set_action_widget(book,button,GTK_PACK_END); g_signal_connect_object(button,"clicked",G_CALLBACK(notebook_help_click),book,0); g_signal_connect_object(book,"switch-page",G_CALLBACK(notebook_help_page),button,0); GtkWidget *page=gtk_notebook_get_nth_page(book,gtk_notebook_get_current_page(book)); if(page) notebook_help_page(book,page,0,button);
}
/* EN: Open the translated topic from widget and keep help accessible from a modal setup dialog.
 * RU: Открывает переведённую тему topic из widget, в том числе из модального мастера. */
void insight_help_show(GtkWidget *widget, gpointer topic)
{
 const gchar *name = topic ? topic : "guide.md";
 gchar *path = g_build_filename(app->datadir, "insight", "docs", insight_i18n_language(), name, NULL);
 if (!g_file_test(path, G_FILE_TEST_IS_REGULAR))
 {
  g_free(path);
  path = g_build_filename(app->datadir, "insight", "docs", name, NULL);
 }
 GtkWidget *parent = widget ? gtk_widget_get_toplevel(widget) : NULL;
 Help *h = ensure_help();
 if (parent != h->window)
 {
  if (!GTK_IS_WINDOW(parent) || !gtk_window_get_modal(GTK_WINDOW(parent)))
   parent = main_widgets.window;
  gtk_window_set_transient_for(GTK_WINDOW(h->window), GTK_WINDOW(parent));
 }
 load_document(h, path, TRUE);
 gtk_window_present(GTK_WINDOW(h->window));
 g_free(path);
}
