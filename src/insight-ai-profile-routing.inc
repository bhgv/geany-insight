/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Synchronizes shared assistant profiles and selects explicitly configured home models by task.
 * RU: Синхронизирует общие профили и выбирает настроенную домашнюю модель по задаче. */

/* EN: Return whether index is a configured home model with a directly selected upstream.
 * RU: Проверяет, задана ли в index домашняя модель с явно выбранным сервером. */
static gboolean direct_home(guint index)
{
 if (index >= profiles->len)
  return FALSE;
 Profile *p = profiles->pdata[index];
 return home_provider(p->provider) && p->provider != INSIGHT_AI_GEANY_SHARE &&
  *p->endpoint && *p->model;
}

/* EN: Return whether model identifies a known code-specialized family.
 * RU: Проверяет, относится ли model к известному семейству моделей для кода. */
static gboolean coder_model(const gchar *model)
{
 gchar *name = g_ascii_strdown(model, -1);
 gboolean coder = strstr(name, "coder") || strstr(name, "codestral") ||
  strstr(name, "devstral") || strstr(name, "codellama") || strstr(name, "codegemma");
 g_free(name);
 return coder;
}

/* EN: Return endpoint's base length, ignoring accepted chat and base URL suffixes.
 * RU: Возвращает длину базового адреса endpoint без допустимых суффиксов API. */
static gsize home_base_length(const gchar *endpoint)
{
 gsize length = strlen(endpoint);
 while (length && endpoint[length - 1] == '/')
  length--;
 const gchar *suffixes[] = { "/v1/chat/completions", "/v1" };
 for (guint i = 0; i < G_N_ELEMENTS(suffixes); i++)
 {
  gsize suffix = strlen(suffixes[i]);
  if (length >= suffix && !memcmp(endpoint + length - suffix, suffixes[i], suffix))
   return length - suffix;
 }
 return length;
}

/* EN: Check whether left and right point to the same API base.
 * RU: Проверяет, указывают ли left и right на одну базу API. */
static gboolean same_home_endpoint(const gchar *left, const gchar *right)
{
 gsize length = home_base_length(left);
 return length == home_base_length(right) && !memcmp(left, right, length);
}

/* EN: Resolve b's task to a saved home profile. Prefer a coding model on the chosen server.
 * RU: Выбирает домашний профиль для задачи b, предпочитая модель для кода на выбранном сервере. */
static guint route_task(InsightAiProfiles *b)
{
 guint base = direct_home(b->selected) ? b->selected : active;
 if (!direct_home(base))
 {
  for (base = 0; base < profiles->len && !direct_home(base); base++)
   continue;
 }
 if (!direct_home(base) || !b->coding)
  return base;
 Profile *preferred = profiles->pdata[base];
 if (coder_model(preferred->model))
  return base;
 for (guint i = 0; i < profiles->len; i++)
 {
  Profile *candidate = profiles->pdata[i];
  if (direct_home(i) && candidate->provider == preferred->provider &&
      same_home_endpoint(candidate->endpoint, preferred->endpoint) && coder_model(candidate->model))
   return i;
 }
 return base;
}

/* EN: Fill b's profile selector and connection fields. The caller suppresses selector signals.
 * RU: Заполняет список и поля подключения b. Вызывающий код подавляет сигналы списка. */
