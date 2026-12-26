/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises the home AI menu, localized help, quick setup and share lifecycle in GTK.
 * RU: Проверяет меню домашнего ИИ, справку, быструю настройку и общий доступ в GTK. */

/* EN: Advance the new wizard and save after its loopback model is discovered. data is unused.
 * RU: Переходит дальше и сохраняет профиль после поиска локальной модели. data не используется. */
static gboolean finish_quick_wizard(G_GNUC_UNUSED gpointer data)
{
 GtkWidget *wizard = top("insight-ai-connection-wizard");
 if (!wizard)
  return G_SOURCE_CONTINUE;
 GtkWidget *address = named(wizard, "insight-ai-profile-endpoint");
 if (!address)
 {
  GtkComboBox *provider = GTK_COMBO_BOX(named(wizard, "insight-ai-wizard-provider"));
  g_assert_true(GTK_IS_COMBO_BOX(provider));
  g_assert_cmpint(gtk_combo_box_get_active(provider), ==, 0);
  gtk_dialog_response(GTK_DIALOG(wizard), GTK_RESPONSE_ACCEPT);
  return G_SOURCE_CONTINUE;
 }
 g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(address)), ==, "http://127.0.0.1:1234");
 GtkWidget *model = named(wizard, "insight-ai-profile-model");
 if (g_strcmp0(gtk_entry_get_text(GTK_ENTRY(model)), "home-model"))
  return G_SOURCE_CONTINUE;

 click(wizard, "insight-panel-help");
 GtkWidget *help = top("insight-help-viewer");
 g_assert_nonnull(help);
 g_assert_true(gtk_window_get_transient_for(GTK_WINDOW(help)) == GTK_WINDOW(wizard));
 gtk_widget_destroy(help);
 gtk_dialog_response(GTK_DIALOG(wizard), GTK_RESPONSE_ACCEPT);
 return G_SOURCE_REMOVE;
}

/* EN: Exercise model recommendations and the LM Studio fixture's download/load operations. data is unused.
 * RU: Проверяет рекомендации моделей, скачивание и загрузку через тестовый LM Studio. data не используется. */
static gboolean finish_model_wizard(G_GNUC_UNUSED gpointer data)
{
 static guint stage;
 GtkWidget *wizard = top("insight-ai-connection-wizard");
 if (!wizard)
  return G_SOURCE_CONTINUE;
 GtkWidget *task = named(wizard, "insight-ai-model-task");
 if (!task)
 {
  gtk_dialog_response(GTK_DIALOG(wizard), GTK_RESPONSE_ACCEPT);
  return G_SOURCE_CONTINUE;
 }
 GtkWidget *status = g_object_get_data(G_OBJECT(wizard), "insight-wizard-status");
 GtkWidget *model = named(wizard, "insight-ai-profile-model");
 if (stage == 0)
 {
  g_assert_true(gtk_expander_get_expanded(GTK_EXPANDER(named(wizard, "insight-ai-model-setup"))));
  gtk_combo_box_set_active(GTK_COMBO_BOX(task), 2);
  click(wizard, "insight-ai-model-suggest");
  g_assert_nonnull(strstr(gtk_entry_get_text(GTK_ENTRY(model)), "7B-Instruct-GGUF"));
  click(wizard, "insight-ai-model-download");
  stage++;
 }
 else if (stage == 1 && strstr(gtk_label_get_text(GTK_LABEL(status)), "Download finished"))
 {
  gtk_entry_set_text(GTK_ENTRY(model), "home-model");
  click(wizard, "insight-ai-model-load");
  stage++;
 }
 else if (stage == 2 && strstr(gtk_label_get_text(GTK_LABEL(status)), "Model loaded"))
 {
  gtk_dialog_response(GTK_DIALOG(wizard), GTK_RESPONSE_ACCEPT);
  return G_SOURCE_REMOVE;
 }
 return G_SOURCE_CONTINUE;
}

/* EN: Capture the home launcher widget to image_path for the help guide.
 * RU: Сохраняет снимок окна widget в image_path для инструкции. */
static void capture_home_hub(GtkWidget *widget, const gchar *image_path)
{
 if (!image_path || !*image_path)
  return;
 GdkWindow *surface = gtk_widget_get_window(widget);
 GdkPixbuf *pixbuf = gdk_pixbuf_get_from_window(surface, 0, 0,
  gdk_window_get_width(surface), gdk_window_get_height(surface));
 g_assert_nonnull(pixbuf);
 GError *error = NULL;
 g_assert_true(gdk_pixbuf_save(pixbuf, image_path, "jpeg", &error, "quality", "92", NULL));
 g_assert_no_error(error);
 g_object_unref(pixbuf);
}

/* EN: Drive the home launcher, test share start/stop and reveal the SSH project panel. data is unused.
 * RU: Проверяет окно домашнего ИИ, запуск и остановку общего доступа и переход к проекту SSH. data не используется. */
