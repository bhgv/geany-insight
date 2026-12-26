/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Capture the visible connection and context and queue an assistant request.
 * RU: Сохраняет выбранное подключение и видимый контекст и запускает запрос помощника. */

/* EN: Send the assistant from p's visible prompt and selected context. widget is unused.
 * RU: Отправляет запрос видимый в помощнике из p и выбранный контекст. widget не используется. */
static void send_question(G_GNUC_UNUSED GtkWidget *widget,gpointer p)
{
 Assistant *a=p;
 if(a->busy || a->closed)
  return;
 gchar *question=insight_ai_console_prompt(a->question);
 gboolean automatic=!g_strcmp0(gtk_combo_box_get_active_id(GTK_COMBO_BOX(a->run_mode)), "automatic");
 if (!insight_ai_profiles_home_route(a->profiles, automatic || dialog_coding_task(a)))
 {
  status(a, "Add a home AI profile before using task-based selection.");
  g_free(question);
  return;
 }
 sync_dialog(a);
 const gchar *model=gtk_entry_get_text(GTK_ENTRY(a->model));
 if((automatic || a->experiment_variants>1) && insight_ai_profiles_multiple(a->profiles))
 {
  status(a,"Select a single AI profile before running automatic checks or generating experiment variants.");
  g_free(question);
  return;
 }
 if(!*question || (!*model && !insight_ai_profiles_multiple(a->profiles)))
 {
  status(a,"Enter a model ID and a question first.");
  g_free(question);
  return;
 }
 if(automatic)
 {
  start_automatic(a,question);
  g_free(question);
  return;
 }
 if(!prompt_record(a,question))
 {
  g_free(question);
  return;
 }
 Request *r=g_new0(Request,1);
 r->endpoint=g_strdup(gtk_entry_get_text(GTK_ENTRY(a->endpoint)));
 r->model=g_strdup(model);
 r->provider=insight_ai_profiles_provider(a->provider);
 r->python=g_strdup(gtk_entry_get_text(GTK_ENTRY(a->python)));
 r->key=g_strdup(gtk_entry_get_text(GTK_ENTRY(a->key)));
 r->question=question;
 r->context=text(a->context);
 r->base=g_strdup(a->base ? a->base:"");
 r->location=g_strdup(a->location ? a->location:"");
 r->history=request_history(a);
 r->context_tokens=dialog_context_tokens(a);
 r->attachments=attachment_manifest(a);
 r->source_files=a->source_mode!=0;
 r->include_editor_help=!g_strcmp0(a->scope,"program-help");
 r->variant_count=a->experiment_variants;
 if(a->source_mode==INSIGHT_AI_EDIT_PROJECT)
 {
  gchar *root=app->project ? project_get_base_path():NULL;
  gboolean same=app->project && !g_strcmp0(a->project_file,app->project->file_name) &&
   !g_strcmp0(a->project_root,root);
  g_free(root);
  GError *error=NULL;
  if(same && a->location)
  {
   g_free(r->location);
   r->location=insight_ai_workspace_relative(a->project_root,a->location);
  }
  if(same)
   r->workspace = a->workspace_experiment ?
    insight_ai_workspace_experiment(a->workspace_root,a->workspace_directory,a->workspace_experiment,&error) :
    insight_ai_workspace_capture(a->project_root,a->location,&error);
  if(!r->workspace)
  {
   status(a,error ? error->message:"The project changed. Open the generator again for the current project.");
   g_clear_error(&error);
   request_free(r);
   return;
  }
 }
 r->helper=g_build_filename(app->datadir,"insight","tools","ai_client.py",NULL);
 insight_ai_console_set_prompt(a->question,"");
 save_settings(a);
 insight_ai_answer_free(a->response);
 a->response=NULL;
 if(a->search_results) insight_ai_search_results_show(a->search_results,NULL,NULL);
 gtk_combo_box_set_active(GTK_COMBO_BOX(a->turn_list),-1);
 gtk_entry_set_text(GTK_ENTRY(a->command),"");
 a->busy=TRUE;
 a->cancel=g_cancellable_new();
 status(a,r->source_files ? "Requesting source files for review…" :
  "Sending the displayed console context and attached code to the selected API…");
 controls(a);
 GTask *task=g_task_new(a->window,a->cancel,done,NULL);
 g_task_set_task_data(task,r,request_free);
 InsightAiRequest request={r->endpoint,r->model,r->key,r->question,r->context,r->base,
  r->history,r->location ? r->location:"",r->attachments,r->source_files,r->workspace,r->provider,INSIGHT_AI_CHAT,r->include_editor_help,r->context_tokens};
 if(r->variant_count>1 || !insight_ai_profiles_dispatch(a->profiles,task,&request,&r->answer))
  g_task_run_in_thread(task,worker);
 g_object_unref(task);
}
/* EN: Send the prompt in data on Ctrl+Enter. widget is unused; event supplies the key.
 * RU: Отправляет запрос из data по Ctrl+Enter. widget не используется; event содержит клавишу. */
static gboolean console_key(G_GNUC_UNUSED GtkWidget *widget, GdkEventKey *event, gpointer data)
{
 if (!(event->state & GDK_CONTROL_MASK) ||
     (event->keyval != GDK_KEY_Return && event->keyval != GDK_KEY_KP_Enter))
  return FALSE;
 send_question(NULL, data);
 return TRUE;
}

/* EN: Cancel the active request in assistant p. widget is unused.
 * RU: Отменяет активный запрос помощника p. widget не используется. */
static void stop(G_GNUC_UNUSED GtkWidget *widget, gpointer p)
{
 Assistant *a = p;
 if (a->cancel)
  g_cancellable_cancel(a->cancel);
}
