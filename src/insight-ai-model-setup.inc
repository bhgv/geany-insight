/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Add task-based model suggestions and explicit download/load controls to the home wizard.
 * RU: Добавляет к домашнему мастеру выбор модели по задаче, скачивание и загрузку по кнопкам. */
typedef struct
{
 GtkWidget *task, *hint, *model;
 InsightAiProvider provider;
} ModelSetup;

/* EN: Return a suggested download ID for provider and task, or NULL for catalog-based selection.
 * RU: Возвращает рекомендуемый ID для provider и task либо NULL для выбора из каталога. */
static const gchar *suggested_model(InsightAiProvider provider, gint task)
{
 if (provider == INSIGHT_AI_OLLAMA)
  return task < 2 ? "qwen2.5-coder:1.5b" : "qwen2.5-coder:7b";
 if (provider == INSIGHT_AI_LM_STUDIO)
  return task < 2 ? "https://huggingface.co/lmstudio-community/Qwen2.5-Coder-1.5B-Instruct-GGUF" :
   "https://huggingface.co/lmstudio-community/Qwen2.5-Coder-7B-Instruct-GGUF";
 return NULL;
}

/* EN: Show the recommendation for combo's task in the model setup data.
 * RU: Показывает рекомендацию для задачи combo в форме data. */
static void model_task_changed(GtkComboBox *combo, gpointer data)
{
 ModelSetup *setup = data;
 gint task = gtk_combo_box_get_active(combo);
 const gchar *advice[] = {
  "For explanations, start with a compact instruction model that fits your computer.",
  "For a file edit, use a coding model and check that it returns edit JSON.",
  "For project or automatic work, choose a coding model with room for several files and test project JSON."
 };
 const gchar *id = suggested_model(setup->provider, task);
 const gchar *hint = insight_tr(advice[CLAMP(task, 0, 2)]);
 gchar *label;
 if (id)
  label = g_strdup_printf("%s\n%s", hint, id);
 else
  label = g_strdup_printf("%s\n%s", hint, insight_tr("For Strata, check the Coder family and choose a pack that fits the host."));
 gtk_label_set_text(GTK_LABEL(setup->hint), label);
 g_free(label);
}

/* EN: Copy the recommended catalog ID into data's editable model field. button is unused.
 * RU: Копирует рекомендуемый ID каталога в поле модели data. button не используется. */
static void model_insert_suggestion(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
 ModelSetup *setup = data;
 const gchar *id = suggested_model(setup->provider, gtk_combo_box_get_active(GTK_COMBO_BOX(setup->task)));
 if (id)
  gtk_entry_set_text(GTK_ENTRY(setup->model), id);
}

/* EN: Send the requested wizard response from button to dialog, for a single explicit model operation.
 * RU: Передаёт из button в dialog ответ мастера для одной явно запрошенной операции с моделью. */
static void model_action(GtkButton *button, gpointer dialog)
{
 gint response = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "insight-model-response"));
 gtk_dialog_response(GTK_DIALOG(dialog), response);
}

/* EN: Create an action with label and name in bar, sending response to dialog when clicked.
 * RU: Создаёт в bar действие с label и name, которое отправляет response в dialog. */
static void model_action_button(GtkWidget *bar, GtkWidget *dialog, const gchar *label,
 const gchar *name, gint response)
{
 GtkWidget *button = gtk_button_new_with_label(insight_tr(label));
 gtk_widget_set_name(button, name);
 g_object_set_data(G_OBJECT(button), "insight-model-response", GINT_TO_POINTER(response));
 g_signal_connect(button, "clicked", G_CALLBACK(model_action), dialog);
 gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
}

/* EN: Add provider-specific model setup under box in dialog. model is its editable ID field.
 * expand opens the suggestions immediately when launched as a model assistant.
 * RU: Добавляет в box окна dialog настройку provider. model — поле ID модели.
 * expand раскрывает рекомендации при входе через помощник по моделям. */
static GtkWidget *model_setup(GtkWidget *box, GtkWidget *dialog, GtkWidget *model,
 InsightAiProvider provider, gboolean expand)
{
 if (provider < INSIGHT_AI_LM_STUDIO || provider > INSIGHT_AI_STRATA)
  return NULL;
 ModelSetup *setup = g_new0(ModelSetup, 1);
 setup->model = model;
 setup->provider = provider;
 GtkWidget *expander = gtk_expander_new(insight_tr("Model setup assistant"));
 gtk_widget_set_name(expander, "insight-ai-model-setup");
 gtk_expander_set_expanded(GTK_EXPANDER(expander), expand);
 g_object_set_data_full(G_OBJECT(expander), "insight-model-setup", setup, g_free);
 gtk_box_pack_start(GTK_BOX(box), expander, FALSE, FALSE, 0);
 GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
 gtk_container_set_border_width(GTK_CONTAINER(panel), 5);
 gtk_container_add(GTK_CONTAINER(expander), panel);

 setup->task = gtk_combo_box_text_new();
 gtk_widget_set_name(setup->task, "insight-ai-model-task");
 const gchar *tasks[] = { "Explain code or errors", "Edit one file", "Project task or automatic checks" };
 for (guint i = 0; i < G_N_ELEMENTS(tasks); i++)
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(setup->task), insight_tr(tasks[i]));
 gtk_box_pack_start(GTK_BOX(panel), setup->task, FALSE, FALSE, 0);
 setup->hint = wizard_label(panel, "");
 gtk_label_set_selectable(GTK_LABEL(setup->hint), TRUE);
 g_signal_connect(setup->task, "changed", G_CALLBACK(model_task_changed), setup);
 gtk_combo_box_set_active(GTK_COMBO_BOX(setup->task), 0);

 GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
 gtk_box_pack_start(GTK_BOX(panel), bar, FALSE, FALSE, 0);
 if (provider == INSIGHT_AI_STRATA)
 {
  GtkWidget *catalog = gtk_link_button_new_with_label(
   "https://github.com/Niko1221/Strata/blob/v0.2.41/docs/MODELS.md",
   insight_tr("Open Strata model catalog"));
  gtk_box_pack_start(GTK_BOX(bar), catalog, FALSE, FALSE, 0);
  model_action_button(bar, dialog, "Prepare Strata Coder…", "insight-ai-model-download", DOWNLOAD_MODEL);
  wizard_label(panel, insight_tr("Use Strata Terminal on this computer to download and start Coder, or choose another pack from the Strata catalog."));
 }
 else
 {
  GtkWidget *suggest = gtk_button_new_with_label(insight_tr("Use suggested ID"));
  gtk_widget_set_name(suggest, "insight-ai-model-suggest");
  g_signal_connect(suggest, "clicked", G_CALLBACK(model_insert_suggestion), setup);
  gtk_box_pack_start(GTK_BOX(bar), suggest, FALSE, FALSE, 0);
  model_action_button(bar, dialog, "Download model", "insight-ai-model-download", DOWNLOAD_MODEL);
 }
 model_action_button(bar, dialog, "Load model", "insight-ai-model-load", LOAD_MODEL);
 return expander;
}
