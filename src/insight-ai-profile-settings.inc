/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Provides connection settings, model selection and cancellable test requests.
 * RU: Предоставляет настройки подключений, выбор моделей и отменяемые проверки. */
static const gchar *field_labels[] = {
 "Profile name", "API endpoint", "Model ID", "Python 3", "API key", "API key environment variable"
};

enum { TEST_CONNECTION = 101, LIST_MODELS };

typedef struct
{
 Profile *profile;
 gchar *helper;
 InsightAiOperation operation;
} ConnectionProbe;

/* EN: Create an entry for field index with optional initial text.
 * RU: Создаёт поле index с необязательным начальным текстом initial. */
static GtkWidget *profile_entry(guint index, const gchar *initial)
{
 GtkWidget *entry = gtk_entry_new();
 gchar *name = g_strconcat("insight-ai-profile-", names[index], NULL);
 gtk_widget_set_name(entry, name);
 g_free(name);
 gtk_entry_set_max_length(GTK_ENTRY(entry), limits[index]);
 gtk_entry_set_visibility(GTK_ENTRY(entry), index != 4);
 gtk_widget_set_hexpand(entry, TRUE);
 insight_ai_ui_entry(entry, insight_tr(field_labels[index]), 18);
 if (initial)
  gtk_entry_set_text(GTK_ENTRY(entry), initial);
 return entry;
}

/* EN: Copy entries for provider, returning NULL if a required value or size is invalid.
 * RU: Копирует entries для provider и возвращает NULL при ошибке обязательного поля или размера. */
static Profile *profile_from_entries(GtkWidget **entries, InsightAiProvider provider,
 gboolean require_name, gboolean require_model)
{
 Profile *p = g_new0(Profile, 1);
 p->provider = provider;
 gchar **values[] = { &p->name, &p->endpoint, &p->model, &p->python, &p->key, &p->env };
 gboolean valid = TRUE;
 for (guint i = 0; i < G_N_ELEMENTS(values); i++)
 {
  const gchar *value = gtk_entry_get_text(GTK_ENTRY(entries[i]));
  valid = valid && bounded(value, limits[i]);
  *values[i] = g_strdup(value);
 }
 if (valid && (!require_name || *p->name) && (!require_model || *p->model) && *p->python &&
     (!g_ascii_strncasecmp(p->endpoint, "https://", 8) ||
      !g_ascii_strncasecmp(p->endpoint, "http://", 7)) && !strstr(p->endpoint, "YOUR_WORKSPACE"))
  return p;
 profile_free(p);
 return NULL;
}

/* EN: Return the row ID selected in the manager, or -1 when no profile is selected.
 * RU: Возвращает индекс выбранного профиля в настройках или -1, если выбора нет. */
static gint selected(void)
{
 GtkTreeModel *model;
 GtkTreeIter iter;
 gint id = -1;
 if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), &model, &iter))
  gtk_tree_model_get(model, &iter, 0, &id, -1);
 return id;
}

/* EN: Load the selected profile into the manager fields. selection and data are unused.
 * RU: Загружает выбранный профиль в настройки. Параметры selection и data не используются. */
static void selected_changed(G_GNUC_UNUSED GtkTreeSelection *selection, G_GNUC_UNUSED gpointer data)
{
 gint id = selected();
 if (id < 0 || (guint)id >= profiles->len)
  return;
 Profile *p = g_ptr_array_index(profiles, id);
 syncing = TRUE;
 gtk_combo_box_set_active(GTK_COMBO_BOX(preset), p->provider);
 syncing = FALSE;
 gtk_widget_set_sensitive(checked, !home_provider(p->provider));
 const gchar *values[] = { p->name, p->endpoint, p->model, p->python, p->key, p->env };
 for (guint i = 0; i < G_N_ELEMENTS(values); i++)
  gtk_entry_set_text(GTK_ENTRY(fields[i]), values[i]);
 gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(remember), p->remember);
 gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(checked), p->checked);
}

