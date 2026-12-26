/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Selects a conversation policy and preserves model-specific turns and recent context.
 * RU: Выбирает режим диалога, сохраняет историю отдельных моделей и последние реплики. */

/* EN: Return the current conversation policy shown by a's selector.
 * RU: Возвращает текущий режим диалога из списка a. */
static InsightAiDialogMode dialog_mode(Assistant *a)
{
 return gtk_combo_box_get_active(GTK_COMBO_BOX(a->dialog_mode));
}

/* EN: Determine whether a is a code-editing conversation from its actual source inputs.
 * RU: Определяет по исходникам, предназначен ли диалог a для правки кода. */
static gboolean dialog_coding_task(Assistant *a)
{
 return a->source_mode || a->base || a->location;
}

/* EN: Read a's optional context limit. Zero leaves detection to the provider helper.
 * RU: Читает заданное в a окно контекста. Ноль включает определение в модуле провайдера. */
static guint dialog_context_tokens(Assistant *a)
{
 guint tokens = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(a->home_context));
 return tokens && insight_ai_provider_id(insight_ai_profiles_provider(a->provider)) ?
  MAX(tokens, 1024) : 0;
}

/* EN: Add the question from turn to a's selectable answer history.
 * RU: Добавляет вопрос из turn в список ответов a. */
static void append_turn_label(Assistant *a, const AiTurn *turn)
{
 gchar *question = g_utf8_substring(turn->question, 0,
  MIN(80, g_utf8_strlen(turn->question, -1)));
 gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(a->turn_list), question);
 g_free(question);
}

/* EN: Clear all of a's in-memory histories when the attached source changes.
 * RU: Очищает все истории a в памяти при изменении приложенного исходника. */
static void clear_turns(Assistant *a)
{
 gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(a->turn_list));
 g_ptr_array_set_size(a->turns, 0);
 if (a->conversations)
  g_hash_table_remove_all(a->conversations);
}

/* EN: Rebuild a's answer selector and transcript from the selected conversation.
 * RU: Перестраивает список ответов и текст a по выбранному диалогу. */
static void show_dialog_turns(Assistant *a)
{
 gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(a->turn_list));
 g_clear_pointer(&a->response, insight_ai_answer_free);
 g_object_set_data(G_OBJECT(a->window), "insight-ai-answer-pool", NULL);
 for (guint i = 0; i < a->turns->len; i++)
  append_turn_label(a, a->turns->pdata[i]);
 if (a->turns->len)
  gtk_combo_box_set_active(GTK_COMBO_BOX(a->turn_list), a->turns->len - 1);
 else
  display_answer(a);
}

/* EN: Switch a's idle dialogue to the displayed profile. Keep the draft and isolate server histories.
 * RU: Переключает свободный диалог a на видимый профиль, сохраняя черновик и изоляцию серверов. */
static void sync_dialog(gpointer data)
{
 Assistant *a = data;
 if (a->busy || a->closed)
  return;
 gint provider = gtk_combo_box_get_active(GTK_COMBO_BOX(a->provider));
 const gchar *endpoint = gtk_entry_get_text(GTK_ENTRY(a->endpoint));
 const gchar *model = gtk_entry_get_text(GTK_ENTRY(a->model));
 gchar *identity;
 if (dialog_mode(a) == INSIGHT_AI_DIALOG_MODEL_HISTORY)
  identity = g_strdup_printf("model\n%d\n%s\n%s", provider, endpoint, model);
 else if (insight_ai_profiles_multiple(a->profiles))
  identity = g_strdup("comparison");
 else
  identity = g_strdup_printf("server\n%d\n%s", provider, endpoint);

 if (!a->conversations)
  a->conversations = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_ptr_array_unref);
 GPtrArray *turns = g_hash_table_lookup(a->conversations, identity);
 if (!turns)
 {
  turns = g_ptr_array_new_with_free_func(turn_free);
  if (g_hash_table_size(a->conversations) >= 32)
  {
   GHashTableIter iter;
   g_hash_table_iter_init(&iter, a->conversations);
   gpointer previous;
   while (g_hash_table_iter_next(&iter, NULL, &previous))
   {
    if (previous != a->turns)
    {
     g_hash_table_iter_remove(&iter);
     break;
    }
   }
  }
  g_hash_table_insert(a->conversations, g_steal_pointer(&identity), turns);
 }
 g_free(identity);
 if (a->turns != turns)
 {
  g_ptr_array_unref(a->turns);
  a->turns = g_ptr_array_ref(turns);
  show_dialog_turns(a);
 }
 else
  controls(a);
}

