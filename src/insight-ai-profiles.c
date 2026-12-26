/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Stores AI profiles and shares the selected connection across assistants.
 * RU: Хранит профили ИИ и синхронизирует выбранное подключение в помощниках. */
#include "geany.h"
#include "insight-ai-profiles.h"
#include "insight-ai-ui.h"
#include "main.h"
#include "insight-i18n.h"
#include "insight-help.h"
#include "insight-diff.h"
#include "ui_utils.h"
#include <glib/gstdio.h>
#include <string.h>

typedef struct
{
 gchar *name, *endpoint, *model, *python, *key, *env;
 InsightAiProvider provider;
 gboolean checked, remember;
} Profile;

struct InsightAiProfiles
{
 GtkWidget *combo, *provider, *endpoint, *model, *key, *python;
};

static GPtrArray *profiles;
static GList *bindings;
static guint active;
static gboolean syncing;
static GtkWidget *manager, *tree, *fields[6], *remember, *checked, *notice, *preset;
static GtkListStore *store;

static const struct
{
 const gchar *label, *endpoint, *env, *guide;
} presets[INSIGHT_AI_PROVIDER_COUNT] = {
 [INSIGHT_AI_OPENAI] = { "OpenAI / ChatGPT API", "https://api.openai.com/v1/chat/completions",
  "OPENAI_API_KEY", "https://platform.openai.com/docs/quickstart" },
 [INSIGHT_AI_XAI] = { "xAI / Grok", "https://api.x.ai/v1/chat/completions",
  "XAI_API_KEY", "https://docs.x.ai/developers/quickstart" },
 [INSIGHT_AI_DEEPSEEK] = { "DeepSeek", "https://api.deepseek.com/chat/completions",
  "DEEPSEEK_API_KEY", "https://api-docs.deepseek.com/" },
 [INSIGHT_AI_QWEN] = { "Qwen / Model Studio",
  "https://YOUR_WORKSPACE.ap-southeast-1.maas.aliyuncs.com/compatible-mode/v1/chat/completions",
  "DASHSCOPE_API_KEY", "https://www.alibabacloud.com/help/en/model-studio/qwen-api-via-openai-chat-completions" },
 [INSIGHT_AI_CUSTOM] = { "Custom compatible API", "http://127.0.0.1:8000/v1/chat/completions", "", NULL },
 [INSIGHT_AI_LM_STUDIO] = { "LM Studio", "http://127.0.0.1:1234", "", "https://lmstudio.ai/docs/developer" },
 [INSIGHT_AI_OLLAMA] = { "Ollama", "http://127.0.0.1:11434", "", "https://docs.ollama.com/faq" },
 [INSIGHT_AI_STRATA] = { "Strata", "http://127.0.0.1:8080", "", "https://github.com/Niko1221/Strata" },
};
static const gchar *names[] = { "name", "endpoint", "model", "python", "key", "env" };
static const gsize limits[] = { 128, 2048, 256, 2048, 8192, 128 };

/* EN: Add translated provider presets to combo in the saved order.
 * RU: Добавляет переведённые профили провайдеров в combo в порядке хранения. */
void insight_ai_profiles_populate(GtkWidget *combo)
{
 for (guint i = 0; i < G_N_ELEMENTS(presets); i++)
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), insight_tr(presets[i].label));
}

/* EN: Return the preset selected in combo, or Custom if nothing is selected.
 * RU: Возвращает выбранного провайдера из combo или совместимый API, если ничего не выбрано. */
InsightAiProvider insight_ai_profiles_provider(GtkWidget *combo)
{
 gint value = gtk_combo_box_get_active(GTK_COMBO_BOX(combo));
 return value >= 0 && value < INSIGHT_AI_PROVIDER_COUNT ? value : INSIGHT_AI_CUSTOM;
}

/* EN: Check whether provider is a home-server preset.
 * RU: Проверяет, предназначен ли provider для домашнего сервера. */
static gboolean home_provider(InsightAiProvider provider)
{
 return provider >= INSIGHT_AI_LM_STUDIO && provider < INSIGHT_AI_PROVIDER_COUNT;
}