/* EN: Rebuild saved rows and select id, then synchronize all assistant windows.
 * RU: Обновляет список профилей, выбирает id и синхронизирует окна помощников. */
static void refresh(gint id)
{
 gtk_list_store_clear(store);
 for (guint i = 0; i < profiles->len; i++)
 {
  Profile *p = g_ptr_array_index(profiles, i);
  GtkTreeIter iter;
  gtk_list_store_append(store, &iter);
  gtk_list_store_set(store, &iter, 0, i, 1, p->name, 2, p->checked ? "✓" : "", 3, p->model, -1);
 }
 if (id >= 0 && (guint)id < profiles->len)
 {
  GtkTreePath *row = gtk_tree_path_new_from_indices(id, -1);
  gtk_tree_view_set_cursor(GTK_TREE_VIEW(tree), row, NULL, FALSE);
  gtk_tree_path_free(row);
 }
 broadcast();
}

/* EN: Edit the profile for action data (add, update or remove). button is unused.
 * RU: Редактирует профиль по действию data (добавить, обновить или удалить). button не используется. */
static void edit_profile(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
 gint action = GPOINTER_TO_INT(data);
 gint id = selected();
 if (action == 2)
 {
  if (id < 0 || profiles->len <= 1)
   return;
  if ((guint)id == active && home_provider(((Profile *)profiles->pdata[id])->provider))
  {
   gtk_label_set_text(GTK_LABEL(notice), insight_tr("Select another profile before removing the active home profile."));
   return;
  }
  g_ptr_array_remove_index(profiles, id);
  if (active > (guint)id)
   active--;
  else if (active == (guint)id)
   active = MIN(active, profiles->len - 1);
  id = MIN(id, (gint)profiles->len - 1);
 }
 else
 {
  if ((!action && profiles->len >= 16) || (action == 1 && id < 0))
   return;
  Profile *p = profile_from_entries(fields, insight_ai_profiles_provider(preset), TRUE, TRUE);
  if (!p)
  {
   gtk_label_set_text(GTK_LABEL(notice), insight_tr("Enter a name, HTTP(S) API endpoint and model; check field limits."));
   return;
  }
  p->remember = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(remember));
  p->checked = !home_provider(p->provider) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(checked));
  if (!action)
  {
   if (active == profiles->len)
    active++;
   g_ptr_array_add(profiles, p);
   id = profiles->len - 1;
  }
  else
  {
   profile_free(profiles->pdata[id]);
   profiles->pdata[id] = p;
  }
 }
 gtk_label_set_text(GTK_LABEL(notice), "");
 save();
 refresh(id);
}

/* EN: Apply defaults for the manager preset selected in combo. data is unused.
 * RU: Применяет настройки провайдера, выбранного в combo. Параметр data не используется. */
static void preset_changed(GtkComboBox *combo, G_GNUC_UNUSED gpointer data)
{
 if (syncing)
  return;
 InsightAiProvider provider = insight_ai_profiles_provider(GTK_WIDGET(combo));
 gtk_entry_set_text(GTK_ENTRY(fields[1]), presets[provider].endpoint);
 gtk_entry_set_text(GTK_ENTRY(fields[5]), presets[provider].env);
 gtk_entry_set_text(GTK_ENTRY(fields[4]), "");
 gtk_widget_set_sensitive(checked, !home_provider(provider));
 if (home_provider(provider))
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(checked), FALSE);
}

/* EN: Detach the manager widgets when its window is destroyed. widget and data are unused.
 * RU: Отвязывает элементы настроек при закрытии окна. widget и data не используются. */
static void manager_destroyed(G_GNUC_UNUSED GtkWidget *widget, G_GNUC_UNUSED gpointer data)
{
 manager = tree = preset = remember = checked = notice = NULL;
 memset(fields, 0, sizeof fields);
 g_clear_object(&store);
}

