/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Walk through general, same-computer and network AI profile setup.
 * RU: Проводит настройку общего, локального или сетевого профиля ИИ. */
typedef enum { WIZARD_GENERAL, WIZARD_THIS_COMPUTER, WIZARD_OTHER_COMPUTER, WIZARD_MODEL_ASSISTANT } WizardMode;

/* EN: Start a list or test operation from profile p in dialog and keep the form stable while it runs.
 * operation selects the probe; cancel belongs to the wizard.
 * RU: Запускает поиск моделей или проверку p в dialog и блокирует поля на время запроса.
 * operation выбирает проверку; cancel принадлежит мастеру. */
static void wizard_probe(GtkWidget *dialog, Profile *p, InsightAiOperation operation, GCancellable *cancel)
{
 GtkWidget *grid = g_object_get_data(G_OBJECT(dialog), "insight-wizard-grid");
 GtkWidget *status = g_object_get_data(G_OBJECT(dialog), "insight-wizard-status");
 GtkWidget *setup = g_object_get_data(G_OBJECT(dialog), "insight-wizard-model-setup");
 gtk_widget_set_sensitive(grid, FALSE);
 if (setup)
  gtk_widget_set_sensitive(setup, FALSE);
 gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), TEST_CONNECTION, FALSE);
 gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), LIST_MODELS, FALSE);
 gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT, FALSE);
 const gchar *pending = "Testing the connection…";
 if (operation == INSIGHT_AI_LIST_MODELS)
  pending = "Loading models…";
 else if (operation == INSIGHT_AI_DOWNLOAD_MODEL)
  pending = "The selected server is downloading the model…";
 else if (operation == INSIGHT_AI_LOAD_MODEL)
  pending = "The selected server is loading the model…";
 gtk_label_set_text(GTK_LABEL(status), insight_tr(pending));
 run_probe(dialog, p, operation, cancel);
}

/* EN: Ask in parent before downloading the large Strata pack and launching a local server.
 * RU: Запрашивает подтверждение в parent перед скачиванием большого пакета и запуском локального сервера Strata. */
static gboolean confirm_strata_prepare(GtkWidget *parent)
{
 GtkWidget *confirm = gtk_message_dialog_new(GTK_WINDOW(parent),
  GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
  "%s", insight_tr("Download and start Strata Coder on this computer?"));
 gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(confirm), "%s",
  insight_tr("This uses the installed Strata Terminal and may download tens of gigabytes. A running model is left in place."));
 gtk_dialog_add_buttons(GTK_DIALOG(confirm), insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
  insight_tr("Download and start"), GTK_RESPONSE_ACCEPT, NULL);
 gtk_dialog_set_default_response(GTK_DIALOG(confirm), GTK_RESPONSE_CANCEL);
 gboolean accepted = gtk_dialog_run(GTK_DIALOG(confirm)) == GTK_RESPONSE_ACCEPT;
 gtk_widget_destroy(confirm);
 return accepted;
}

/* EN: Open the AI wizard under widget. data selects the general, local or network form.
 * RU: Открывает мастер ИИ под widget. data выбирает общую, локальную или сетевую форму. */