/* EN: Clear and free the credential string s, if present.
 * RU: Обнуляет и освобождает строку ключа s при её наличии. */
static void secret_free(gchar *s)
{
 if (!s)
  return;
 volatile gchar *bytes = (volatile gchar *)s;
 for (gsize i = 0, length = strlen(s); i < length; i++)
  bytes[i] = 0;
 g_free(s);
}

/* EN: Release Profile data and wipe its credential.
 * RU: Освобождает профиль data и обнуляет его ключ. */
static void profile_free(gpointer data)
{
 Profile *p = data;
 g_free(p->name);
 g_free(p->endpoint);
 g_free(p->model);
 g_free(p->python);
 secret_free(p->key);
 g_free(p->env);
 g_free(p);
}

/* EN: Return the profile store path in the editor configuration directory.
 * RU: Возвращает путь к профилям в каталоге настроек редактора. */
static gchar *path(void)
{
 return g_build_filename(app->configdir, "insight-ai-profiles.conf", NULL);
}

/* EN: Create the default empty OpenAI profile for the current platform.
 * RU: Создаёт начальный пустой профиль OpenAI для текущей платформы. */
static Profile *new_profile(void)
{
 Profile *p = g_new0(Profile, 1);
 p->name = g_strdup("Default");
 p->endpoint = g_strdup(presets[INSIGHT_AI_OPENAI].endpoint);
 p->model = g_strdup("");
 p->env = g_strdup(presets[INSIGHT_AI_OPENAI].env);
 p->key = g_strdup("");
 p->checked = TRUE;
#ifdef G_OS_WIN32
 p->python = g_strdup("python");
#else
 p->python = g_strdup("python3");
#endif
 return p;
}

/* EN: Check that s is valid UTF-8 of no more than n bytes.
 * RU: Проверяет, что s содержит корректный UTF-8 длиной не более n байт. */
static gboolean bounded(const gchar *s, gsize n)
{
 return s && strlen(s) <= n && g_utf8_validate(s, -1, NULL);
}

/* EN: Load the provider from key/group, inferring legacy preset IDs from endpoint.
 * RU: Загружает провайдера из key/group, определяя старые профили по endpoint. */
static InsightAiProvider read_provider(GKeyFile *key, const gchar *group, const gchar *endpoint)
{
 if (g_key_file_has_key(key, group, "provider", NULL))
 {
  gint value = g_key_file_get_integer(key, group, "provider", NULL);
  return value >= 0 && value < INSIGHT_AI_PROVIDER_COUNT ? value : INSIGHT_AI_CUSTOM;
 }
 for (guint i = 0; i < INSIGHT_AI_CUSTOM; i++)
  if (!g_strcmp0(endpoint, presets[i].endpoint))
   return i;
 return INSIGHT_AI_CUSTOM;
}

/* EN: Read group in key, adding a bounded saved profile to profiles if valid.
 * RU: Читает группу group из key и добавляет корректный профиль в profiles. */
static void load_profile(GKeyFile *key, const gchar *group)
{
 Profile *p = new_profile();
 gchar **values[] = { &p->name, &p->endpoint, &p->model, &p->python, &p->key, &p->env };
 gboolean valid = TRUE;
 for (guint i = 0; i < G_N_ELEMENTS(values); i++)
 {
  gchar *value = g_key_file_get_string(key, group, names[i], NULL);
  if (!value)
   continue;
  valid = valid && bounded(value, limits[i]);
  if (i == 4)
   secret_free(*values[i]);
  else
   g_free(*values[i]);
  *values[i] = value;
 }
 p->provider = read_provider(key, group, p->endpoint);
 p->checked = !home_provider(p->provider) && g_key_file_get_boolean(key, group, "checked", NULL);
 p->remember = g_key_file_get_boolean(key, group, "remember-key", NULL);
 if (!p->remember)
 {
  secret_free(p->key);
  p->key = g_strdup("");
 }
 if (valid && *p->name)
  g_ptr_array_add(profiles, p);
 else
  profile_free(p);
}

