/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Connects discovery and testing to the shared AI Connections window.
 * RU: Подключает выбор моделей и проверку к общему окну подключений ИИ. */

/* EN: Build the button that opens the shared connection wizard.
 * RU: Создаёт кнопку открытия общего мастера подключения. */
static GtkWidget *wizard_button(void)
{
 GtkWidget *button = gtk_button_new_with_label(insight_tr("Connection Wizard…"));
 g_signal_connect(button, "clicked", G_CALLBACK(connection_wizard), NULL);
 return button;
}

/* EN: Activate the selected saved profile. button and data are unused.
 * RU: Активирует выбранный профиль. Параметры button и data не используются. */
static void manager_activate_profile(G_GNUC_UNUSED GtkButton *button, G_GNUC_UNUSED gpointer data)
{
 gint id = selected();
 if (id < 0 || (guint)id >= profiles->len)
 {
  gtk_label_set_text(GTK_LABEL(notice), insight_tr("Select a saved profile first."));
  return;
 }
 active = id;
 save();
 broadcast();
 gtk_label_set_text(GTK_LABEL(notice), insight_tr("Profile selected for all AI assistants."));
}

/* EN: Test or list models from the manager fields according to data. button is unused.
 * RU: Проверяет подключение или загружает модели по действию data. button не используется. */
static void manager_probe(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
 InsightAiOperation operation = GPOINTER_TO_INT(data);
 gboolean listing = operation == INSIGHT_AI_LIST_MODELS;
 InsightAiProvider provider = insight_ai_profiles_provider(preset);
 if (listing && !home_provider(provider))
 {
  gtk_label_set_text(GTK_LABEL(notice), insight_tr("Choose a home provider to list its models."));
  return;
 }
 Profile *p = profile_from_entries(fields, provider, FALSE, !listing);
 if (!p)
 {
  gtk_label_set_text(GTK_LABEL(notice), insight_tr(listing ?
   "Enter the server URL and Python executable before listing models." :
   "Enter a complete API endpoint, model ID and Python executable before testing."));
  return;
 }
 GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr(listing ? "List models" : "Test connection"),
  GTK_WINDOW(manager), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
  insight_tr("Cancel"), GTK_RESPONSE_CLOSE, NULL);
 gtk_widget_set_name(dialog, "insight-ai-profile-probe");
 g_object_ref_sink(dialog);
 g_signal_connect(dialog, "destroy", G_CALLBACK(wizard_destroyed), NULL);
 GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
 gtk_container_set_border_width(GTK_CONTAINER(box), 12);
 gtk_box_set_spacing(GTK_BOX(box), 8);
 GtkWidget *status = wizard_label(box, insight_tr(listing ? "Loading models…" : "Testing the connection…"));
 gtk_widget_set_name(status, "insight-ai-profile-probe-status");
 g_object_set_data(G_OBJECT(dialog), "insight-wizard-status", status);
 if (listing)
  g_object_set_data(G_OBJECT(dialog), "insight-wizard-models", model_choices(box, fields[2]));

 GCancellable *cancel = g_cancellable_new();
 run_probe(dialog, p, operation, cancel);
 gtk_widget_show_all(dialog);
 gtk_dialog_run(GTK_DIALOG(dialog));
 g_object_set_data(G_OBJECT(dialog), "insight-wizard-status", NULL);
 g_cancellable_cancel(cancel);
 g_object_unref(cancel);
 gtk_widget_destroy(dialog);
 g_object_unref(dialog);
}

/* EN: Append a button to bar with text, widget id, handler and signal data.
 * RU: Добавляет в bar кнопку с text, идентификатором id, обработчиком handler и данными data. */
static void manager_button(GtkWidget *bar, const gchar *text, const gchar *id, GCallback handler, gpointer data)
{
 GtkWidget *button = gtk_button_new_with_label(insight_tr(text));
 gchar *name = g_strconcat("insight-ai-profile-", id, NULL);
 gtk_widget_set_name(button, name);
 g_free(name);
 g_signal_connect(button, "clicked", handler, data);
 gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
}

/* EN: Open shared profiles under the invoking widget's window. data is unused.
 * RU: Открывает общие профили над окном вызывающего widget. data не используется. */
