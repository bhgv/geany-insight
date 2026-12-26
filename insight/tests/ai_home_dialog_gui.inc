/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises switching and keeping separate conversations with home profiles.
 * RU: Проверяет выбор и раздельную историю диалогов с домашними профилями. */

/* EN: Write three profiles to file. The two home models share host in the fixture.
 * RU: Записывает три профиля в file. Две домашние модели работают на тестовом host. */
static void write_dialog_profiles(const gchar *file, const gchar *host)
{
 GKeyFile *key = g_key_file_new();
 g_key_file_set_integer(key, "profiles", "count", 3);
 g_key_file_set_integer(key, "profiles", "active", 0);
 const gchar *models[] = { "cloud-model", "home-model", "fixture-coder" };
 for (guint i = 0; i < G_N_ELEMENTS(models); i++)
 {
  gchar *group = g_strdup_printf("profile-%u", i);
  g_key_file_set_string(key, group, "name", models[i]);
  g_key_file_set_string(key, group, "model", models[i]);
  g_key_file_set_string(key, group, "endpoint", i ? host : "http://127.0.0.1:1");
  g_key_file_set_integer(key, group, "provider", i ? INSIGHT_AI_LM_STUDIO : INSIGHT_AI_CUSTOM);
  g_free(group);
 }
 GError *error = NULL;
 g_assert_true(g_key_file_save_to_file(key, file, &error));
 g_assert_no_error(error);
 g_key_file_unref(key);
}

/* EN: Put draft into the editable portion of the AI conversation in dialog.
 * RU: Вставляет draft в редактируемую часть диалога dialog. */
static void set_dialog_draft(GtkWidget *dialog, const gchar *draft)
{
 GtkWidget *view = named(dialog, "insight-ai-answer");
 GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
 GtkTextIter start, end;
 gtk_text_buffer_get_iter_at_mark(buffer, &start, gtk_text_buffer_get_mark(buffer, "insight-ai-prompt-start"));
 gtk_text_buffer_get_end_iter(buffer, &end);
 gtk_text_buffer_delete(buffer, &start, &end);
 gtk_text_buffer_insert(buffer, &start, draft, -1);
}

/* EN: Read the model currently displayed in dialog.
 * RU: Читает ID модели, выбранной в dialog. */
static const gchar *dialog_model(GtkWidget *dialog)
{
 return gtk_entry_get_text(GTK_ENTRY(named(dialog, "insight-ai-model")));
}

/* EN: Drive shared, per-model and task-based routing against the home server. data is unused.
 * RU: Проверяет общий режим, раздельные истории и выбор по задаче. data не используется. */
static gboolean home_dialog_step(G_GNUC_UNUSED gpointer data)
{
 static GtkWidget *peer;
 if (++ticks > 120)
  g_error("Home dialogue timeout in phase %u", phase);
 if (phase == 0)
 {
  source = document_get_current();
  if (!source)
   return G_SOURCE_CONTINUE;
  window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
  if (!named(window, "insight-ai-lookup-menu"))
   return G_SOURCE_CONTINUE;
  menu("insight-ai-lookup-menu");
  assistant = top("insight-ai-window");
  g_assert_nonnull(assistant);
  menu("insight-ai-lookup-menu");
  GList *windows = gtk_window_list_toplevels();
  for (GList *link = windows; link; link = link->next)
   if (link->data != assistant && !g_strcmp0(gtk_widget_get_name(link->data), "insight-ai-window"))
    peer = link->data;
  g_list_free(windows);
  g_assert_nonnull(peer);
  GtkComboBox *profile = GTK_COMBO_BOX(named(assistant, "insight-ai-shared-profile"));
  gtk_combo_box_set_active(profile, 1);
  g_assert_cmpstr(dialog_model(assistant), ==, "home-model");
  g_assert_cmpstr(dialog_model(peer), ==, "home-model");
  gtk_combo_box_set_active(GTK_COMBO_BOX(named(assistant, "insight-ai-dialog-mode")), 2);
  set_dialog_draft(assistant, "Dialog test first");
  click(assistant, "insight-ai-send");
  phase++;
  return G_SOURCE_CONTINUE;
 }

 if (g_object_get_data(G_OBJECT(assistant), "insight-ai-busy"))
  return G_SOURCE_CONTINUE;
 GtkComboBox *profile = GTK_COMBO_BOX(named(assistant, "insight-ai-shared-profile"));
 GtkComboBox *mode = GTK_COMBO_BOX(named(assistant, "insight-ai-dialog-mode"));
 gchar *transcript = text(assistant, "insight-ai-answer");
 if (phase == 1)
 {
  g_assert_nonnull(strstr(transcript, "home-model: Dialog test first"));
  gtk_combo_box_set_active(profile, 2);
  g_assert_cmpstr(dialog_model(assistant), ==, "fixture-coder");
  g_assert_cmpstr(dialog_model(peer), ==, "home-model");
  set_dialog_draft(assistant, "Dialog test second");
  click(assistant, "insight-ai-send");
  phase++;
 }
 else if (phase == 2)
 {
  g_assert_nonnull(strstr(transcript, "fixture-coder: Dialog test second"));
  g_assert_null(strstr(transcript, "home-model: Dialog test first"));
  set_dialog_draft(assistant, "Draft belongs to this editor");
  gtk_combo_box_set_active(profile, 1);
  g_free(transcript);
  transcript = text(assistant, "insight-ai-answer");
  g_assert_nonnull(strstr(transcript, "home-model: Dialog test first"));
  g_assert_nonnull(strstr(transcript, "Draft belongs to this editor"));
  g_assert_null(strstr(transcript, "fixture-coder: Dialog test second"));

  gtk_combo_box_set_active(GTK_COMBO_BOX(named(peer, "insight-ai-shared-profile")), 0);
  g_assert_cmpstr(dialog_model(assistant), ==, "home-model");
  g_assert_cmpstr(dialog_model(peer), ==, "cloud-model");
  click(assistant, "insight-ai-attach");
  gtk_combo_box_set_active(mode, 1);
  g_assert_cmpstr(dialog_model(assistant), ==, "fixture-coder");
  g_assert_cmpstr(dialog_model(peer), ==, "cloud-model");
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(named(assistant, "insight-ai-context-tokens")), 8192);
  set_dialog_draft(assistant, "Dialog test routed");
  click(assistant, "insight-ai-send");
  phase++;
 }
 else
 {
  g_assert_nonnull(strstr(transcript, "fixture-coder: Dialog test routed"));
  gtk_widget_destroy(assistant);
  gtk_widget_destroy(peer);
  g_subprocess_force_exit(server);
  g_subprocess_wait(server, NULL, NULL);
  g_object_unref(server);
  g_free(transcript);
  gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
  return G_SOURCE_REMOVE;
 }
 g_free(transcript);
 return G_SOURCE_CONTINUE;
}