/* EN: Initialize the shared store once, migrating the legacy assistant settings if needed.
 * RU: Загружает общие профили один раз, при необходимости перенося старые настройки помощника. */
static void init(void)
{
 if (profiles)
  return;
 profiles = g_ptr_array_new_with_free_func(profile_free);
 GKeyFile *key = g_key_file_new();
 gchar *file = path();
 GStatBuf st;
 if (!g_stat(file, &st) && st.st_size <= 512 * 1024 &&
     g_key_file_load_from_file(key, file, G_KEY_FILE_NONE, NULL))
 {
  gint count = MIN(16, g_key_file_get_integer(key, "profiles", "count", NULL));
  for (gint i = 0; i < count; i++)
  {
   gchar *group = g_strdup_printf("profile-%d", i);
   load_profile(key, group);
   g_free(group);
  }
  gint chosen = g_key_file_get_integer(key, "profiles", "active", NULL);
  if (chosen >= 0 && (guint)chosen <= profiles->len)
   active = chosen;
 }
 g_free(file);
 if (!profiles->len)
 {
  Profile *p = new_profile();
  gchar *legacy = g_build_filename(app->configdir, "insight-ai.conf", NULL);
  if (g_key_file_load_from_file(key, legacy, G_KEY_FILE_NONE, NULL))
  {
   p->provider = read_provider(key, "assistant", p->endpoint);
   g_free(p->env);
   p->env = g_strdup(presets[p->provider].env);
   p->checked = !home_provider(p->provider);
   gchar **values[] = { &p->endpoint, &p->model, &p->python };
   for (guint i = 0; i < G_N_ELEMENTS(values); i++)
   {
    gchar *value = g_key_file_get_string(key, "assistant", names[i + 1], NULL);
    if (bounded(value, limits[i + 1]))
    {
     g_free(*values[i]);
     *values[i] = value;
    }
    else
     g_free(value);
   }
  }
  g_free(legacy);
  g_ptr_array_add(profiles, p);
  active = 0;
 }
 g_key_file_unref(key);
}

/* EN: Persist profiles and the active index, reporting write errors in the editor.
 * RU: Сохраняет профили и активный индекс, показывая ошибки записи в редакторе. */
static void save(void)
{
 GKeyFile *key = g_key_file_new();
 g_key_file_set_integer(key, "profiles", "count", profiles->len);
 g_key_file_set_integer(key, "profiles", "active", active);
 for (guint i = 0; i < profiles->len; i++)
 {
  Profile *p = g_ptr_array_index(profiles, i);
  const gchar *values[] = { p->name, p->endpoint, p->model, p->python, p->remember ? p->key : "", p->env };
  gchar *group = g_strdup_printf("profile-%u", i);
  for (guint n = 0; n < G_N_ELEMENTS(values); n++)
   g_key_file_set_string(key, group, names[n], values[n]);
  g_key_file_set_integer(key, group, "provider", p->provider);
  g_key_file_set_boolean(key, group, "checked", p->checked);
  g_key_file_set_boolean(key, group, "remember-key", p->remember);
  g_free(group);
 }
 gsize length;
 gchar *raw = g_key_file_to_data(key, &length, NULL);
 gchar *file = path();
 GFile *target = g_file_new_for_path(file);
 GError *error = NULL;
 if (!g_file_replace_contents(target, raw, length, NULL, FALSE, G_FILE_CREATE_PRIVATE, NULL, NULL, &error))
 {
  ui_set_statusbar(TRUE, "%s", error->message);
  g_clear_error(&error);
 }
 g_object_unref(target);
 secret_free(raw);
 g_free(file);
 g_key_file_unref(key);
}

/* EN: Return the key configured in p or its optional environment value.
 * RU: Возвращает ключ профиля p или значение его необязательной переменной окружения. */
static const gchar *profile_key(Profile *p)
{
 const gchar *env = *p->env ? g_getenv(p->env) : NULL;
 return *p->key ? p->key : (env ? env : "");
}

/* EN: Refresh active markers in the profile manager without replacing editable fields.
 * RU: Обновляет отметки активного профиля в настройках, сохраняя редактируемые поля. */