static void fill_binding(InsightAiProfiles *b)
{
 GtkComboBoxText *combo = GTK_COMBO_BOX_TEXT(b->combo);
 gtk_combo_box_text_remove_all(combo);
 for (guint i = 0; i < profiles->len; i++)
  gtk_combo_box_text_append_text(combo, ((Profile *)profiles->pdata[i])->name);
 if (b->mode == INSIGHT_AI_DIALOG_SHARED)
  gtk_combo_box_text_append_text(combo, insight_tr("Compare checked AI profiles"));

 guint index = active;
 if (b->mode == INSIGHT_AI_DIALOG_MODEL_HISTORY)
  index = b->selected;
 else if (b->mode == INSIGHT_AI_DIALOG_HOME_TASK)
  index = route_task(b);
 gtk_combo_box_set_active(GTK_COMBO_BOX(combo),
  index < profiles->len || b->mode == INSIGHT_AI_DIALOG_SHARED ? (gint)index : -1);
 gtk_widget_set_sensitive(b->combo, b->mode != INSIGHT_AI_DIALOG_HOME_TASK);
 GtkWidget *entries[] = { b->endpoint, b->model, b->key, b->python };
 for (guint i = 0; i < G_N_ELEMENTS(entries); i++)
  gtk_editable_set_editable(GTK_EDITABLE(entries[i]), b->mode != INSIGHT_AI_DIALOG_HOME_TASK);
 gtk_widget_set_sensitive(b->provider, b->mode != INSIGHT_AI_DIALOG_HOME_TASK);
 if (index >= profiles->len && b->mode == INSIGHT_AI_DIALOG_SHARED)
  return;
 Profile *p = index < profiles->len ? profiles->pdata[index] : NULL;
 gtk_combo_box_set_active(GTK_COMBO_BOX(b->provider), p ? (gint)p->provider : -1);
 const gchar *values[] = { p ? p->endpoint : "", p ? p->model : "",
  p ? profile_key(p) : "", p ? p->python : "" };
 for (guint i = 0; i < G_N_ELEMENTS(entries); i++)
  gtk_entry_set_text(GTK_ENTRY(entries[i]), values[i]);
}

/* EN: Refresh every assistant from its selected profile and then notify its conversation.
 * RU: Обновляет выбранные профили помощников, затем уведомляет их диалоги. */
static void broadcast(void)
{
 syncing = TRUE;
 for (GList *link = bindings; link; link = link->next)
  fill_binding(link->data);
 syncing = FALSE;
 for (GList *link = bindings; link; link = link->next)
 {
  InsightAiProfiles *b = link->data;
  if (b->notify)
   b->notify(b->notify_data);
 }
 update_profile_markers();
}

/* EN: Handle combo changes from b. Shared selection updates all shared assistants.
 * RU: Обрабатывает выбор combo из b. Общий выбор обновляет все общие диалоги. */
static void changed(GtkComboBox *combo, gpointer data)
{
 InsightAiProfiles *b = data;
 gint index = gtk_combo_box_get_active(combo);
 if (syncing || index < 0 || (guint)index > profiles->len)
  return;
 if (b->mode == INSIGHT_AI_DIALOG_MODEL_HISTORY)
 {
  b->selected = index;
  syncing = TRUE;
  fill_binding(b);
  syncing = FALSE;
  if (b->notify)
   b->notify(b->notify_data);
 }
 else if (b->mode == INSIGHT_AI_DIALOG_SHARED)
 {
  active = index;
  save();
  broadcast();
 }
}

/* EN: Set notify and data for profile changes in binding, with the same lifetime as the binding.
 * RU: Назначает notify и data для изменений binding на срок жизни этой привязки. */
void insight_ai_profiles_watch(InsightAiProfiles *binding, void (*notify)(gpointer), gpointer data)
{
 binding->notify = notify;
 binding->notify_data = data;
}

/* EN: Change the routing policy for binding; coding indicates an editing task.
 * RU: Меняет режим выбора модели для binding. coding указывает на задачу редактирования. */
void insight_ai_profiles_dialog_mode(InsightAiProfiles *binding, InsightAiDialogMode mode, gboolean coding)
{
 if (binding->mode == INSIGHT_AI_DIALOG_SHARED || mode == INSIGHT_AI_DIALOG_MODEL_HISTORY)
 {
  gint current = gtk_combo_box_get_active(GTK_COMBO_BOX(binding->combo));
  binding->selected = current >= 0 && (guint)current < profiles->len ? (guint)current : G_MAXUINT;
 }
 binding->mode = mode;
 binding->coding = coding;
 syncing = TRUE;
 fill_binding(binding);
 syncing = FALSE;
 if (binding->notify)
  binding->notify(binding->notify_data);
}

/* EN: Resolve the selected task before sending. Return false when auto mode has no suitable home profile.
 * RU: Учитывает задачу перед отправкой. Возвращает false, если домашний профиль не найден. */
gboolean insight_ai_profiles_home_route(InsightAiProfiles *binding, gboolean coding)
{
 if (binding->mode != INSIGHT_AI_DIALOG_HOME_TASK)
  return TRUE;
 guint previous = route_task(binding);
 binding->coding = coding;
 guint selected = route_task(binding);
 if (selected != previous)
 {
  syncing = TRUE;
  fill_binding(binding);
  syncing = FALSE;
 }
 return direct_home(selected);
}