/* EN: Release connection task data, including its private credential.
 * RU: Освобождает данные проверки data, включая секретный ключ. */
static void probe_free(gpointer data)
{
 ConnectionProbe *probe = data;
 profile_free(probe->profile);
 g_free(probe->helper);
 g_free(probe);
}

/* EN: Run the saved connection operation from data with cancel, reporting to task. object is unused.
 * RU: Выполняет сохранённую операцию data с отменой cancel и возвращает результат в task. object не используется. */
static void probe_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
 ConnectionProbe *probe = data;
 Profile *p = probe->profile;
 InsightAiRequest request = { .endpoint = p->endpoint, .model = p->model, .key = profile_key(p),
  .question = "Reply with OK.", .provider = p->provider, .connection_operation = probe->operation };
 GError *error = NULL;
 InsightAiAnswer *answer = insight_ai_request(p->python, probe->helper, &request, cancel, &error);
 if (answer)
  g_task_return_pointer(task, answer, (GDestroyNotify)insight_ai_answer_free);
 else if (error)
  g_task_return_error(task, error);
 else
  g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "AI request failed");
}

/* EN: Copy the chosen discovered ID from combo into the editable model field data.
 * RU: Копирует выбранный идентификатор из combo в редактируемое поле модели data. */
static void choose_model(GtkComboBoxText *combo, gpointer data)
{
 gchar *model = gtk_combo_box_text_get_active_text(combo);
 if (model)
  gtk_entry_set_text(GTK_ENTRY(data), model);
 g_free(model);
}

/* EN: Create a hidden dropdown in box that transfers selected IDs to model.
 * RU: Создаёт в box скрытый список, который подставляет выбранное имя в model. */
static GtkWidget *model_choices(GtkWidget *box, GtkWidget *model)
{
 GtkWidget *combo = gtk_combo_box_text_new();
 gtk_widget_set_name(combo, "insight-ai-discovered-models");
 gtk_widget_set_tooltip_text(combo, insight_tr("Choose a model reported by the selected server"));
 gtk_widget_set_no_show_all(combo, TRUE);
 g_signal_connect_object(combo, "changed", G_CALLBACK(choose_model), model, 0);
 gtk_box_pack_start(GTK_BOX(box), combo, FALSE, FALSE, 0);
 return combo;
}

/* EN: Reset choices and add IDs from models to combo. Return whether any IDs were found.
 * RU: Очищает combo и добавляет имена из models. Возвращает результат поиска моделей. */
static gboolean show_models(GtkWidget *combo, const gchar *models)
{
 gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(combo));
 gchar **ids = g_strsplit(models, "\n", -1);
 for (guint i = 0; ids[i] && *ids[i]; i++)
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), ids[i]);
 gboolean found = ids[0] && *ids[0];
 gtk_widget_set_visible(combo, found);
 g_strfreev(ids);
 return found;
}

/* EN: Translate transport error for a settings probe; preserve the specific provider error when known.
 * RU: Переводит ошибку error, сохраняя известную подробность о провайдере. */
static const gchar *probe_error(GError *error)
{
 if (!error)
  return insight_tr("Test failed. Check Python, endpoint, key, model access and API quota.");
 if (error->domain == G_SPAWN_ERROR)
  return insight_tr("Could not start Python. Select a working Python 3 executable.");
 if (g_str_has_prefix(error->message, "Provider connection failed"))
  return insight_tr("Could not reach the provider. Check the URL, network and TLS certificates.");
 if (g_str_has_prefix(error->message, "Provider HTTP status "))
 {
  guint64 code = g_ascii_strtoull(error->message + strlen("Provider HTTP status "), NULL, 10);
  if (code == 401)
   return insight_tr("Authentication failed (401). Check the API key used by this profile.");
  if (code == 402)
   return insight_tr("Payment required (402). Check your API account balance.");
  if (code == 403)
   return insight_tr("Access denied (403). Check provider restrictions and model permissions.");
  if (code == 400 || code == 422)
   return insight_tr("Request rejected (400/422). Check the model ID and endpoint compatibility.");
  if (code == 404)
   return insight_tr("API or model not found (404). Check the complete URL and model ID.");
  if (code == 429)
   return insight_tr("Request limited (429). Check API quota and rate limits.");
 }
 return insight_tr(error->message);
}