static void update_profile_markers(void)
{
 if (!store)
  return;
 GtkTreeModel *model = GTK_TREE_MODEL(store);
 GtkTreeIter iter;
 for (gboolean more = gtk_tree_model_get_iter_first(model, &iter); more;
      more = gtk_tree_model_iter_next(model, &iter))
 {
  gint id;
  gtk_tree_model_get(model, &iter, 0, &id, -1);
  gtk_list_store_set(store, &iter, 4, (guint)id == active ? "✓" : "", -1);
 }
 GtkWidget *mode = g_object_get_data(G_OBJECT(manager), "insight-ai-manager-mode");
 gtk_label_set_text(GTK_LABEL(mode), active >= profiles->len ?
  insight_tr("Assistants are comparing checked profiles.") : "");
}

/* EN: Apply the active profile to open assistants without running provider defaults.
 * RU: Применяет активный профиль к открытым помощникам без сброса к настройкам провайдера. */
static void broadcast(void)
{
 syncing = TRUE;
 for (GList *link = bindings; link; link = link->next)
 {
  InsightAiProfiles *b = link->data;
  GtkComboBoxText *combo = GTK_COMBO_BOX_TEXT(b->combo);
  gtk_combo_box_text_remove_all(combo);
  for (guint i = 0; i < profiles->len; i++)
   gtk_combo_box_text_append_text(combo, ((Profile *)g_ptr_array_index(profiles, i))->name);
  gtk_combo_box_text_append_text(combo, insight_tr("Compare checked AI profiles"));
  gtk_combo_box_set_active(GTK_COMBO_BOX(combo), active);
  if (active >= profiles->len)
   continue;
  Profile *p = g_ptr_array_index(profiles, active);
  gtk_combo_box_set_active(GTK_COMBO_BOX(b->provider), p->provider);
  GtkWidget *entries[] = { b->endpoint, b->model, b->key, b->python };
  const gchar *values[] = { p->endpoint, p->model, profile_key(p), p->python };
  for (guint i = 0; i < G_N_ELEMENTS(entries); i++)
   gtk_entry_set_text(GTK_ENTRY(entries[i]), values[i]);
 }
 syncing = FALSE;
 update_profile_markers();
}

/* EN: Select the profile chosen in combo. data is unused during the signal.
 * RU: Активирует профиль, выбранный в combo. Параметр data используется только сигналом. */
static void changed(GtkComboBox *combo, G_GNUC_UNUSED gpointer data)
{
 gint index = gtk_combo_box_get_active(combo);
 if (!syncing && index >= 0 && (guint)index <= profiles->len)
 {
  active = index;
  save();
  broadcast();
 }
}

/* EN: Reset provider-specific fields in data when combo is changed by the user.
 * RU: Обновляет поля подключения data при выборе нового провайдера в combo. */
static void assistant_provider_changed(GtkComboBox *combo, gpointer data)
{
 if (syncing)
  return;
 InsightAiProfiles *b = data;
 InsightAiProvider provider = insight_ai_profiles_provider(GTK_WIDGET(combo));
 const gchar *env = presets[provider].env;
 const gchar *key = *env ? g_getenv(env) : NULL;
 gtk_entry_set_text(GTK_ENTRY(b->endpoint), presets[provider].endpoint);
 gtk_entry_set_text(GTK_ENTRY(b->key), key ? key : "");
}

/* EN: Remove the destroyed assistant binding data from shared synchronization.
 * RU: Удаляет уничтоженную привязку data из общей синхронизации. */
static void binding_free(gpointer data)
{
 bindings = g_list_remove(bindings, data);
 g_free(data);
}
static GtkWidget *wizard_button(void);

/* EN: Add a shared profile selector to box and bind the provider, endpoint, model, key and python fields.
 * RU: Добавляет выбор профиля в box и связывает поля provider, endpoint, model, key и python. */
