/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Drives the production home AI settings against a local test server.
 * RU: Проверяет реальные настройки домашнего ИИ на локальном тестовом сервере. */

/* EN: Finish a settings probe after expected status text appears. Choose home-model when offered.
 * RU: Завершает проверку настроек, когда виден текст expected. Выбирает home-model при наличии. */
static gboolean finish_home_probe(gpointer expected)
{
 GtkWidget *dialog = top("insight-ai-profile-probe");
 if (!dialog)
  return G_SOURCE_CONTINUE;
 GtkWidget *status = named(dialog, "insight-ai-profile-probe-status");
 if (!strstr(gtk_label_get_text(GTK_LABEL(status)), expected))
  return G_SOURCE_CONTINUE;
 GtkWidget *choices = named(dialog, "insight-ai-discovered-models");
 if (choices && gtk_widget_get_visible(choices))
 {
  GtkComboBox *combo = GTK_COMBO_BOX(choices);
  GtkTreeModel *model = gtk_combo_box_get_model(combo);
  GtkTreeIter iter;
  gint index = 0;
  for (gboolean row = gtk_tree_model_get_iter_first(model, &iter); row;
       row = gtk_tree_model_iter_next(model, &iter), index++)
  {
   gchar *text;
   gtk_tree_model_get(model, &iter, 0, &text, -1);
   gboolean match = !g_strcmp0(text, "home-model");
   g_free(text);
   if (match)
   {
    gtk_combo_box_set_active(combo, index);
    break;
   }
  }
  GtkWidget *field = named(manager, "insight-ai-profile-model");
  g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(field)), ==, "home-model");
 }
 gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
 return G_SOURCE_REMOVE;
}

/* EN: Capture the visible connection settings to filename when requested by the caller.
 * RU: Сохраняет видимые настройки подключения в filename по запросу вызывающего кода. */
static void capture_home_settings(const gchar *filename)
{
 if (!filename || !*filename)
  return;
 GdkWindow *surface = gtk_widget_get_window(manager);
 GdkPixbuf *pixbuf = gdk_pixbuf_get_from_window(surface, 0, 0,
  gdk_window_get_width(surface), gdk_window_get_height(surface));
 g_assert_nonnull(pixbuf);
 GError *error = NULL;
 g_assert_true(gdk_pixbuf_save(pixbuf, filename, "jpeg", &error, "quality", "90", NULL));
 g_assert_no_error(error);
 g_object_unref(pixbuf);
}

/* EN: Exercise provider selection, auth, model discovery, capability output and live profile switching.
 * data is unused. Return G_SOURCE_REMOVE after the application has been asked to quit.
 * RU: Проверяет выбор провайдера, авторизацию, список моделей, возможности и смену профиля.
 * data не используется. Возвращает G_SOURCE_REMOVE после команды выхода. */
static gboolean home_settings_step(G_GNUC_UNUSED gpointer data)
{
 if (!phase)
 {
  source = document_get_current();
  if (!source)
   return G_SOURCE_CONTINUE;
  window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
  if (!named(window, "insight-ai-lookup-menu"))
   return G_SOURCE_CONTINUE;
  SEND(source->editor->sci, SCI_SETSEL, 0, 3);
  menu("insight-ai-lookup-menu");
  assistant = top("insight-ai-window");
  g_assert_nonnull(assistant);
  click(assistant, "insight-ai-connections");
  manager = top("insight-ai-profiles-window");
  g_assert_nonnull(manager);

  GtkWidget *provider = named(manager, "insight-ai-profile-preset");
  gtk_combo_box_set_active(GTK_COMBO_BOX(provider), INSIGHT_AI_STRATA);
  GtkWidget *address = named(manager, "insight-ai-profile-endpoint");
  g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(address)), ==, "http://127.0.0.1:8080");
  const gchar *path = strstr(endpoint, "/v1/chat/completions");
  g_assert_nonnull(path);
  gchar *base = g_strndup(endpoint, path - endpoint);
  gchar *protected_address = g_strconcat(base, "/protected", NULL);
  g_free(base);
  entry(manager, "insight-ai-profile-name", "Strata Home");
  entry(manager, "insight-ai-profile-endpoint", protected_address);
  entry(manager, "insight-ai-profile-model", "");
  g_free(protected_address);
  entry(manager, "insight-ai-profile-key", "bad-key");
  g_timeout_add(50, finish_home_probe, "Authentication or access denied");
  click(manager, "insight-ai-profile-list-models");

  entry(manager, "insight-ai-profile-key", "home-key");
  g_timeout_add(50, finish_home_probe, "Choose a discovered model");
  click(manager, "insight-ai-profile-list-models");
  g_timeout_add(50, finish_home_probe, "project JSON passed");
  click(manager, "insight-ai-profile-test");

  g_assert_false(gtk_widget_get_sensitive(named(manager, "insight-ai-profile-checked")));
  click(manager, "insight-ai-profile-add");
  click(manager, "insight-ai-profile-activate");
  GtkWidget *assistant_provider = named(assistant, "insight-ai-provider");
  g_assert_cmpint(gtk_combo_box_get_active(GTK_COMBO_BOX(assistant_provider)), ==, INSIGHT_AI_STRATA);
  GtkWidget *model = named(assistant, "insight-ai-model");
  g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(model)), ==, "home-model");
  click(manager, "insight-ai-profile-remove");
  g_assert_cmpint(gtk_combo_box_get_active(GTK_COMBO_BOX(assistant_provider)), ==, INSIGHT_AI_STRATA);


  gtk_combo_box_set_active(GTK_COMBO_BOX(provider), INSIGHT_AI_OLLAMA);
  entry(manager, "insight-ai-profile-name", "Ollama Home");
  entry(manager, "insight-ai-profile-endpoint", endpoint);
  entry(manager, "insight-ai-profile-model", "embedding");
  g_timeout_add(50, finish_home_probe, "does not support chat completions");
  click(manager, "insight-ai-profile-test");
  entry(manager, "insight-ai-profile-model", "home-model");
  click(manager, "insight-ai-profile-add");
  click(manager, "insight-ai-profile-activate");
  g_assert_cmpint(gtk_combo_box_get_active(GTK_COMBO_BOX(assistant_provider)), ==, INSIGHT_AI_OLLAMA);

  GtkWidget *saved = named(assistant, "insight-ai-shared-profile");
  gtk_combo_box_set_active(GTK_COMBO_BOX(saved), 1);
  g_assert_cmpint(gtk_combo_box_get_active(GTK_COMBO_BOX(assistant_provider)), ==, INSIGHT_AI_STRATA);
  GtkWidget *key = named(assistant, "insight-ai-key");
  g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(key)), ==, "home-key");
  gchar *stored = NULL;
  g_assert_true(g_file_get_contents(config, &stored, NULL, NULL));
  g_assert_null(strstr(stored, "home-key"));
  g_free(stored);
  phase++;
  return G_SOURCE_CONTINUE;
 }
 capture_home_settings(g_getenv("INSIGHT_AI_HOME_CAPTURE"));
 g_subprocess_force_exit(server);
 g_subprocess_wait(server, NULL, NULL);
 g_object_unref(server);
 g_print("Home AI GUI: authenticated discovery, manual model ID, capabilities and live profile switching passed\n");
 gtk_widget_destroy(manager);
 gtk_widget_destroy(assistant);
 gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
 return G_SOURCE_REMOVE;
}