/* EN: Display task result in the open dialog object. data is unused.
 * RU: Показывает результат result в открытом диалоге object. data не используется. */
static void probe_done(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
 GtkWidget *status = g_object_get_data(object, "insight-wizard-status");
 GError *error = NULL;
 GTask *task = G_TASK(result);
 InsightAiAnswer *answer = g_task_propagate_pointer(task, &error);
 ConnectionProbe *probe = g_task_get_task_data(task);
 GString *translated = NULL;
 if (status)
 {
  GtkWidget *grid = g_object_get_data(object, "insight-wizard-grid");
  const gchar *label;
  if (!answer)
   label = probe_error(error);
  else if (probe->operation == INSIGHT_AI_LIST_MODELS)
  {
   GtkWidget *choices = g_object_get_data(object, "insight-wizard-models");
   label = insight_tr(show_models(choices, answer->explanation) ?
    "Choose a discovered model or enter its ID manually." :
    "The server reported no models. Load or install a model first.");
  }
  else if (home_provider(probe->profile->provider))
  {
   translated = g_string_new(NULL);
   gchar **lines = g_strsplit(answer->explanation, "\n", -1);
   for (guint i = 0; lines[i]; i++)
   {
    if (i)
     g_string_append_c(translated, '\n');
    g_string_append(translated, insight_tr(lines[i]));
   }
   g_strfreev(lines);
   label = translated->str;
  }
  else
   label = insight_tr(grid ? "Connection verified. Save to activate this profile." : "Connection verified.");
  gtk_label_set_text(GTK_LABEL(status), label);
  if (grid)
  {
   gtk_widget_set_sensitive(grid, TRUE);
   gtk_dialog_set_response_sensitive(GTK_DIALOG(object), TEST_CONNECTION, TRUE);
   gtk_dialog_set_response_sensitive(GTK_DIALOG(object), LIST_MODELS, TRUE);
   gtk_dialog_set_response_sensitive(GTK_DIALOG(object), GTK_RESPONSE_ACCEPT, TRUE);
  }
  else
  {
   GtkWidget *close = gtk_dialog_get_widget_for_response(GTK_DIALOG(object), GTK_RESPONSE_CLOSE);
   gtk_button_set_label(GTK_BUTTON(close), insight_tr("Close"));
  }
 }
 if (translated)
  g_string_free(translated, TRUE);
 insight_ai_answer_free(answer);
 g_clear_error(&error);
}

/* EN: Start a test or discovery operation in dialog; the task owns p and observes cancel.
 * RU: Запускает проверку или поиск в dialog; задача владеет p и учитывает отмену cancel. */
static void run_probe(GtkWidget *dialog, Profile *p, InsightAiOperation operation, GCancellable *cancel)
{
 ConnectionProbe *probe = g_new0(ConnectionProbe, 1);
 probe->profile = p;
 probe->operation = operation;
 probe->helper = g_build_filename(app->datadir, "insight", "tools", "ai_client.py", NULL);
 GTask *task = g_task_new(dialog, cancel, probe_done, NULL);
 g_task_set_task_data(task, probe, probe_free);
 g_task_run_in_thread(task, probe_worker);
 g_object_unref(task);
}

/* EN: Add a wrapped label with text to box and return it for updates.
 * RU: Добавляет переносимую подпись text в box и возвращает её для обновлений. */