static void connection_wizard(GtkWidget *widget, gpointer data)
{
 init();
 wizards_open++;
 WizardMode mode = GPOINTER_TO_INT(data);
 gboolean home = mode != WIZARD_GENERAL;
 guint edit_id = active;
 Profile *existing = mode == WIZARD_MODEL_ASSISTANT && edit_id < profiles->len ?
  g_ptr_array_index(profiles, edit_id) : NULL;
 if (existing && (!home_provider(existing->provider) || existing->provider == INSIGHT_AI_GEANY_SHARE))
  existing = NULL;
 GtkWidget *parent = gtk_widget_get_toplevel(widget);
 GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr(home ? "Home AI setup" : "AI Connection Wizard"),
  GTK_WINDOW(GTK_IS_WINDOW(parent) ? parent : main_widgets.window),
  GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
  insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Next"), GTK_RESPONSE_ACCEPT, NULL);
 gtk_widget_set_name(dialog, "insight-ai-connection-wizard");
 g_object_ref_sink(dialog);
 g_signal_connect(dialog, "destroy", G_CALLBACK(wizard_destroyed), NULL);
 GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
 gtk_container_set_border_width(GTK_CONTAINER(box), 12);
 gtk_box_set_spacing(GTK_BOX(box), 8);
 if (home)
  insight_panel_help_attach(box, "ai-home.md");
 wizard_label(box, insight_tr(home ?
  "Start your AI server, then choose its provider." :
  "1. Choose a provider. Get a key and a model ID from its API dashboard. For a local server, start it and look up its API URL and model ID."));
 GtkWidget *provider = gtk_combo_box_text_new();
 gtk_widget_set_name(provider, "insight-ai-wizard-provider");
 guint first = home ? INSIGHT_AI_LM_STUDIO : INSIGHT_AI_OPENAI;
 for (guint i = first; i < G_N_ELEMENTS(presets); i++)
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(provider), insight_tr(presets[i].label));
 gtk_combo_box_set_active(GTK_COMBO_BOX(provider), existing ? existing->provider - first : 0);
 gtk_box_pack_start(GTK_BOX(box), provider, FALSE, FALSE, 0);
 gtk_widget_show_all(dialog);
 if (gtk_dialog_run(GTK_DIALOG(dialog)) != GTK_RESPONSE_ACCEPT)
  goto close;

 InsightAiProvider index = first + gtk_combo_box_get_active(GTK_COMBO_BOX(provider));
 if (existing && existing->provider != index)
  existing = NULL;
 gtk_widget_set_sensitive(provider, FALSE);
 if (presets[index].guide)
  gtk_box_pack_start(GTK_BOX(box), gtk_link_button_new_with_label(presets[index].guide,
   insight_tr("Open provider setup guide")), FALSE, FALSE, 0);
 wizard_label(box, insight_tr(home_provider(index) ?
  "2. Enter the server address. Choose a listed model or enter its ID. Enter a key if the server requires one." :
  "2. Enter the model ID and paste the API key or use the suggested environment variable. For Qwen, replace the sample address with your workspace and region endpoint."));
 Profile *defaults = new_profile();
 gchar *python = g_find_program_in_path(defaults->python);
 const gchar *initial_model = existing ? existing->model : index == INSIGHT_AI_GEANY_SHARE ? "geany-home" : "";
 const gchar *initial_endpoint = existing ? existing->endpoint :
  mode == WIZARD_OTHER_COMPUTER ? "" : presets[index].endpoint;
 const gchar *values[] = { existing ? existing->name : insight_tr(presets[index].label),
  initial_endpoint, initial_model, existing ? existing->python : python ? python : defaults->python,
  existing ? existing->key : "", existing ? existing->env : presets[index].env };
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
  if (i == 1 && mode == WIZARD_OTHER_COMPUTER)
   gtk_entry_set_placeholder_text(GTK_ENTRY(entries[i]), "http://192.168.1.15:PORT");
  gtk_label_set_mnemonic_widget(GTK_LABEL(label), entries[i]);
  gtk_grid_attach(GTK_GRID(grid), label, 0, i, 1, 1);
  gtk_grid_attach(GTK_GRID(grid), entries[i], 1, i, 1, 1);
 }
 g_free(python);
 profile_free(defaults);

 GtkWidget *choices = model_choices(box, entries[2]);
 GtkWidget *setup = model_setup(box, dialog, entries[2], index, mode == WIZARD_MODEL_ASSISTANT);
 g_object_set_data(G_OBJECT(dialog), "insight-wizard-model-setup", setup);
 GtkWidget *remember_key = gtk_check_button_new_with_label(
  insight_tr("Save API key in private config (not encrypted)"));
 if (existing)
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(remember_key), existing->remember);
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
 g_object_set_data(G_OBJECT(dialog), "insight-wizard-model-entry", entries[2]);
 if (home_provider(index))
  gtk_dialog_add_button(GTK_DIALOG(dialog), insight_tr("List models"), LIST_MODELS);
 gtk_dialog_add_button(GTK_DIALOG(dialog), insight_tr("Test connection"), TEST_CONNECTION);
 GtkWidget *save_button = gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
 gtk_button_set_label(GTK_BUTTON(save_button), insight_tr("Save and activate"));
 gtk_widget_show_all(dialog);
 gtk_widget_grab_focus(entries[2]);

 GCancellable *cancel = g_cancellable_new();
 if (mode == WIZARD_THIS_COMPUTER && index != INSIGHT_AI_GEANY_SHARE)
 {
  Profile *p = profile_from_entries(entries, index, TRUE, FALSE);
  if (p)
   wizard_probe(dialog, p, INSIGHT_AI_LIST_MODELS, cancel);
 }
 for (;;)
 {
  gint response = gtk_dialog_run(GTK_DIALOG(dialog));
  if (response != TEST_CONNECTION && response != LIST_MODELS && response != GTK_RESPONSE_ACCEPT &&
      response != DOWNLOAD_MODEL && response != LOAD_MODEL)
   break;
  gboolean prepare_strata = response == DOWNLOAD_MODEL && index == INSIGHT_AI_STRATA;
  if (prepare_strata && !confirm_strata_prepare(dialog))
   continue;
  Profile *p = profile_from_entries(entries, index, TRUE, response != LIST_MODELS && !prepare_strata);
  if (!p)
  {
   gtk_label_set_text(GTK_LABEL(status), insight_tr(response == LIST_MODELS ?
    "Enter the server URL and Python executable before listing models." :
    "Enter a profile name, complete HTTP(S) endpoint, model ID and Python executable."));
   continue;
  }
  if (response != GTK_RESPONSE_ACCEPT)
  {
   InsightAiOperation operation = INSIGHT_AI_TEST_CONNECTION;
   if (response == LIST_MODELS)
    operation = INSIGHT_AI_LIST_MODELS;
   else if (response == DOWNLOAD_MODEL)
    operation = INSIGHT_AI_DOWNLOAD_MODEL;
   else if (response == LOAD_MODEL)
    operation = INSIGHT_AI_LOAD_MODEL;
   wizard_probe(dialog, p, operation, cancel);
   continue;
  }
  if (!existing && profiles->len >= 16)
  {
   gtk_label_set_text(GTK_LABEL(status),
    insight_tr("There are already 16 profiles. Remove one in AI Connections before adding another."));
   profile_free(p);
   continue;
  }
  p->remember = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(remember_key));
  if (existing)
  {
   profile_free(existing);
   profiles->pdata[edit_id] = p;
   active = edit_id;
  }
  else
  {
   g_ptr_array_add(profiles, p);
   active = profiles->len - 1;
  }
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
 wizards_open--;
 gtk_widget_destroy(dialog);
 g_object_unref(dialog);
}