static gboolean home_hub_step(G_GNUC_UNUSED gpointer data)
{
 GtkWidget *hub = top("insight-ai-home-window");
 if (!phase)
 {
  source = document_get_current();
  if (!source)
   return G_SOURCE_CONTINUE;
  GKeyFile *discovered = g_key_file_new();
  gboolean loaded = g_key_file_load_from_file(discovered, config, G_KEY_FILE_NONE, NULL);
  if (!loaded)
  {
   g_key_file_unref(discovered);
   return G_SOURCE_CONTINUE;
  }
  g_assert_cmpint(g_key_file_get_integer(discovered, "profile-0", "provider", NULL), ==, INSIGHT_AI_LM_STUDIO);
  gchar *automatic = g_key_file_get_string(discovered, "profile-0", "model", NULL);
  g_assert_cmpstr(automatic, ==, "home-model");
  g_free(automatic);
  g_key_file_unref(discovered);
  window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
  if (!named(window, "insight-ai-home-menu"))
   return G_SOURCE_CONTINUE;
  menu("insight-ai-home-menu");
  hub = top("insight-ai-home-window");
  g_assert_nonnull(hub);
  click(hub, "insight-panel-help");
  GtkWidget *help = top("insight-help-viewer");
  g_assert_nonnull(help);
  g_assert_true(g_str_has_suffix(gtk_window_get_title(GTK_WINDOW(help)), "ai-home.md"));
  gtk_widget_destroy(help);
  phase++;
  return G_SOURCE_CONTINUE;
 }
 if (phase == 1)
 {
  capture_home_hub(hub, g_getenv("INSIGHT_AI_HUB_CAPTURE"));
  g_timeout_add(50, finish_quick_wizard, NULL);
  click(hub, "insight-ai-home-local");
  GKeyFile *settings = g_key_file_new();
  g_assert_true(g_key_file_load_from_file(settings, config, G_KEY_FILE_NONE, NULL));
  g_assert_cmpint(g_key_file_get_integer(settings, "profiles", "active", NULL), ==, 1);
  gchar *model = g_key_file_get_string(settings, "profile-1", "model", NULL);
  g_assert_cmpstr(model, ==, "home-model");
  g_free(model);
  g_key_file_unref(settings);
  g_timeout_add(50, finish_model_wizard, NULL);
  click(hub, "insight-ai-home-models");
  settings = g_key_file_new();
  g_assert_true(g_key_file_load_from_file(settings, config, G_KEY_FILE_NONE, NULL));
  g_assert_cmpint(g_key_file_get_integer(settings, "profiles", "count", NULL), ==, 2);
  g_key_file_unref(settings);

  click(hub, "insight-ai-home-share");
  GtkWidget *share = top("insight-ai-share-window");
  g_assert_nonnull(share);
  GtkWidget *address = named(share, "insight-ai-share-address");
  g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(address)), ==, "");
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(named(share, "insight-ai-share-port")), 0);
  click(share, "insight-ai-share-start");
  phase++;
  return G_SOURCE_CONTINUE;
 }
 GtkWidget *share = top("insight-ai-share-window");
 g_assert_nonnull(share);
 GtkWidget *label = named(share, "insight-ai-share-status");
 if (!strcmp(gtk_label_get_text(GTK_LABEL(label)), "Starting the AI share…"))
  return G_SOURCE_CONTINUE;
 g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(label)), ==, "Sharing LM Studio while this window is open.");
 GtkWidget *address = named(share, "insight-ai-share-address");
 g_assert_true(g_str_has_prefix(gtk_entry_get_text(GTK_ENTRY(address)), "http://127.0.0.1:"));
 GtkWidget *key = named(share, "insight-ai-share-key");
 g_assert_cmpuint(gtk_entry_get_text_length(GTK_ENTRY(key)), >, 30);
 g_assert_null(strpbrk(gtk_entry_get_text(GTK_ENTRY(key)), "\r\n"));
 click(share, "insight-ai-share-stop");
 g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(key)), ==, "");
 gtk_widget_destroy(share);
 GtkWidget *host = named(window, "insight-ssh-host");
 g_assert_nonnull(host);
 gtk_entry_set_text(GTK_ENTRY(host), "127.0.0.1");
 click(hub, "insight-ai-home-remote-project");
 GtkWidget *remote_path = named(window, "insight-ssh-path");
 g_assert_nonnull(remote_path);
 g_assert_true(gtk_widget_get_mapped(remote_path));

 g_subprocess_force_exit(server);
 g_subprocess_wait(server, NULL, NULL);
 g_object_unref(server);
 g_print("Home AI: menu, contextual help, automatic model discovery, share lifecycle and SSH entry passed\n");
 gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
 return G_SOURCE_REMOVE;
}