/* EN: Serialize a's newest complete exchanges within the helper's history limit.
 * RU: Сериализует последние полные реплики a в пределах лимита помощника. */
static gchar *request_history(Assistant *a)
{
 GString *history = g_string_new(NULL);
 static const gchar format[] = "\nUSER: %s\nASSISTANT: %s\n";
 for (guint i = a->turns->len; i > 0; i--)
 {
  AiTurn *turn = a->turns->pdata[i - 1];
  gsize size = strlen(turn->question) + strlen(turn->answer->explanation) + sizeof(format);
  if (history->len + size > 65536)
   break;
  gchar *exchange = g_strdup_printf(format, turn->question, turn->answer->explanation);
  g_string_prepend(history, exchange);
  g_free(exchange);
 }
 return g_string_free(history, FALSE);
}

/* EN: Apply combo's dialogue policy to the assistant in data without sending its draft.
 * RU: Применяет режим combo к помощнику data без отправки черновика. */
static void change_dialog_mode(GtkComboBox *combo, gpointer data)
{
 Assistant *a = data;
 insight_ai_profiles_dialog_mode(a->profiles, gtk_combo_box_get_active(combo), dialog_coding_task(a));
}

/* EN: Add a's policy selector beside its profile and context control to the Connection page settings.
 * RU: Добавляет режим рядом с профилем a и ввод окна контекста на страницу settings. */
static void add_dialog_controls(Assistant *a, GtkWidget *settings)
{
 GtkWidget *profile = insight_ai_ui_find(a->window, "insight-ai-shared-profile");
 a->dialog_mode = gtk_combo_box_text_new();
 gtk_widget_set_name(a->dialog_mode, "insight-ai-dialog-mode");
 const gchar *modes[] = { "Switch all dialogs", "Choose home model for this task", "History per model in this dialog" };
 for (guint i = 0; i < G_N_ELEMENTS(modes); i++)
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(a->dialog_mode), insight_tr(modes[i]));
 gtk_combo_box_set_active(GTK_COMBO_BOX(a->dialog_mode), INSIGHT_AI_DIALOG_SHARED);
 gtk_widget_set_tooltip_text(a->dialog_mode, insight_tr("Choose how AI models and conversations are switched"));
 gtk_box_pack_start(GTK_BOX(gtk_widget_get_parent(profile)), a->dialog_mode, FALSE, FALSE, 0);
 gtk_box_reorder_child(GTK_BOX(gtk_widget_get_parent(profile)), a->dialog_mode, 1);
 g_signal_connect(a->dialog_mode, "changed", G_CALLBACK(change_dialog_mode), a);

 GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
 gtk_box_pack_start(GTK_BOX(settings), row, FALSE, FALSE, 0);
 gtk_box_pack_start(GTK_BOX(row), gtk_label_new(insight_tr("Home context tokens (0 = automatic)")), FALSE, FALSE, 0);
 a->home_context = gtk_spin_button_new_with_range(0, 262144, 1024);
 gtk_widget_set_name(a->home_context, "insight-ai-context-tokens");
 gtk_widget_set_tooltip_text(a->home_context,
  insight_tr("Enter the context window configured on your home server. Recent exchanges fit around the current task."));
 gtk_box_pack_start(GTK_BOX(row), a->home_context, FALSE, FALSE, 0);
 insight_ai_profiles_watch(a->profiles, sync_dialog, a);
 sync_dialog(a);
}