static GtkWidget *wizard_label(GtkWidget *box, const gchar *text)
{
 GtkWidget *label = gtk_label_new(text);
 gtk_label_set_xalign(GTK_LABEL(label), 0);
 gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
 gtk_label_set_max_width_chars(GTK_LABEL(label), 64);
 gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
 return label;
}

/* EN: Clear label after the edited connection value changes. editable is unused.
 * RU: Сбрасывает label при изменении настройки. Параметр editable не используется. */
static void wizard_settings_changed(G_GNUC_UNUSED GtkEditable *editable, gpointer label)
{
 gtk_label_set_text(GTK_LABEL(label), "");
}

/* EN: Detach dialog status before any pending completion callback. data is unused.
 * RU: Отвязывает подпись dialog перед завершением запроса. Параметр data не используется. */
static void wizard_destroyed(GtkWidget *dialog, G_GNUC_UNUSED gpointer data)
{
 g_object_set_data(G_OBJECT(dialog), "insight-wizard-status", NULL);
}

/* EN: Open the shared wizard under widget. data is unused; network operations are user initiated.
 * RU: Открывает общий мастер под widget. data не используется; запросы запускает пользователь. */
static void connection_wizard(GtkWidget *widget, G_GNUC_UNUSED gpointer data)
{
 init();
 GtkWidget *parent = gtk_widget_get_toplevel(widget);
 GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("AI Connection Wizard"),
  GTK_WINDOW(GTK_IS_WINDOW(parent) ? parent : main_widgets.window),
  GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
  insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Next"), GTK_RESPONSE_ACCEPT, NULL);
 g_object_ref_sink(dialog);
 g_signal_connect(dialog, "destroy", G_CALLBACK(wizard_destroyed), NULL);
 GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
 gtk_container_set_border_width(GTK_CONTAINER(box), 12);
 gtk_box_set_spacing(GTK_BOX(box), 8);
 wizard_label(box, insight_tr("1. Choose a provider. Get a key and a model ID from its API dashboard. For a local server, start it and look up its API URL and model ID."));
 GtkWidget *provider = gtk_combo_box_text_new();
 insight_ai_profiles_populate(provider);
 gtk_combo_box_set_active(GTK_COMBO_BOX(provider), INSIGHT_AI_OPENAI);
 gtk_box_pack_start(GTK_BOX(box), provider, FALSE, FALSE, 0);
 gtk_widget_show_all(dialog);
 if (gtk_dialog_run(GTK_DIALOG(dialog)) != GTK_RESPONSE_ACCEPT)
  goto close;

 InsightAiProvider index = insight_ai_profiles_provider(provider);
 gtk_widget_set_sensitive(provider, FALSE);
 if (presets[index].guide)
  gtk_box_pack_start(GTK_BOX(box), gtk_link_button_new_with_label(presets[index].guide,
   insight_tr("Open provider setup guide")), FALSE, FALSE, 0);
 wizard_label(box, insight_tr(home_provider(index) ?
  "2. Enter the server address. Choose a listed model or enter its ID. Enter a key if the server requires one." :
  "2. Enter the model ID and paste the API key or use the suggested environment variable. For Qwen, replace the sample address with your workspace and region endpoint."));
 Profile *defaults = new_profile();
 gchar *python = g_find_program_in_path(defaults->python);
 const gchar *values[] = { insight_tr(presets[index].label), presets[index].endpoint, "",
  python ? python : defaults->python, "", presets[index].env };
 GtkWidget *entries[G_N_ELEMENTS(field_labels)];
 GtkWidget *grid = gtk_grid_new();
 gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
 gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
 gtk_box_pack_start(GTK_BOX(box), grid, FALSE, FALSE, 0);
 for (guint i = 0; i < G_N_ELEMENTS(entries); i++)
 {
  GtkWidget *label = gtk_label_new(insight_tr(field_labels[i]));
  gtk_widget_set_halign(label, GTK_ALIGN_START);
  entries[i] = profile_entry(i, values[i]);
  gtk_label_set_mnemonic_widget(GTK_LABEL(label), entries[i]);
  gtk_grid_attach(GTK_GRID(grid), label, 0, i, 1, 1);
  gtk_grid_attach(GTK_GRID(grid), entries[i], 1, i, 1, 1);
 }
 g_free(python);
 profile_free(defaults);

 GtkWidget *choices = model_choices(box, entries[2]);
 GtkWidget *remember_key = gtk_check_button_new_with_label(
  insight_tr("Save API key in private config (not encrypted)"));
 gtk_box_pack_start(GTK_BOX(box), remember_key, FALSE, FALSE, 0);
 wizard_label(box, insight_tr(home_provider(index) ?
  "3. Test the connection and save to activate it. The test uses synthetic examples without project data." :
  "3. Test the connection, then save and activate. The test sends the key and a short sample prompt to the endpoint. It may consume quota and includes no source, history or attachments."));
 GtkWidget *status = wizard_label(box, "");
 for (guint i = 1; i < G_N_ELEMENTS(entries); i++)
  g_signal_connect_object(entries[i], "changed", G_CALLBACK(wizard_settings_changed), status, 0);
 g_object_set_data(G_OBJECT(dialog), "insight-wizard-status", status);
 g_object_set_data(G_OBJECT(dialog), "insight-wizard-grid", grid);
 g_object_set_data(G_OBJECT(dialog), "insight-wizard-models", choices);
 if (home_provider(index))
  gtk_dialog_add_button(GTK_DIALOG(dialog), insight_tr("List models"), LIST_MODELS);
 gtk_dialog_add_button(GTK_DIALOG(dialog), insight_tr("Test connection"), TEST_CONNECTION);
 GtkWidget *save_button = gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
 gtk_button_set_label(GTK_BUTTON(save_button), insight_tr("Save and activate"));
 gtk_widget_show_all(dialog);
 gtk_widget_grab_focus(entries[2]);

 GCancellable *cancel = g_cancellable_new();
 for (;;)
 {
  gint response = gtk_dialog_run(GTK_DIALOG(dialog));
  if (response != TEST_CONNECTION && response != LIST_MODELS && response != GTK_RESPONSE_ACCEPT)
   break;
  Profile *p = profile_from_entries(entries, index, TRUE, response != LIST_MODELS);
  if (!p)
  {
   gtk_label_set_text(GTK_LABEL(status), insight_tr(response == LIST_MODELS ?
    "Enter the server URL and Python executable before listing models." :
    "Enter a profile name, complete HTTP(S) endpoint, model ID and Python executable."));
   continue;
  }
  if (response != GTK_RESPONSE_ACCEPT)
  {
   gtk_widget_set_sensitive(grid, FALSE);
   gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), TEST_CONNECTION, FALSE);
   gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), LIST_MODELS, FALSE);
   gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT, FALSE);
   gtk_label_set_text(GTK_LABEL(status), insight_tr(response == LIST_MODELS ?
    "Loading models…" : "Testing the connection…"));
   run_probe(dialog, p, response == LIST_MODELS ? INSIGHT_AI_LIST_MODELS : INSIGHT_AI_TEST_CONNECTION, cancel);
   continue;
  }
  if (profiles->len >= 16)
  {
   gtk_label_set_text(GTK_LABEL(status),
    insight_tr("There are already 16 profiles. Remove one in AI Connections before adding another."));
   profile_free(p);
   continue;
  }
  p->remember = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(remember_key));
  g_ptr_array_add(profiles, p);
  active = profiles->len - 1;
  save();
  if (manager)
   refresh(active);
  else
   broadcast();
  break;
 }
 g_object_set_data(G_OBJECT(dialog), "insight-wizard-status", NULL);
 g_cancellable_cancel(cancel);
 g_object_unref(cancel);

close:
 gtk_widget_destroy(dialog);
 g_object_unref(dialog);
}