InsightAiProfiles *insight_ai_profiles_bind(GtkWidget *box, GtkWidget *provider, GtkWidget *endpoint,
 GtkWidget *model, GtkWidget *key, GtkWidget *python)
{
 init();
 InsightAiProfiles *b = g_new0(InsightAiProfiles, 1);
 b->provider = provider;
 b->endpoint = endpoint;
 b->model = model;
 b->key = key;
 b->python = python;
 GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
 b->combo = gtk_combo_box_text_new();
 gtk_widget_set_name(b->combo, "insight-ai-shared-profile");
 GList *renderers = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(b->combo));
 for (GList *cell = renderers; cell; cell = cell->next)
  if (GTK_IS_CELL_RENDERER_TEXT(cell->data))
   g_object_set(cell->data, "ellipsize", PANGO_ELLIPSIZE_END, "width-chars", 1, "max-width-chars", 30, NULL);
 g_list_free(renderers);
 gtk_widget_set_tooltip_text(b->combo, insight_tr("Choose a saved AI connection or compare enabled providers"));
 gtk_box_pack_start(GTK_BOX(row), b->combo, TRUE, TRUE, 0);
 GtkWidget *button = gtk_button_new_with_label(insight_tr("AI Connections…"));
 gtk_widget_set_name(button, "insight-ai-connections");
 g_signal_connect(button, "clicked", G_CALLBACK(insight_ai_profiles_show), NULL);
 gtk_box_pack_start(GTK_BOX(row), button, FALSE, FALSE, 0);
 gtk_box_pack_start(GTK_BOX(row), wizard_button(), FALSE, FALSE, 0);
 gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
 gtk_box_reorder_child(GTK_BOX(box), row, 1);
 bindings = g_list_append(bindings, b);
 g_object_set_data_full(G_OBJECT(row), "insight-ai-profile-binding", b, binding_free);
 g_signal_connect(b->combo, "changed", G_CALLBACK(changed), b);
 g_signal_connect(b->provider, "changed", G_CALLBACK(assistant_provider_changed), b);
 broadcast();
 return b;
}

/* EN: Return whether the shared selector uses comparison. b is retained for existing callers.
 * RU: Проверяет режим сравнения в общем списке. Параметр b сохранён для текущих вызовов. */
gboolean insight_ai_profiles_multiple(G_GNUC_UNUSED InsightAiProfiles *b)
{
 init();
 return active >= profiles->len;
}

/* EN: Store b's visible connection fields in the selected single profile and synchronize other windows.
 * RU: Сохраняет поля подключения b в выбранном профиле и обновляет остальные окна. */
void insight_ai_profiles_save_current(InsightAiProfiles *b)
{
 init();
 if (!b || active >= profiles->len)
  return;
 GtkWidget *entries[] = { b->endpoint, b->model, b->python, b->key };
 for (guint i = 0; i < G_N_ELEMENTS(entries); i++)
 {
  if (!bounded(gtk_entry_get_text(GTK_ENTRY(entries[i])), limits[i + 1]))
  {
   ui_set_statusbar(TRUE, "%s", insight_tr("AI connection fields exceed their size limits"));
   return;
  }
 }
 Profile *p = g_ptr_array_index(profiles, active);
 InsightAiProvider provider = insight_ai_profiles_provider(b->provider);
 if (p->provider != provider)
 {
  p->provider = provider;
  g_free(p->env);
  p->env = g_strdup(presets[provider].env);
 }
 if (home_provider(provider))
  p->checked = FALSE;
 gchar **values[] = { &p->endpoint, &p->model, &p->python };
 for (guint i = 0; i < G_N_ELEMENTS(values); i++)
 {
  g_free(*values[i]);
  *values[i] = g_strdup(gtk_entry_get_text(GTK_ENTRY(entries[i])));
 }
 const gchar *key = gtk_entry_get_text(GTK_ENTRY(b->key));
 const gchar *env = *p->env ? g_getenv(p->env) : NULL;
 if (g_strcmp0(key, profile_key(p)))
 {
  secret_free(p->key);
  p->key = g_strdup(g_strcmp0(key, env) ? key : "");
 }
 save();
 broadcast();
}

#include "insight-ai-profile-settings.inc"
#include "insight-ai-profile-manager.inc"
#include "insight-ai-profile-batch.inc"