void insight_ai_profiles_show(GtkWidget *widget, G_GNUC_UNUSED gpointer data)
{
 init();
 GtkWidget *parent = widget && GTK_IS_BUTTON(widget) ? gtk_widget_get_toplevel(widget) : NULL;
 if (!GTK_IS_WINDOW(parent))
  parent = main_widgets.window;
 if (manager)
 {
  gtk_window_set_transient_for(GTK_WINDOW(manager), GTK_WINDOW(parent));
  gtk_window_set_modal(GTK_WINDOW(manager), gtk_window_get_modal(GTK_WINDOW(parent)));
  gtk_window_present(GTK_WINDOW(manager));
  return;
 }

 manager = gtk_window_new(GTK_WINDOW_TOPLEVEL);
 gtk_window_set_title(GTK_WINDOW(manager), insight_tr("AI Connections"));
 gtk_widget_set_name(manager, "insight-ai-profiles-window");
 gtk_window_set_transient_for(GTK_WINDOW(manager), GTK_WINDOW(parent));
 gtk_window_set_modal(GTK_WINDOW(manager), gtk_window_get_modal(GTK_WINDOW(parent)));
 gtk_window_set_destroy_with_parent(GTK_WINDOW(manager), TRUE);
 gtk_window_set_default_size(GTK_WINDOW(manager), 760, 540);
 GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
 gtk_container_set_border_width(GTK_CONTAINER(box), 8);
 gtk_container_add(GTK_CONTAINER(manager), box);

 store = gtk_list_store_new(5, G_TYPE_INT, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
 tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
 gtk_widget_set_name(tree, "insight-ai-profiles-list");
 const gchar *titles[] = { "Name", "Compare", "Model", "Active profile" };
 for (guint i = 0; i < G_N_ELEMENTS(titles); i++)
  gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr(titles[i]),
   gtk_cell_renderer_text_new(), "text", i + 1, NULL);
 GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
 gtk_container_add(GTK_CONTAINER(scroll), tree);
 gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
 g_object_set_data(G_OBJECT(manager), "insight-ai-manager-mode", wizard_label(box, ""));

 preset = gtk_combo_box_text_new();
 gtk_widget_set_name(preset, "insight-ai-profile-preset");
 insight_ai_profiles_populate(preset);
 gtk_box_pack_start(GTK_BOX(box), preset, FALSE, FALSE, 0);
 for (guint i = 0; i < G_N_ELEMENTS(fields); i++)
 {
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  GtkWidget *label = gtk_label_new(insight_tr(field_labels[i]));
  gtk_label_set_xalign(GTK_LABEL(label), 0);
  gtk_widget_set_size_request(label, 180, -1);
  gtk_box_pack_start(GTK_BOX(row), label, FALSE, FALSE, 0);
  fields[i] = profile_entry(i, NULL);
  gtk_box_pack_start(GTK_BOX(row), fields[i], TRUE, TRUE, 0);
  if (i == 2)
   manager_button(row, "List models", "list-models", G_CALLBACK(manager_probe), GINT_TO_POINTER(INSIGHT_AI_LIST_MODELS));
  gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
 }
 checked = gtk_check_button_new_with_label(insight_tr("Include in parallel comparison (up to 4)"));
 gtk_widget_set_name(checked, "insight-ai-profile-checked");
 gtk_widget_set_tooltip_text(checked, insight_tr("Home profiles send requests to one server and are excluded from parallel comparison."));
 remember = gtk_check_button_new_with_label(insight_tr("Save API key in private config (not encrypted)"));
 gtk_widget_set_name(remember, "insight-ai-profile-remember");
 gtk_box_pack_start(GTK_BOX(box), checked, FALSE, FALSE, 0);
 gtk_box_pack_start(GTK_BOX(box), remember, FALSE, FALSE, 0);
 GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
 manager_button(bar, "Add profile", "add", G_CALLBACK(edit_profile), GINT_TO_POINTER(0));
 manager_button(bar, "Update profile", "update", G_CALLBACK(edit_profile), GINT_TO_POINTER(1));
 manager_button(bar, "Remove profile", "remove", G_CALLBACK(edit_profile), GINT_TO_POINTER(2));
 manager_button(bar, "Use selected profile", "activate", G_CALLBACK(manager_activate_profile), NULL);
 manager_button(bar, "Test connection", "test", G_CALLBACK(manager_probe), GINT_TO_POINTER(INSIGHT_AI_TEST_CONNECTION));
 gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
 GtkWidget *tools = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
 gtk_box_pack_start(GTK_BOX(tools), wizard_button(), FALSE, FALSE, 0);
 manager_button(tools, "Connect to home AI…", "home", G_CALLBACK(insight_ai_home_show), NULL);
 gtk_box_pack_start(GTK_BOX(tools), insight_panel_help_button("ai-connections.md"), FALSE, FALSE, 0);
 gtk_box_pack_start(GTK_BOX(box), tools, FALSE, FALSE, 0);
 notice = wizard_label(box, insight_tr("Connections are shared. Request history is stored separately per project and context; replies are not saved."));
 g_signal_connect(preset, "changed", G_CALLBACK(preset_changed), NULL);
 g_signal_connect(manager, "destroy", G_CALLBACK(manager_destroyed), NULL);
 g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), "changed", G_CALLBACK(selected_changed), NULL);
 refresh(active < profiles->len ? active : 0);
 insight_ai_ui_window(manager, "Minimize window", "Maximize / restore window", "Close window");
 gtk_widget_show_all(manager);
}
