/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Detect a same-computer chat model at startup without replacing an explicit AI profile.
 * RU: Ищет модель на том же компьютере при запуске, сохраняя настроенный профиль ИИ. */

/* EN: Return whether the only profile is still the untouched default, including visible assistant fields.
 * RU: Проверяет, остался ли единственный начальный профиль без изменений, включая поля в помощниках. */
static gboolean discover_allowed(void)
{
 if (profiles->len != 1 || active != 0 || manager || wizards_open)
  return FALSE;
 Profile *p = profiles->pdata[0];
 if (p->provider != INSIGHT_AI_OPENAI || *p->model || *p->key ||
     strcmp(p->name, "Default") || strcmp(p->endpoint, presets[INSIGHT_AI_OPENAI].endpoint) ||
     strcmp(p->env, presets[INSIGHT_AI_OPENAI].env))
  return FALSE;
 for (GList *link = bindings; link; link = link->next)
 {
  InsightAiProfiles *b = link->data;
  if (insight_ai_profiles_provider(b->provider) != p->provider ||
      *gtk_entry_get_text(GTK_ENTRY(b->model)) ||
      strcmp(gtk_entry_get_text(GTK_ENTRY(b->endpoint)), p->endpoint) ||
      strcmp(gtk_entry_get_text(GTK_ENTRY(b->key)), profile_key(p)) ||
      strcmp(gtk_entry_get_text(GTK_ENTRY(b->python)), p->python))
   return FALSE;
 }
 return TRUE;
}

typedef struct
{
 gchar *python, *helper;
} Discovery;

/* EN: Release the interpreter and helper paths owned by data.
 * RU: Освобождает пути к интерпретатору и помощнику из data. */
static void discovery_free(gpointer data)
{
 Discovery *job = data;
 g_free(job->python);
 g_free(job->helper);
 g_free(job);
}

/* EN: Scan the local provider API from data and return an optional result to task.
 * cancel can interrupt the helper. object is unused.
 * RU: Ищет API домашней модели из data и возвращает возможный результат в task.
 * cancel может остановить помощника. object не используется. */
static void discovery_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
 Discovery *job = data;
 InsightAiRequest request = { .connection_operation = INSIGHT_AI_DISCOVER_LOCAL };
 InsightAiAnswer *answer = insight_ai_request(job->python, job->helper, &request, cancel, NULL);
 g_task_return_pointer(task, answer, (GDestroyNotify)insight_ai_answer_free);
}

/* EN: Activate a discovered result if settings are still untouched. object and data are unused.
 * RU: Выбирает найденную модель из result, если настройки ещё не изменены. object и data не используются. */
static void discovery_done(G_GNUC_UNUSED GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
 InsightAiAnswer *answer = g_task_propagate_pointer(G_TASK(result), NULL);
 if (answer && discover_allowed())
 {
  gchar **match = g_strsplit(answer->explanation, "\n", 2);
  for (guint i = INSIGHT_AI_LM_STUDIO; i <= INSIGHT_AI_STRATA; i++)
  {
   if (g_strcmp0(match[0], insight_ai_provider_id(i)) || !bounded(match[1], limits[2]) || !*match[1])
    continue;
   Profile *p = profiles->pdata[0];
   p->provider = i;
   p->checked = FALSE;
   g_free(p->name);
   g_free(p->endpoint);
   g_free(p->model);
   g_free(p->env);
   p->name = g_strdup(presets[i].label);
   p->endpoint = g_strdup(presets[i].endpoint);
   p->model = g_strdup(match[1]);
   p->env = g_strdup("");
   save();
   broadcast();
   ui_set_statusbar(FALSE, insight_tr("Local AI model selected: %s (%s)."), p->model, p->name);
   break;
  }
  g_strfreev(match);
 }
 insight_ai_answer_free(answer);
}

/* EN: Start a one-time loopback API discovery after editor startup if no profile has been configured.
 * RU: Один раз проверяет локальные адреса при запуске редактора, если профиль ещё не настроен. */
void insight_ai_profiles_discover(void)
{
 init();
 if (!discover_allowed())
  return;
 Profile *p = profiles->pdata[0];
 gchar *python = g_find_program_in_path(p->python);
 if (!python)
  return;
 Discovery *job = g_new0(Discovery, 1);
 job->python = python;
 job->helper = g_build_filename(app->datadir, "insight", "tools", "ai_client.py", NULL);
 GTask *task = g_task_new(NULL, NULL, discovery_done, NULL);
 g_task_set_task_data(task, job, discovery_free);
 g_task_run_in_thread(task, discovery_worker);
 g_object_unref(task);
}
