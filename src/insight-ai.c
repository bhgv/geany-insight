/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Console and embedded AI assistants.
 * RU: Консольные и встроенные помощники ИИ. */
#include "geany.h"
#include "insight-ai.h"
#include "insight-ai-search.h"
#include "insight-ai-search-results.h"
#include "insight-ai-workspace.h"
#include "insight-ai-changes.h"
#include "insight-ai-actions.h"
#include "editor.h"
#include "insight-ai-ui.h"
#include "insight-compare-ui.h"
#include "insight-ai-console.h"
#include <gdk/gdkkeysyms.h>
#include "insight-appearance.h"
#include "project.h"
#include "utils.h"
#include "../insight/desktop/ai_edit_session.h"
#include "insight-diff.h"
#include "insight-help.h"
#include "insight-ai-profiles.h"
#include "insight-i18n.h"
#include "app.h"
#include "document.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "../insight/desktop/ai_client.h"
#include <string.h>
#include <glib/gstdio.h>
#define SEND(s,m,w,l) scintilla_send_message(s,m,w,l)
#define STATE "insight-ai-state"
typedef struct { GtkWidget *window,*provider,*endpoint,*model,*key,*python,*context,*question,*answer,*command,*status,*send,*stop,*attach,*review,*insert;GtkWidget *owner;InsightAiInsert insert_cb;gpointer insert_data;gchar *base,*location;guint document;GString *history;InsightAiAnswer *response;GCancellable *cancel;gboolean busy,closed;GtkWidget *container,*attachments,*received,*turn_list,*file_add,*file_clear,*file_save;GPtrArray *files,*turns;InsightAiProfiles *profiles;GtkWidget *prompt_tools,*prompt_list,*frequent[4],*options,*prompt_page;gboolean prompt_sync;GPtrArray *prompts;gchar *prompt_path,*scope;
 InsightAiSourceMode source_mode;
 gboolean search_only;
 GtkWidget *search_results;
 gchar *project_file, *project_root;
} Assistant;
typedef struct { gchar *endpoint,*model,*key,*python,*helper,*question,*context,*base,*history,*location,*attachments,*workspace;InsightAiAnswer *answer;gboolean source_files; } Request;
typedef struct { GtkWidget *assistant;guint id;gchar *base,*location,*question; } Edit;
static gboolean initialized;
typedef InsightAiPrompt Prompt;
static GList *terminal_assistants;
static gboolean prompt_record(Assistant *,const gchar *);
static const gchar *active_question(Assistant *);
static GtkWindow *assistant_parent(Assistant *a) { return a->container ? GTK_WINDOW(gtk_widget_get_toplevel(a->container)):GTK_WINDOW(a->window); }
static gchar *text(GtkWidget *view) { GtkTextBuffer *b=gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));GtkTextIter a,z;gtk_text_buffer_get_bounds(b,&a,&z);return gtk_text_buffer_get_text(b,&a,&z,TRUE); }
static void set_text(GtkWidget *view,const gchar *s) { gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)),s ? s:"",-1); }
static gchar *settings_path(void) { return g_build_filename(app->configdir,"insight-ai.conf",NULL); }
static void status(Assistant *a,const gchar *s) { gtk_label_set_text(GTK_LABEL(a->status),insight_tr(s)); }
static void controls(Assistant *a) { if(a->answer) gtk_text_view_set_editable(GTK_TEXT_VIEW(a->answer),!a->busy); if(a->prompt_tools) gtk_widget_set_sensitive(a->prompt_tools,!a->busy); if(a->file_add) { gtk_widget_set_sensitive(a->file_add,!a->busy);gtk_widget_set_sensitive(a->file_clear,!a->busy);gtk_widget_set_sensitive(a->file_save,!a->search_only && !a->busy && a->response && a->response->files && a->response->files->len);gtk_widget_set_sensitive(a->turn_list,!a->busy); } gtk_widget_set_sensitive(a->send,!a->busy);gtk_widget_set_sensitive(a->stop,a->busy);gtk_widget_set_sensitive(a->attach,!a->busy);gtk_widget_set_sensitive(a->review,!a->busy && a->base && a->response && a->response->has_replacement);gtk_widget_set_sensitive(a->insert,!a->busy && a->response && insight_ai_command_valid(a->response->command) && a->owner && a->insert_cb);g_object_set_data(G_OBJECT(a->window),"insight-ai-busy",GINT_TO_POINTER(a->busy));if(a->container) g_object_set_data(G_OBJECT(a->container),"insight-ai-busy",GINT_TO_POINTER(a->busy)); }
/* EN: Release request p, including the credential and project manifest.
 * RU: Освобождает запрос p, включая ключ подключения и список проекта. */
static void request_free(gpointer p)
{
 Request *r=p;
 if(r->key)
  memset(r->key,0,strlen(r->key));
 g_free(r->endpoint);
 g_free(r->model);
 g_free(r->key);
 g_free(r->python);
 g_free(r->helper);
 g_free(r->question);
 g_free(r->context);
 g_free(r->base);
 g_free(r->history);
 g_free(r->location);
 g_free(r->attachments);
 g_free(r->workspace);
 insight_ai_answer_free(r->answer);
 g_free(r);
}
/* EN: Release the assistant from p after its window and requests finish.
 * RU: Освобождает помощник из p после закрытия окна и завершения запросов. */
static void assistant_free(gpointer p)
{
 Assistant *a=p;
 terminal_assistants=g_list_remove(terminal_assistants,a);
 if(a->owner)
  g_object_remove_weak_pointer(G_OBJECT(a->owner),(gpointer *)&a->owner);
 g_clear_object(&a->cancel);
 if(a->prompts)
  g_ptr_array_unref(a->prompts);
 g_free(a->prompt_path);
 g_free(a->scope);
 g_free(a->base);
 g_free(a->location);
 g_free(a->project_file);
 g_free(a->project_root);
 g_string_free(a->history,TRUE);
 g_ptr_array_unref(a->files);
 g_ptr_array_unref(a->turns);
 insight_ai_answer_free(a->response);
 g_free(a);
}
static void destroyed(GtkWidget *widget,gpointer p) { (void)widget;Assistant *a=p;a->closed=TRUE;terminal_assistants=g_list_remove(terminal_assistants,a);g_object_set_data(G_OBJECT(widget),"insight-ai-closed",GINT_TO_POINTER(1));if(a->cancel) g_cancellable_cancel(a->cancel); }
/* EN: Send request p in task with cancel. object is unused.
 * RU: Отправляет запрос p из task с отменой cancel. object не используется. */
static void worker(GTask *task,G_GNUC_UNUSED gpointer object,gpointer p,GCancellable *cancel)
{
 Request *r=p;
 InsightAiRequest request={r->endpoint,r->model,r->key,r->question,r->context,r->base,
  r->history,r->location ? r->location:"",r->attachments,r->source_files,r->workspace};
 GError *error=NULL;
 r->answer=insight_ai_request(r->python,r->helper,&request,cancel,&error);
 if(r->answer)
  g_task_return_boolean(task,TRUE);
 else
  g_task_return_error(task,error);
}
typedef struct { gchar *question;InsightAiAnswer *answer; } AiTurn;
static void turn_free(gpointer p) { AiTurn *t=p;g_free(t->question);insight_ai_answer_free(t->answer);g_free(t); }
/* EN: Return an owned copy of source for assistant history, including file edit digests.
 * RU: Возвращает копию source для истории помощника, включая хеши правок файлов. */
static InsightAiAnswer *answer_copy(const InsightAiAnswer *source)
{
 InsightAiAnswer *answer=g_new0(InsightAiAnswer,1);
 answer->explanation=g_strdup(source->explanation);
 answer->command=g_strdup(source->command);
 answer->replacement=g_strdup(source->replacement);
 answer->has_replacement=source->has_replacement;
 answer->operation=g_strdup(source->operation);
 answer->files=g_ptr_array_new_with_free_func(insight_ai_file_free);
 for(guint i=0;source->files && i<source->files->len;i++)
 {
  const InsightAiFile *file=g_ptr_array_index(source->files,i);
  InsightAiFile *copy=g_new0(InsightAiFile,1);
  copy->name=g_strdup(file->name);
  copy->mime=g_strdup(file->mime);
  copy->base_sha256=g_strdup(file->base_sha256);
  copy->data=g_bytes_ref(file->data);
  g_ptr_array_add(answer->files,copy);
 }
 return answer;
}
static void display_answer(Assistant *a) {
 GString *conversation=g_string_new(NULL);gint selected=gtk_combo_box_get_active(GTK_COMBO_BOX(a->turn_list));for(gint i=0;i<=selected && i<(gint)a->turns->len;i++) { AiTurn *turn=g_ptr_array_index(a->turns,i);g_string_append_printf(conversation,"You: %s\nAi: %s\n\n",turn->question,turn->answer->explanation); }if(!conversation->len && a->response) g_string_append(conversation,a->response->explanation);insight_ai_console_transcript(a->answer,conversation->str);g_string_free(conversation,TRUE);gtk_entry_set_text(GTK_ENTRY(a->command),a->response && a->response->command ? a->response->command:"");gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(a->received));
 if(a->response && a->response->files) for(guint i=0;i<a->response->files->len;i++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(a->received),((InsightAiFile *)g_ptr_array_index(a->response->files,i))->name);
 gtk_combo_box_set_active(GTK_COMBO_BOX(a->received),0);
 if(a->search_results) insight_ai_search_results_show(a->search_results,a->response ? a->response->operation:NULL,active_question(a));
 controls(a);
}
static void turn_selected(GtkComboBox *combo,gpointer data) {
 Assistant *a=data;gint n=gtk_combo_box_get_active(combo);if(a->busy || n<0 || (guint)n>=a->turns->len) return;insight_ai_answer_free(a->response);a->response=answer_copy(((AiTurn *)g_ptr_array_index(a->turns,n))->answer);display_answer(a);
}
static void clear_turns(Assistant *a) { gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(a->turn_list));g_ptr_array_set_size(a->turns,0); }
static gchar *attachment_manifest(Assistant *a) {
 GKeyFile *key=g_key_file_new();for(guint i=0;i<a->files->len;i++) { InsightAiFile *f=g_ptr_array_index(a->files,i);gsize n;const guchar *raw=g_bytes_get_data(f->data,&n);gchar *group=g_strdup_printf("attachment-%u",i),*encoded=g_base64_encode(raw,n);g_key_file_set_string(key,group,"name",f->name);g_key_file_set_string(key,group,"mime",f->mime);g_key_file_set_string(key,group,"data",encoded);g_free(group);g_free(encoded); }gchar *result=a->files->len ? g_key_file_to_data(key,NULL,NULL):g_strdup("");g_key_file_unref(key);return result;
}
static void files_label(Assistant *a) {
 GString *label=g_string_new(NULL);for(guint i=0;i<a->files->len;i++) { InsightAiFile *f=g_ptr_array_index(a->files,i);gsize n=g_bytes_get_size(f->data);g_string_append_printf(label,"%s%s (%"G_GSIZE_FORMAT" B)",i ? "\n":"",f->name,n); }if(!a->files->len) g_string_append(label,insight_tr("No file attachments"));gtk_label_set_text(GTK_LABEL(a->attachments),label->str);g_string_free(label,TRUE);
}
static void attach_files(GtkWidget *widget,gpointer data) {
 (void)widget;Assistant *a=data;if(a->busy) return;GtkWidget *d=gtk_file_chooser_dialog_new(insight_tr("Attach files, images or archives"),assistant_parent(a),GTK_FILE_CHOOSER_ACTION_OPEN,insight_tr("Cancel"),GTK_RESPONSE_CANCEL,insight_tr("Attach"),GTK_RESPONSE_ACCEPT,NULL);gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(d),TRUE);
 if(gtk_dialog_run(GTK_DIALOG(d))==GTK_RESPONSE_ACCEPT) { GSList *paths=gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(d));gsize total=0;for(guint i=0;i<a->files->len;i++) total+=g_bytes_get_size(((InsightAiFile *)g_ptr_array_index(a->files,i))->data);
  for(GSList *p=paths;p;p=p->next) { GError *error=NULL;GFile *file=g_file_new_for_path(p->data);GFileInfo *info=g_file_query_info(file,G_FILE_ATTRIBUTE_STANDARD_TYPE","G_FILE_ATTRIBUTE_STANDARD_SIZE,G_FILE_QUERY_INFO_NONE,NULL,&error);gchar *name=g_path_get_basename(p->data);
   gboolean valid=info && g_file_info_get_file_type(info)==G_FILE_TYPE_REGULAR && g_file_info_get_size(info)<=524288 && a->files->len<4 && total+(gsize)g_file_info_get_size(info)<=524288 && strlen(name)<=120 && !strpbrk(name,"/\\:\r\n") && g_utf8_validate(name,-1,NULL);
   if(valid) { GFileInputStream *in=g_file_read(file,NULL,&error);GByteArray *bytes=g_byte_array_new();guchar buffer[8192];if(in) { for(;;) { gssize n=g_input_stream_read(G_INPUT_STREAM(in),buffer,sizeof buffer,NULL,&error);if(n<=0) break;if(bytes->len+(gsize)n+total>524288) { g_set_error_literal(&error,G_IO_ERROR,G_IO_ERROR_NO_SPACE,"Attachments exceed 512 KiB");break; }g_byte_array_append(bytes,buffer,n); }g_object_unref(in); }
    if(in && !error) { InsightAiFile *f=g_new0(InsightAiFile,1);f->name=g_strdup(name);gboolean uncertain;gchar *type=g_content_type_guess(name,bytes->data,bytes->len,&uncertain);f->mime=type ? g_content_type_get_mime_type(type):NULL;g_free(type);if(!f->mime) f->mime=g_strdup("application/octet-stream");total+=bytes->len;f->data=g_byte_array_free_to_bytes(bytes);bytes=NULL;g_ptr_array_add(a->files,f); }if(bytes) g_byte_array_unref(bytes);
   }else if(!error) g_set_error_literal(&error,G_IO_ERROR,G_IO_ERROR_INVALID_ARGUMENT,"Attach up to four regular files, 512 KiB total, with simple basenames");
   if(error) { status(a,error->message);g_clear_error(&error); }g_free(name);g_clear_object(&info);g_object_unref(file);
  }g_slist_free_full(paths,g_free);files_label(a);
 }gtk_widget_destroy(d);
}
static void clear_files(GtkWidget *widget,gpointer data) { (void)widget;Assistant *a=data;if(a->busy) return;g_ptr_array_set_size(a->files,0);files_label(a); }
static void save_received(GtkWidget *widget,gpointer data) {
 (void)widget;Assistant *a=data;gint n=gtk_combo_box_get_active(GTK_COMBO_BOX(a->received));if(a->busy || !a->response || !a->response->files || n<0 || (guint)n>=a->response->files->len) return;InsightAiFile *f=g_ptr_array_index(a->response->files,n);
 GtkWidget *d=gtk_file_chooser_dialog_new(insight_tr("Save received attachment"),assistant_parent(a),GTK_FILE_CHOOSER_ACTION_SAVE,insight_tr("Cancel"),GTK_RESPONSE_CANCEL,insight_tr("Save"),GTK_RESPONSE_ACCEPT,NULL);gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(d),TRUE);gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d),f->name);
 if(gtk_dialog_run(GTK_DIALOG(d))==GTK_RESPONSE_ACCEPT) { gchar *path=gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));GFile *target=g_file_new_for_path(path);gsize size;const gchar *raw=g_bytes_get_data(f->data,&size);GError *error=NULL;if(!g_file_replace_contents(target,raw ? raw:"",size,NULL,FALSE,G_FILE_CREATE_PRIVATE,NULL,NULL,&error)) { status(a,error->message);g_clear_error(&error); }else status(a,"Attachment saved. Files are never opened or executed automatically.");g_object_unref(target);g_free(path); }gtk_widget_destroy(d);
}
static void answer_in_help(GtkWidget *,gpointer);
static void move_widget(GtkWidget *widget,GtkWidget *box) { g_object_ref(widget);gtk_container_remove(GTK_CONTAINER(gtk_widget_get_parent(widget)),widget);gtk_box_pack_start(GTK_BOX(box),widget,FALSE,FALSE,0);g_object_unref(widget); }
/* EN: Display the reply delivered in result for object. data is unused.
 * RU: Показывает ответ result для object. data не используется. */
static void done(GObject *object,GAsyncResult *result,gpointer data) { (void)data;Assistant *a=g_object_get_data(object,STATE);Request *r=g_task_get_task_data(G_TASK(result));GError *e=NULL;gboolean ok=g_task_propagate_boolean(G_TASK(result),&e);if(a->closed) { g_clear_error(&e);return; }a->busy=FALSE;g_clear_object(&a->cancel);if(!ok) { gchar *draft=insight_ai_console_prompt(a->question);if(!*draft) insight_ai_console_set_prompt(a->question,r->question);g_free(draft);status(a,e->message);g_clear_error(&e);controls(a);return; }insight_ai_answer_free(a->response);a->response=r->answer;r->answer=NULL;AiTurn *turn=g_new0(AiTurn,1);turn->question=g_strdup(r->question);turn->answer=answer_copy(a->response);if(a->turns->len>=32) { gtk_combo_box_text_remove(GTK_COMBO_BOX_TEXT(a->turn_list),0);g_ptr_array_remove_index(a->turns,0); }g_ptr_array_add(a->turns,turn);gchar *short_question=g_utf8_substring(r->question,0,MIN((glong)80,g_utf8_strlen(r->question,-1)));gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(a->turn_list),short_question);g_free(short_question);gtk_combo_box_set_active(GTK_COMBO_BOX(a->turn_list),a->turns->len-1);display_answer(a);if(!g_strcmp0(a->scope,"program-help")) insight_help_answer(r->question,a->response->explanation);g_string_append_printf(a->history,"\nUSER: %s\nASSISTANT: %s\n",r->question,a->response->explanation);if(a->history->len>65536) g_string_truncate(a->history,0);status(a,a->source_mode ? (a->response->files && a->response->files->len ?
  "Source files ready for review." : a->response->operation ? "Project analysis ready." : "The assistant returned an explanation without generated files.") :
  "Answer ready. Review commands and code changes before using them.");controls(a);if(!a->search_only && a->response->operation && *a->response->operation) insight_ai_project_action(a->project_file,a->project_root,a->response->operation); }
static void save_settings(Assistant *a) { insight_ai_profiles_save_current(a->profiles); GKeyFile *k=g_key_file_new();g_key_file_set_integer(k,"assistant","provider",gtk_combo_box_get_active(GTK_COMBO_BOX(a->provider)));g_key_file_set_string(k,"assistant","endpoint",gtk_entry_get_text(GTK_ENTRY(a->endpoint)));g_key_file_set_string(k,"assistant","model",gtk_entry_get_text(GTK_ENTRY(a->model)));g_key_file_set_string(k,"assistant","python",gtk_entry_get_text(GTK_ENTRY(a->python)));gsize n;gchar *data=g_key_file_to_data(k,&n,NULL),*path=settings_path();GFile *file=g_file_new_for_path(path);g_file_replace_contents(file,data,n,NULL,FALSE,G_FILE_CREATE_PRIVATE,NULL,NULL,NULL);g_object_unref(file);g_free(data);g_free(path);g_key_file_unref(k); }
/* EN: Send the assistant from p's visible prompt and selected context. widget is unused.
 * RU: Отправляет запрос видимый в помощнике из p и выбранный контекст. widget не используется. */
static void send_question(G_GNUC_UNUSED GtkWidget *widget,gpointer p)
{
 Assistant *a=p;
 if(a->busy || a->closed)
  return;
 gchar *question=insight_ai_console_prompt(a->question);
 const gchar *model=gtk_entry_get_text(GTK_ENTRY(a->model));
 if(!*question || (!*model && !insight_ai_profiles_multiple(a->profiles)))
 {
  status(a,"Enter a model ID and a question first.");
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
 r->python=g_strdup(gtk_entry_get_text(GTK_ENTRY(a->python)));
 r->key=g_strdup(gtk_entry_get_text(GTK_ENTRY(a->key)));
 r->question=question;
 r->context=text(a->context);
 r->base=g_strdup(a->base ? a->base:"");
 r->location=g_strdup(a->location ? a->location:"");
 r->history=g_strdup(a->history->str);
 r->attachments=attachment_manifest(a);
 r->source_files=a->source_mode!=0;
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
  r->workspace=same ? insight_ai_workspace_capture(a->project_root,a->location,&error):NULL;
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
  r->history,r->location ? r->location:"",r->attachments,r->source_files,r->workspace};
 if(!insight_ai_profiles_dispatch(a->profiles,task,&request,&r->answer))
  g_task_run_in_thread(task,worker);
 g_object_unref(task);
}
static gboolean console_key(GtkWidget *widget,GdkEventKey *event,gpointer data) { (void)widget;if((event->state&GDK_CONTROL_MASK) && (event->keyval==GDK_KEY_Return || event->keyval==GDK_KEY_KP_Enter)) { send_question(NULL,data);return TRUE; }return FALSE; }
static void stop(GtkWidget *widget,gpointer p) { (void)widget;Assistant *a=p;if(a->cancel) g_cancellable_cancel(a->cancel); }
static void attach(GtkWidget *widget,gpointer p) { (void)widget;Assistant *a=p;if(a->busy) return;GeanyDocument *doc=document_get_current();if(!doc) return;gint n=SEND(doc->editor->sci,SCI_GETLENGTH,0,0);if(n<0 || n>131072) { status(a,"Attached source is limited to 128 KiB.");return; }gchar *code=sci_get_contents(doc->editor->sci,-1);if(memchr(code,0,n) || !g_utf8_validate(code,n,NULL)) { g_free(code);status(a,"Attach UTF-8 source without NUL bytes.");return; }g_free(a->base);g_free(a->location);a->base=code;a->location=g_strdup(doc->file_name ? doc->file_name:"untitled");a->document=doc->id;g_string_truncate(a->history,0);clear_turns(a);insight_ai_answer_free(a->response);a->response=NULL;gchar *label=g_strdup_printf("%s — %s (%d bytes)",insight_tr("Attached source"),a->location,n);status(a,label);g_free(label);display_answer(a); }
static void detach(GtkWidget *widget,gpointer p) { (void)widget;Assistant *a=p;if(a->busy) return;g_clear_pointer(&a->base,g_free);g_clear_pointer(&a->location,g_free);a->document=0;g_string_truncate(a->history,0);clear_turns(a);insight_ai_answer_free(a->response);a->response=NULL;status(a,"Code detached; displayed context and selected file attachments will be sent.");display_answer(a); }
static void show_code(GtkWidget *widget,gpointer p) { (void)widget;Assistant *a=p;GtkWidget *d=gtk_dialog_new_with_buttons(insight_tr("Attached source sent to the API"),assistant_parent(a),GTK_DIALOG_DESTROY_WITH_PARENT,insight_tr("Close"),GTK_RESPONSE_CLOSE,NULL);GtkWidget *v=gtk_text_view_new(),*s=gtk_scrolled_window_new(NULL,NULL);gtk_text_view_set_editable(GTK_TEXT_VIEW(v),FALSE);gtk_text_view_set_monospace(GTK_TEXT_VIEW(v),TRUE);set_text(v,a->base);gtk_container_add(GTK_CONTAINER(s),v);gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))),s,TRUE,TRUE,0);gtk_window_set_default_size(GTK_WINDOW(d),800,500);gtk_widget_show_all(d);gtk_dialog_run(GTK_DIALOG(d));gtk_widget_destroy(d); }
static void edit_free(gpointer p) { Edit *e=p;g_object_unref(e->assistant);g_free(e->base);g_free(e->location);g_free(e->question);g_free(e); }
static gboolean apply(const gchar *replacement,gpointer p,GError **error) { Edit *e=p;GeanyDocument *doc=document_find_by_id(e->id);if(!doc || g_strcmp0(doc->file_name ? doc->file_name:"untitled",e->location) || doc->readonly || SEND(doc->editor->sci,SCI_GETREADONLY,0,0)) { g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_PERMISSION_DENIED,"The captured source is closed, renamed or read-only.");return FALSE; }gchar *current=sci_get_contents(doc->editor->sci,-1);gint length=SEND(doc->editor->sci,SCI_GETLENGTH,0,0);gboolean same=length>=0 && (gsize)length==strlen(e->base) && !memcmp(current,e->base,length);g_free(current);if(!same) { g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_WRONG_ETAG,"The source changed after attachment. Attach it again and request a fresh proposal.");return FALSE; }if(strlen(replacement)>131072 || !g_utf8_validate(replacement,-1,NULL)) { g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_NO_SPACE,"AI replacement exceeds the UTF-8 size limit.");return FALSE; }if(strcmp(e->base,replacement)) { if(!insight_ai_changes_record(e->location,e->question,e->base,replacement,error)) return FALSE; SEND(doc->editor->sci,SCI_BEGINUNDOACTION,0,0);SEND(doc->editor->sci,SCI_SETTARGETRANGE,0,strlen(e->base));SEND(doc->editor->sci,SCI_REPLACETARGET,strlen(replacement),(sptr_t)replacement);SEND(doc->editor->sci,SCI_ENDUNDOACTION,0,0); }return TRUE; }
static void ask(const gchar *question,gpointer p) { Edit *e=p;Assistant *a=g_object_get_data(G_OBJECT(e->assistant),STATE);if(a && !a->closed) { insight_ai_console_set_prompt(a->question,question);if(!a->container) gtk_window_present(GTK_WINDOW(a->window));send_question(NULL,a); } }
static void review(GtkWidget *widget,gpointer p) { (void)widget;Assistant *a=p;if(!a->base || !a->response || !a->response->has_replacement || a->busy) return;Edit *e=g_new0(Edit,1);e->assistant=g_object_ref(a->window);e->id=a->document;e->base=g_strdup(a->base);e->location=g_strdup(a->location);e->question=g_strdup(active_question(a));GtkWidget *diff=insight_diff_review_create(GTK_WIDGET(assistant_parent(a)),a->base,a->response->replacement,a->response->explanation,apply,ask,e,edit_free);if(gtk_combo_box_get_active(GTK_COMBO_BOX(a->turn_list))==(gint)a->turns->len-1) insight_ai_profiles_install_choices(a->window,diff,a->base,a->location);else insight_diff_review_language(diff,a->location);GtkWidget *tabs=insight_ai_ui_find(diff,"insight-diff-toolbar-tabs"),*question=insight_ai_ui_find(diff,"insight-diff-ai-question");if(tabs) insight_ai_ui_fold(tabs,"Collapse");if(question) insight_ai_ui_entry(question,insight_tr("Follow-up request about this code proposal; review the text before sending"),18);insight_ai_ui_window(diff,"Minimize window","Maximize / restore window","Close window"); }
static void insert(GtkWidget *widget,gpointer p) { (void)widget;Assistant *a=p;if(a->owner && a->insert_cb && a->response && insight_ai_command_valid(a->response->command)) status(a,a->insert_cb(a->response->command,a->insert_data) ? "Command inserted without Enter. Review it before running.":"Cannot insert into this console; copy the suggestion manually."); }
static void provider_changed(GtkComboBox *combo,gpointer p) { Assistant *a=p;gint i=gtk_combo_box_get_active(combo);if(i<0 || i>4) return;gtk_entry_set_text(GTK_ENTRY(a->endpoint),insight_ai_profiles_endpoint(i));const gchar *key=*insight_ai_profiles_key_env(i) ? g_getenv(insight_ai_profiles_key_env(i)):NULL;gtk_entry_set_text(GTK_ENTRY(a->key),key ? key:""); }
static GtkWidget *button(GtkWidget *box,const gchar *label,const gchar *name,GCallback cb,Assistant *a) { GtkWidget *b=gtk_button_new_with_label(insight_tr(label));gtk_widget_set_name(b,name);gtk_widget_set_tooltip_text(b,insight_tr(label));GtkWidget *label_widget=gtk_bin_get_child(GTK_BIN(b));if(GTK_IS_LABEL(label_widget)) { gtk_label_set_ellipsize(GTK_LABEL(label_widget),PANGO_ELLIPSIZE_END);gtk_label_set_width_chars(GTK_LABEL(label_widget),MIN((glong)14,g_utf8_strlen(insight_tr(label),-1)));gtk_label_set_max_width_chars(GTK_LABEL(label_widget),24); }gtk_box_pack_start(GTK_BOX(box),b,FALSE,FALSE,0);g_signal_connect(b,"clicked",cb,a);return b; }
static GtkWidget *editor(GtkWidget *box,const gchar *name,gboolean editable,gint height) { GtkWidget *v=gtk_text_view_new(),*s=gtk_scrolled_window_new(NULL,NULL);gtk_widget_set_name(v,name);gtk_text_view_set_editable(GTK_TEXT_VIEW(v),editable);gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(v),GTK_WRAP_WORD_CHAR);gtk_container_add(GTK_CONTAINER(s),v);gtk_widget_set_size_request(s,-1,height);gtk_box_pack_start(GTK_BOX(box),s,TRUE,TRUE,0);return v; }
/* EN: Build an assistant for label and context, tied to owner, with insert_cb
 * and its data. Embed in container when supplied, otherwise open a window.
 * RU: Создаёт помощника для label и context, связанного с owner, с обработчиком
 * insert_cb и его data. Помещает в container или открывает отдельное окно. */
static GtkWidget *assistant_create(const gchar *label,const gchar *context,GtkWidget *owner,InsightAiInsert insert_cb,gpointer data,GtkWidget *container) {
 Assistant *a=g_new0(Assistant,1);a->container=container;a->files=g_ptr_array_new_with_free_func(insight_ai_file_free);a->turns=g_ptr_array_new_with_free_func(turn_free);a->history=g_string_new(NULL);a->owner=owner;if(owner) g_object_add_weak_pointer(G_OBJECT(owner),(gpointer *)&a->owner);a->insert_cb=insert_cb;a->insert_data=data;a->window=gtk_window_new(GTK_WINDOW_TOPLEVEL);gtk_widget_set_name(a->window,"insight-ai-window");gtk_window_set_title(GTK_WINDOW(a->window),insight_tr("AI Assistant"));gtk_window_set_default_size(GTK_WINDOW(a->window),1050,720);gtk_window_set_transient_for(GTK_WINDOW(a->window),GTK_WINDOW(main_widgets.window));gtk_window_set_destroy_with_parent(GTK_WINDOW(a->window),TRUE);g_object_set_data_full(G_OBJECT(a->window),STATE,a,assistant_free);g_signal_connect(a->window,"destroy",G_CALLBACK(destroyed),a);GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);gtk_container_set_border_width(GTK_CONTAINER(box),6);gtk_container_add(GTK_CONTAINER(a->window),box);GtkWidget *title=gtk_label_new(label ? label:"Console");gtk_label_set_ellipsize(GTK_LABEL(title),PANGO_ELLIPSIZE_END);gtk_label_set_width_chars(GTK_LABEL(title),1);gtk_box_pack_start(GTK_BOX(box),title,FALSE,FALSE,0);
 GtkWidget *bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);gtk_box_pack_start(GTK_BOX(box),bar,FALSE,FALSE,0);a->provider=gtk_combo_box_text_new();gtk_widget_set_name(a->provider,"insight-ai-provider");const gchar *providers[]={"OpenAI / ChatGPT API","xAI / Grok","DeepSeek","Qwen / Model Studio","Custom compatible API"};for(guint i=0;i<5;i++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(a->provider),providers[i]);gtk_box_pack_start(GTK_BOX(bar),a->provider,FALSE,FALSE,0);a->endpoint=gtk_entry_new();gtk_widget_set_name(a->endpoint,"insight-ai-endpoint");gtk_entry_set_placeholder_text(GTK_ENTRY(a->endpoint),"Complete chat/completions URL");gtk_box_pack_start(GTK_BOX(bar),a->endpoint,TRUE,TRUE,0);a->model=gtk_entry_new();gtk_widget_set_name(a->model,"insight-ai-model");gtk_entry_set_placeholder_text(GTK_ENTRY(a->model),"Model ID from your API account");gtk_box_pack_start(GTK_BOX(bar),a->model,TRUE,TRUE,0);
 bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);gtk_box_pack_start(GTK_BOX(box),bar,FALSE,FALSE,0);gtk_box_pack_start(GTK_BOX(bar),gtk_label_new(insight_tr("API key (shared profile)")),FALSE,FALSE,0);a->key=gtk_entry_new();gtk_widget_set_name(a->key,"insight-ai-key");gtk_entry_set_visibility(GTK_ENTRY(a->key),FALSE);gtk_box_pack_start(GTK_BOX(bar),a->key,TRUE,TRUE,0);gtk_box_pack_start(GTK_BOX(bar),gtk_label_new("Python 3"),FALSE,FALSE,0);a->python=gtk_entry_new();gtk_widget_set_name(a->python,"insight-ai-python");
#ifdef G_OS_WIN32
 gtk_entry_set_text(GTK_ENTRY(a->python),"python");
#else
 gtk_entry_set_text(GTK_ENTRY(a->python),"python3");
#endif
 gtk_box_pack_start(GTK_BOX(bar),a->python,TRUE,TRUE,0);
 GtkWidget *context_hint=gtk_label_new(insight_tr("Review and edit console context before Send. Only displayed context, conversation and explicitly attached code/files are uploaded."));gtk_label_set_line_wrap(GTK_LABEL(context_hint),TRUE);gtk_box_pack_start(GTK_BOX(box),context_hint,FALSE,FALSE,0);a->context=editor(box,"insight-ai-context",TRUE,115);gchar *valid=g_utf8_make_valid(context ? context:"",-1);gsize n=strlen(valid),start=n>65536 ? n-65536:0;while(start<n && ((guchar)valid[start]&0xc0)==0x80) start++;set_text(a->context,valid+start);g_free(valid);
 bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);gtk_box_pack_start(GTK_BOX(box),bar,FALSE,FALSE,0);a->attach=button(bar,"Attach current file","insight-ai-attach",G_CALLBACK(attach),a);button(bar,"View attached code","insight-ai-view-code",G_CALLBACK(show_code),a);button(bar,"Detach code / clear history","insight-ai-detach",G_CALLBACK(detach),a);bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);gtk_box_pack_start(GTK_BOX(box),bar,FALSE,FALSE,0);a->review=button(bar,"Review code in Diff / Merge","insight-ai-review",G_CALLBACK(review),a);a->insert=button(bar,"Insert suggested command (do not run)","insight-ai-insert",G_CALLBACK(insert),a);
 a->turn_list=gtk_combo_box_text_new();gtk_widget_set_name(a->turn_list,"insight-ai-answer-history");gtk_widget_set_tooltip_text(a->turn_list,insight_tr("Previous answers in this console (up to 32)"));gtk_box_pack_start(GTK_BOX(box),a->turn_list,FALSE,FALSE,0);g_signal_connect(a->turn_list,"changed",G_CALLBACK(turn_selected),a);
 a->answer=insight_ai_console_new();GtkWidget *console_scroll=gtk_scrolled_window_new(NULL,NULL);gtk_widget_set_name(console_scroll,"insight-ai-console-scroll");gtk_widget_set_size_request(console_scroll,-1,48);gtk_container_add(GTK_CONTAINER(console_scroll),a->answer);gtk_box_pack_start(GTK_BOX(box),console_scroll,TRUE,TRUE,0);a->question=a->answer;gtk_widget_set_tooltip_text(a->answer,insight_tr("AI conversation: edit after You>. Ctrl+Enter sends; Enter inserts a new line. Earlier messages are read-only. Ctrl+Z undoes prompt edits; Ctrl+Y or Ctrl+Shift+Z redoes them."));g_signal_connect(a->answer,"key-press-event",G_CALLBACK(console_key),a);a->command=gtk_entry_new();gtk_widget_set_name(a->command,"insight-ai-command");gtk_editable_set_editable(GTK_EDITABLE(a->command),FALSE);gtk_entry_set_placeholder_text(GTK_ENTRY(a->command),"Suggested command — never executed automatically");gtk_box_pack_start(GTK_BOX(box),a->command,FALSE,FALSE,0);bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);gtk_box_pack_start(GTK_BOX(box),bar,FALSE,FALSE,0);a->send=button(bar,"Send","insight-ai-send",G_CALLBACK(send_question),a);a->stop=button(bar,"Cancel request","insight-ai-stop",G_CALLBACK(stop),a);gtk_box_pack_end(GTK_BOX(bar),insight_panel_help_button("console-ai.md"),FALSE,FALSE,0);a->status=gtk_label_new(insight_tr("No data is sent until Send. API keys are saved only when explicitly enabled in AI Connections; request history is saved by context; replies are not saved."));gtk_widget_set_name(a->status,"insight-ai-status");gtk_label_set_line_wrap(GTK_LABEL(a->status),TRUE);gtk_label_set_line_wrap_mode(GTK_LABEL(a->status),PANGO_WRAP_WORD_CHAR);gtk_box_pack_start(GTK_BOX(box),a->status,FALSE,FALSE,0);
 g_signal_connect(a->provider,"changed",G_CALLBACK(provider_changed),a);gtk_combo_box_set_active(GTK_COMBO_BOX(a->provider),0);GKeyFile *k=g_key_file_new();gchar *path=settings_path();if(g_key_file_load_from_file(k,path,G_KEY_FILE_NONE,NULL)) { gint i=g_key_file_get_integer(k,"assistant","provider",NULL);gtk_combo_box_set_active(GTK_COMBO_BOX(a->provider),CLAMP(i,0,4));const gchar *names[]={"endpoint","model","python"};GtkWidget *fields[]={a->endpoint,a->model,a->python};for(guint j=0;j<3;j++) { gchar *s=g_key_file_get_string(k,"assistant",names[j],NULL);if(s) gtk_entry_set_text(GTK_ENTRY(fields[j]),s);g_free(s); } }g_free(path);g_key_file_unref(k);a->profiles=insight_ai_profiles_bind(box,a->provider,a->endpoint,a->model,a->key,a->python);GtkWidget *compact_entries[]={a->endpoint,a->model,a->key,a->python,a->command};for(guint j=0;j<G_N_ELEMENTS(compact_entries);j++) { gtk_entry_set_width_chars(GTK_ENTRY(compact_entries[j]),1);gtk_style_context_add_class(gtk_widget_get_style_context(compact_entries[j]),"insight-shrink-control"); }GList *provider_cells=gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(a->provider));for(GList *c=provider_cells;c;c=c->next) if(GTK_IS_CELL_RENDERER_TEXT(c->data)) g_object_set(c->data,"ellipsize",PANGO_ELLIPSIZE_END,"width-chars",14,"max-width-chars",20,NULL);g_list_free(provider_cells);
 GtkWidget *options=gtk_notebook_new(),*settings=gtk_box_new(GTK_ORIENTATION_VERTICAL,3),*context_page=gtk_box_new(GTK_ORIENTATION_VERTICAL,3),*file_page=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);a->options=options;gtk_widget_set_name(options,"insight-ai-options");gtk_notebook_append_page(GTK_NOTEBOOK(options),settings,gtk_label_new(insight_tr("Connection")));gtk_notebook_append_page(GTK_NOTEBOOK(options),context_page,gtk_label_new(insight_tr("Context / source")));gtk_notebook_append_page(GTK_NOTEBOOK(options),file_page,gtk_label_new(insight_tr("Attachments")));gtk_box_pack_start(GTK_BOX(box),options,FALSE,FALSE,0);gtk_box_reorder_child(GTK_BOX(box),options,2);
 move_widget(gtk_widget_get_parent(a->provider),settings);move_widget(gtk_widget_get_parent(a->key),settings);
 move_widget(context_hint,context_page);move_widget(gtk_widget_get_parent(a->context),context_page);move_widget(gtk_widget_get_parent(a->attach),context_page);
 bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);gtk_box_pack_start(GTK_BOX(file_page),bar,FALSE,FALSE,0);a->file_add=button(bar,"Attach files…","insight-ai-attach-files",G_CALLBACK(attach_files),a);gtk_button_set_image(GTK_BUTTON(a->file_add),gtk_image_new_from_icon_name("mail-attachment-symbolic",GTK_ICON_SIZE_MENU));a->file_clear=button(bar,"Clear attachments","insight-ai-clear-files",G_CALLBACK(clear_files),a);a->attachments=gtk_label_new("");gtk_label_set_line_wrap(GTK_LABEL(a->attachments),TRUE);gtk_label_set_line_wrap_mode(GTK_LABEL(a->attachments),PANGO_WRAP_WORD_CHAR);gtk_label_set_max_width_chars(GTK_LABEL(a->attachments),60);gtk_label_set_selectable(GTK_LABEL(a->attachments),TRUE);gtk_label_set_xalign(GTK_LABEL(a->attachments),0);gtk_box_pack_start(GTK_BOX(file_page),a->attachments,FALSE,FALSE,0);files_label(a);bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);gtk_box_pack_start(GTK_BOX(file_page),bar,FALSE,FALSE,0);a->received=gtk_combo_box_text_new();gtk_widget_set_name(a->received,"insight-ai-received-files");gtk_box_pack_start(GTK_BOX(bar),a->received,TRUE,TRUE,0);a->file_save=button(bar,"Save received file…","insight-ai-save-file",G_CALLBACK(save_received),a);GtkWidget *compact_combos[]={a->turn_list,a->received};for(guint i=0;i<G_N_ELEMENTS(compact_combos);i++) { GList *cells=gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(compact_combos[i]));for(GList *c=cells;c;c=c->next) if(GTK_IS_CELL_RENDERER_TEXT(c->data)) g_object_set(c->data,"ellipsize",PANGO_ELLIPSIZE_END,"width-chars",1,NULL);g_list_free(cells); }controls(a);
 GtkWidget *actions=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);a->prompt_page=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);g_object_set_data(G_OBJECT(a->window),"insight-ai-actions-page",actions);gtk_notebook_append_page(GTK_NOTEBOOK(options),actions,gtk_label_new(insight_tr("Actions")));gtk_notebook_append_page(GTK_NOTEBOOK(options),a->prompt_page,gtk_label_new(insight_tr("History / requests")));move_widget(gtk_widget_get_parent(a->review),actions);move_widget(a->command,actions);move_widget(a->turn_list,a->prompt_page);
 GtkWidget *read_answer=gtk_button_new_with_label(insight_tr("Open answer in help viewer"));g_signal_connect(read_answer,"clicked",G_CALLBACK(answer_in_help),a);gtk_box_pack_start(GTK_BOX(actions),read_answer,FALSE,FALSE,0);
 GtkWidget *pages[]={settings,context_page,file_page,actions,a->prompt_page};for(guint i=0;i<G_N_ELEMENTS(pages);i++) { gint index=gtk_notebook_page_num(GTK_NOTEBOOK(options),pages[i]);GtkWidget *tab=gtk_notebook_get_tab_label(GTK_NOTEBOOK(options),pages[i]);g_object_ref(pages[i]);g_object_ref(tab);gtk_notebook_remove_page(GTK_NOTEBOOK(options),index);GtkWidget *scroll=gtk_scrolled_window_new(NULL,NULL);gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);gtk_widget_set_size_request(scroll,-1,120);gtk_container_add(GTK_CONTAINER(scroll),pages[i]);gtk_notebook_insert_page(GTK_NOTEBOOK(options),scroll,tab,index);g_object_unref(tab);g_object_unref(pages[i]); }
 insight_ai_ui_entry(a->endpoint,insight_tr("Complete API chat/completions URL"),18);insight_ai_ui_entry(a->model,insight_tr("Model ID supplied by your AI API provider"),12);insight_ai_ui_entry(a->key,insight_tr("Secret API key for the selected connection"),12);insight_ai_ui_entry(a->python,insight_tr("Python 3 executable used by the AI network helper"),12);gtk_widget_set_tooltip_text(a->provider,insight_tr("AI service or a custom compatible API"));gtk_widget_set_tooltip_text(a->command,insight_tr("Suggested command: review before inserting or running"));gtk_widget_set_tooltip_text(a->context,insight_tr("Displayed terminal output or selected source context sent with your request"));gtk_label_set_width_chars(GTK_LABEL(a->status),1);gtk_label_set_max_width_chars(GTK_LABEL(a->status),80);
 insight_compare_ui_adopt(options);insight_ai_ui_fold(options,"Collapse");if(!container) insight_ai_ui_window(a->window,"Minimize window","Maximize / restore window","Close window");
 if(container) { GtkWidget *expander=gtk_expander_new(insight_tr("AI settings / context / attachments"));gtk_widget_set_name(expander,"insight-ai-settings-expander");g_object_ref(options);gtk_container_remove(GTK_CONTAINER(box),options);gtk_container_add(GTK_CONTAINER(expander),options);g_object_unref(options);gtk_box_pack_start(GTK_BOX(box),expander,FALSE,FALSE,0);gtk_box_reorder_child(GTK_BOX(box),expander,2); }
 if(container) {
  gtk_widget_set_name(container,"insight-ai-window");g_object_ref_sink(a->window);g_object_ref(box);gtk_container_remove(GTK_CONTAINER(a->window),box);gtk_box_pack_start(GTK_BOX(container),box,TRUE,TRUE,0);g_object_unref(box);
  g_object_set_data_full(G_OBJECT(container),"insight-ai-controller",a->window,g_object_unref);g_signal_connect_swapped(container,"destroy",G_CALLBACK(gtk_widget_destroy),a->window);gtk_widget_show_all(box);
 }else { gtk_widget_show_all(a->window);gtk_widget_grab_focus(a->question); }return a->window;
}
/* EN: Return the exact request for the response selected in a, or an empty string.
 * RU: Возвращает исходный запрос к выбранному ответу в a либо пустую строку. */
static const gchar *active_question(Assistant *a)
{
 gint index=gtk_combo_box_get_active(GTK_COMBO_BOX(a->turn_list));
 return index>=0 && (guint)index<a->turns->len ?
  ((AiTurn *)g_ptr_array_index(a->turns,index))->question:"";
}
/* EN: Open the pending source-file review in the assistant from data. widget is unused.
 * RU: Открывает проверку предложенных исходников в помощнике из data. widget не используется. */
static void review_generated_sources(G_GNUC_UNUSED GtkWidget *widget,gpointer data)
{
 Assistant *a=data;
 if(a->search_only || a->closed || a->busy || !a->response || !a->response->files || !a->response->files->len)
  return;
 GtkWidget *window=g_object_ref(a->window);
 GPtrArray *files=g_ptr_array_ref(a->response->files);
 gboolean opened=FALSE;
 guint save_failures=0;
 gboolean applied=insight_ai_project_review(GTK_WINDOW(window),a->source_mode,
  a->project_file,a->project_root,files,active_question(a),&opened,&save_failures);
 if(applied && !a->closed)
 {
  if(a->source_mode==INSIGHT_AI_NEW_PROJECT)
   status(a,opened ? "Project created and opened." : "Project created on disk.");
  else if(a->source_mode==INSIGHT_AI_EDIT_PROJECT)
   status(a,save_failures ? "Project changes applied. Some edited files could not be saved." :
    "Project changes applied.");
  else if(a->source_mode==INSIGHT_AI_EDITOR_FILES)
   status(a,"Generated sources opened in the editor.");
  else
   status(a,"Generated sources added to the project.");
 }
 g_ptr_array_unref(files);
 g_object_unref(window);
}

/* EN: Start mode with optional origin, context and question. Return the assistant window or NULL.
 * RU: Запускает mode с необязательными origin, context и question. Возвращает окно помощника или NULL. */
static GtkWidget *open_project_assistant(InsightAiSourceMode mode,const gchar *context,const gchar *question,const gchar *origin)
{
 gboolean new_project=mode==INSIGHT_AI_NEW_PROJECT;
 gboolean standalone=mode==INSIGHT_AI_EDITOR_FILES;
 if(!new_project && !standalone && !app->project)
 {
  ui_set_statusbar(TRUE,"%s",insight_tr("Open a Geany project to generate files for it."));
  return NULL;
 }
 const gchar *label=standalone ? "Generate files outside the project with AI…" :
  new_project ? "Create project with AI…" : mode==INSIGHT_AI_EDIT_PROJECT ?
  "Edit project files with AI…" : "Generate new project files with AI…";
 GtkWidget *window=assistant_create(insight_tr(label),context ? context :
  (new_project || standalone ? "" : app->project->name),NULL,NULL,NULL,NULL);
 Assistant *a=g_object_get_data(G_OBJECT(window),STATE);
 a->source_mode=mode;
 a->location=g_strdup(origin);
 if(!new_project && !standalone)
 {
  a->project_file=g_strdup(app->project->file_name);
  a->project_root=project_get_base_path();
 }
 GtkWidget *save=a->file_save;
 g_signal_handlers_disconnect_by_func(save,G_CALLBACK(save_received),a);
 g_signal_connect(save,"clicked",G_CALLBACK(review_generated_sources),a);
 gtk_widget_set_name(save,"insight-ai-review-sources");
 insight_i18n_key(G_OBJECT(save),"label","Review generated source files…");
 insight_i18n_key(G_OBJECT(save),"tooltip-text","Review generated source files…");
 move_widget(save,gtk_widget_get_parent(a->send));
 gtk_widget_hide(g_object_get_data(G_OBJECT(window),"insight-ai-actions-page"));
 status(a,mode==INSIGHT_AI_EDIT_PROJECT ?
  "Describe the task. The assistant can search and read indexed sources for this request." :
  "Describe the project or the new files, then review the reply before creating them.");
 if(mode==INSIGHT_AI_EDIT_PROJECT)
 {
  GtkWidget *console = gtk_widget_get_parent(a->answer);
  GtkWidget *box = gtk_widget_get_parent(console);
  gint position = 0;
  a->search_results = insight_ai_search_results_new(a->project_file,a->project_root);
  gtk_container_child_get(GTK_CONTAINER(box),console,"position",&position,NULL);
  gtk_box_pack_start(GTK_BOX(box),a->search_results,FALSE,FALSE,0);
  gtk_box_reorder_child(GTK_BOX(box),a->search_results,position);
 }
 if(question)
  insight_ai_console_set_prompt(a->question,question);
 gtk_widget_grab_focus(a->question);
 controls(a);
 return window;
}

/* EN: Launch the project assistant in mode with editable prompt and default context.
 * RU: Запускает помощника проекта в mode с редактируемым запросом и исходным контекстом. */
void insight_ai_open_source_generator(InsightAiSourceMode mode)
{
 open_project_assistant(mode,NULL,NULL,NULL);
}

/* EN: Open project editing with the selection's origin, context and editable question.
 * RU: Открывает правку проекта с origin выделения, context и редактируемым question. */
void insight_ai_open_project_selection(const gchar *origin,const gchar *context,const gchar *question)
{
 open_project_assistant(INSIGHT_AI_EDIT_PROJECT,context,question,origin);
}

/* EN: Draft a search with context and question under parent. project enables indexed source lookup with origin.
 * RU: Открывает черновик поиска с context и question в parent. project включает поиск по индексу с путём origin. */
void insight_ai_open_search(GtkWidget *parent, gboolean project, const gchar *origin,
 const gchar *context, const gchar *question)
{
 GtkWidget *window = project ? open_project_assistant(INSIGHT_AI_EDIT_PROJECT, context, question, origin) :
  insight_ai_terminal_open("search", insight_tr("Search with AI…"), context, NULL, NULL, NULL);
 if(!window)
  return;
 Assistant *a = g_object_get_data(G_OBJECT(window), STATE);
 a->search_only = TRUE;
 gtk_widget_set_name(window, "insight-ai-search-window");
 insight_ai_console_set_prompt(a->question, question);
 gtk_widget_hide(a->review);
 gtk_widget_hide(a->file_save);

 controls(a);
 if(GTK_IS_WINDOW(parent) && parent != main_widgets.window)
 {
  gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
  gtk_window_set_modal(GTK_WINDOW(window), gtk_window_get_modal(GTK_WINDOW(parent)));
 }
 gtk_window_present(GTK_WINDOW(window));
}

/* EN: Open the project edit assistant with diagnostic context and question already filled.
 * RU: Открывает помощник правки проекта с заполненными context диагностики и question. */
void insight_ai_open_source_diagnostics(const gchar *context,const gchar *question)
{
 open_project_assistant(INSIGHT_AI_EDIT_PROJECT,context,question,NULL);
}
GtkWidget *insight_ai_open(const gchar *label,const gchar *context,GtkWidget *owner,InsightAiInsert cb,gpointer data) { return insight_ai_terminal_open("console",label,context,owner,cb,data); }
gchar *insight_ai_history_path(const gchar *scope) { gchar *project=app->project && app->project->file_name ? utils_get_locale_from_utf8(app->project->file_name):NULL;gchar *path=insight_ai_prompts_path(app->configdir,project,scope);g_free(project);return path; }

static gint by_recent(gconstpointer a,gconstpointer b) { const Prompt *x=*(Prompt *const *)a,*y=*(Prompt *const *)b;return x->last>y->last ? -1:x->last<y->last; }
static gint by_frequency(gconstpointer a,gconstpointer b) { const Prompt *x=*(Prompt *const *)a,*y=*(Prompt *const *)b;return x->count==y->count ? by_recent(a,b):x->count>y->count ? -1:1; }
static void stage_prompt(GtkWidget *widget,gpointer data) { Assistant *a=data;const gchar *q=g_object_get_data(G_OBJECT(widget),"insight-prompt");if(q && !a->busy && !a->closed) { insight_ai_console_set_prompt(a->question,q);gtk_widget_grab_focus(a->question); } }
static void prompt_selected(GtkComboBox *combo,gpointer data) { Assistant *a=data;if(a->prompt_sync || a->busy || a->closed) return;const gchar *q=gtk_combo_box_get_active_id(combo);if(q) insight_ai_console_set_prompt(a->question,q); }
static void prompt_refresh(Assistant *a) {
 GPtrArray *prompts=insight_ai_prompts_load(a->prompt_path);if(a->prompts) g_ptr_array_unref(a->prompts);a->prompts=prompts;a->prompt_sync=TRUE;gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(a->prompt_list));
 if(prompts) { g_ptr_array_sort(prompts,by_recent);for(guint i=0;i<prompts->len;i++) { Prompt *p=g_ptr_array_index(prompts,i);gchar *short_text=g_utf8_substring(p->text,0,MIN((glong)100,g_utf8_strlen(p->text,-1)));gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(a->prompt_list),p->text,short_text);g_free(short_text); }g_ptr_array_sort(prompts,by_frequency); }
 for(guint i=0;i<4;i++) { gboolean available=prompts && i<prompts->len;gtk_widget_set_visible(a->frequent[i],available);if(available) { Prompt *p=g_ptr_array_index(prompts,i);gchar *short_text=g_utf8_substring(p->text,0,MIN((glong)28,g_utf8_strlen(p->text,-1)));gtk_button_set_label(GTK_BUTTON(a->frequent[i]),short_text);GtkWidget *caption=gtk_bin_get_child(GTK_BIN(a->frequent[i]));if(GTK_IS_LABEL(caption)) gtk_label_set_width_chars(GTK_LABEL(caption),MIN((glong)14,g_utf8_strlen(short_text,-1)));gtk_widget_set_tooltip_text(a->frequent[i],p->text);g_object_set_data_full(G_OBJECT(a->frequent[i]),"insight-prompt",g_strdup(p->text),g_free);g_free(short_text); } }
 a->prompt_sync=FALSE;
}
static void prompt_refresh_related(Assistant *a) { for(GList *p=terminal_assistants;p;p=p->next) { Assistant *other=p->data;if(!g_strcmp0(other->prompt_path,a->prompt_path)) prompt_refresh(other); } }
static gboolean prompt_record(Assistant *a,const gchar *question) {
 if(!a->prompt_tools) return TRUE;GError *error=NULL;gboolean ok=insight_ai_prompts_record(a->prompts,a->prompt_path,question,&error);if(ok) prompt_refresh_related(a);else { status(a,error->message);g_clear_error(&error); }return ok;
}
static void prompt_remove(GtkWidget *widget,gpointer data) {
 Assistant *a=data;if(a->busy || a->closed) return;gboolean all=!strcmp(gtk_widget_get_name(widget),"insight-ai-history-clear");const gchar *selected=gtk_combo_box_get_active_id(GTK_COMBO_BOX(a->prompt_list));if(!all && !selected) { status(a,"Select a saved request to delete first.");return; }gchar *stable=g_strdup(selected);GError *error=NULL;if(insight_ai_prompts_remove(a->prompts,a->prompt_path,all ? NULL:stable,&error)) { prompt_refresh_related(a);status(a,all ? "History for this context cleared; other contexts are unchanged.":"Selected request deleted from this context history."); }else { status(a,error->message);g_clear_error(&error); }g_free(stable);
}
void insight_ai_window_modes(void) { for(GList *p=terminal_assistants;p;p=p->next) { Assistant *a=p->data;gtk_window_set_transient_for(GTK_WINDOW(a->window),insight_appearance_independent() ? NULL:GTK_WINDOW(main_widgets.window)); } }
GtkWidget *insight_ai_terminal_open(const gchar *scope,const gchar *label,const gchar *context,GtkWidget *owner,InsightAiInsert cb,gpointer data) {
 GtkWidget *window=assistant_create(label,context,owner,cb,data,NULL);Assistant *a=g_object_get_data(G_OBJECT(window),STATE);a->scope=g_strdup(scope);a->prompt_path=insight_ai_history_path(scope);a->prompts=insight_ai_prompts_load(a->prompt_path);g_object_set_data_full(G_OBJECT(window),"insight-ai-history-path",g_strdup(a->prompt_path),g_free);GtkWidget *box=a->prompt_page;a->prompt_tools=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);gtk_widget_set_name(a->prompt_tools,"insight-ai-prompt-tools");gtk_box_pack_start(GTK_BOX(box),a->prompt_tools,FALSE,FALSE,0);
 GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);gtk_box_pack_start(GTK_BOX(a->prompt_tools),row,FALSE,FALSE,0);
 const gchar *labels[]={"Errors → source","Shell help","Explain output","Connection help"};
 const gchar *questions[]={"Analyze the displayed errors, locate their causes in the attached source files, and propose corrections for review in Diff / Merge.","Help me with this shell: explain the next commands, their effects and how to verify the result.","Explain the displayed terminal output and identify warnings, errors and their likely causes.","Help configure or troubleshoot this connection and explain how to transfer files without interrupting the active session."};
 for(guint i=0;i<4;i++) { gchar *name=g_strdup_printf("insight-ai-standard-%u",i);GtkWidget *b=button(row,labels[i],name,G_CALLBACK(stage_prompt),a);g_free(name);g_object_set_data_full(G_OBJECT(b),"insight-prompt",g_strdup(insight_tr(questions[i])),g_free); }
 a->prompt_list=gtk_combo_box_text_new();gtk_widget_set_name(a->prompt_list,"insight-ai-request-history");gtk_widget_set_tooltip_text(a->prompt_list,insight_tr("Recent requests — select to edit; Send submits explicitly"));row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);gtk_box_pack_start(GTK_BOX(a->prompt_tools),row,FALSE,FALSE,0);gtk_box_pack_start(GTK_BOX(row),a->prompt_list,TRUE,TRUE,0);button(row,"Delete selected","insight-ai-history-delete",G_CALLBACK(prompt_remove),a);button(row,"Clear history","insight-ai-history-clear",G_CALLBACK(prompt_remove),a);gtk_widget_set_tooltip_text(row,a->prompt_path);g_signal_connect(a->prompt_list,"changed",G_CALLBACK(prompt_selected),a);GList *cells=gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(a->prompt_list));for(GList *p=cells;p;p=p->next) g_object_set(p->data,"ellipsize",PANGO_ELLIPSIZE_END,"width-chars",1,NULL);g_list_free(cells);
 row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);gtk_box_pack_start(GTK_BOX(a->prompt_tools),row,FALSE,FALSE,0);for(guint i=0;i<4;i++) { gchar *name=g_strdup_printf("insight-ai-frequent-%u",i);a->frequent[i]=button(row,"",name,G_CALLBACK(stage_prompt),a);g_free(name);gtk_widget_set_no_show_all(a->frequent[i],TRUE); }
 terminal_assistants=g_list_prepend(terminal_assistants,a);gtk_widget_show_all(a->prompt_tools);prompt_refresh(a);gtk_window_set_resizable(GTK_WINDOW(window),TRUE);gtk_window_set_type_hint(GTK_WINDOW(window),GDK_WINDOW_TYPE_HINT_NORMAL);gtk_window_set_skip_taskbar_hint(GTK_WINDOW(window),FALSE);insight_ai_window_modes();return window;
}
GtkWidget *insight_ai_embed(GtkWidget *container,const gchar *label,const gchar *context,GtkWidget *owner,InsightAiInsert cb,gpointer data) { return assistant_create(label,context,owner,cb,data,container); }
gboolean insight_ai_context_update(GtkWidget *controller,const gchar *context) { Assistant *a=g_object_get_data(G_OBJECT(controller),STATE);if(!a || a->closed || a->busy || !context || strlen(context)>65536 || !g_utf8_validate(context,-1,NULL)) return FALSE;set_text(a->context,context);return TRUE; }
gchar *insight_ai_suggested_command(GtkWidget *controller) { Assistant *a=g_object_get_data(G_OBJECT(controller),STATE);return a && !a->closed && !a->busy && a->response && insight_ai_command_valid(a->response->command) ? g_strdup(a->response->command):NULL; }
void insight_ai_lookup_for(const gchar *scope,const gchar *label,const gchar *context,const gchar *question) { GtkWidget *window=insight_ai_terminal_open(scope,label,context,NULL,NULL,NULL);Assistant *a=g_object_get_data(G_OBJECT(window),STATE);insight_ai_console_set_prompt(a->question,question ? question:""); }
void insight_ai_help_question(const gchar *context,const gchar *question) {GtkWidget *window=insight_ai_terminal_open("program-help","Program help — review captured text",context,NULL,NULL,NULL);Assistant *a=g_object_get_data(G_OBJECT(window),STATE);insight_ai_console_set_prompt(a->question,question);send_question(NULL,a);}
static void answer_in_help(GtkWidget *widget,gpointer data) {(void)widget;Assistant *a=data;if(a->response) {gint n=gtk_combo_box_get_active(GTK_COMBO_BOX(a->turn_list));AiTurn *turn=n>=0 && (guint)n<a->turns->len ? g_ptr_array_index(a->turns,n):NULL;insight_help_answer(turn ? turn->question:NULL,a->response->explanation);}}
void insight_ai_lookup(const gchar *label,const gchar *context,const gchar *question) { insight_ai_lookup_for("source-help",label,context,question); }
static void lookup_selection(GtkWidget *widget,gpointer data) {
 (void)widget;(void)data;GeanyDocument *doc=document_get_current();if(!DOC_VALID(doc)) return;ScintillaObject *sci=doc->editor->sci;
 if(SEND(sci,SCI_GETSELECTIONS,0,0)!=1 || sci_get_selection_mode(sci)!=SC_SEL_STREAM || SEND(sci,SCI_GETSELECTIONNCARETVIRTUALSPACE,0,0) || SEND(sci,SCI_GETSELECTIONNANCHORVIRTUALSPACE,0,0)) { ui_set_statusbar(FALSE,"%s",insight_tr("Select ordinary source text for AI lookup"));return; }
 gint a=SEND(sci,SCI_GETSELECTIONSTART,0,0),b=SEND(sci,SCI_GETSELECTIONEND,0,0);if(a==b) { a=SEND(sci,SCI_WORDSTARTPOSITION,a,TRUE);b=SEND(sci,SCI_WORDENDPOSITION,b,TRUE); }if(b<=a || b-a>65536) { ui_set_statusbar(FALSE,"%s",insight_tr("AI lookup selection is limited to 64 KiB"));return; }gchar *text=sci_get_contents_range(sci,a,b);if(g_utf8_validate(text,b-a,NULL) && !memchr(text,0,b-a)) insight_ai_lookup("Source selection — AI lookup",text,"Explain this selection, identify relevant functions or algorithms, and suggest useful documentation. Distinguish facts from uncertainty.");g_free(text);
}
static void open_manual(GtkWidget *widget,gpointer data) { (void)widget;(void)data;insight_ai_open("Console output — paste or edit context before sending","",NULL,NULL,NULL); }
GtkWidget *insight_ai_menu_item(const gchar *label)
{
    GtkWidget *item = gtk_image_menu_item_new_with_label(insight_tr(label));
    gtk_image_menu_item_set_image(GTK_IMAGE_MENU_ITEM(item), insight_command_icon("brain"));
    gtk_image_menu_item_set_always_show_image(GTK_IMAGE_MENU_ITEM(item), TRUE);
    return item;
}

GtkWidget *insight_ai_tools_menu(void)
{
    GtkWidget *tools = main_widgets.tools_menu;
    GtkWidget *menu = g_object_get_data(G_OBJECT(tools), "insight-ai-tools");
    if (!menu)
    {
        GtkWidget *parent = insight_ai_menu_item("AI Assistant");
        menu = gtk_menu_new();
        gtk_menu_item_set_submenu(GTK_MENU_ITEM(parent), menu);
        gtk_menu_shell_append(GTK_MENU_SHELL(tools), parent);
        gtk_widget_show_all(parent);
        g_object_set_data(G_OBJECT(tools), "insight-ai-tools", menu);
    }
    return menu;
}

void insight_ai_init(void)
{
    if (initialized)
        return;
    initialized = TRUE;
    insight_ai_editor_popup_init();
    insight_ai_search_init();
    GtkWidget *tools = insight_ai_tools_menu();
    GtkWidget *assistant = insight_ai_menu_item("Console AI Assistant…");
    gtk_widget_set_name(assistant, "insight-ai-menu");
    gtk_menu_shell_append(GTK_MENU_SHELL(tools), assistant);
    g_signal_connect(assistant, "activate", G_CALLBACK(open_manual), NULL);
    gtk_widget_show_all(assistant);
    GtkWidget *settings = insight_ai_menu_item("AI Connections…");
    gtk_widget_set_name(settings, "insight-ai-connections-menu");
    gtk_menu_shell_append(GTK_MENU_SHELL(tools), settings);
    g_signal_connect(settings, "activate", G_CALLBACK(insight_ai_profiles_show), NULL);
    gtk_widget_show_all(settings);
    GtkWidget *menus[] = {tools, ui_lookup_widget(main_widgets.window, "search1_menu"), main_widgets.editor_menu};
    const gchar *names[] = {"insight-ai-lookup-tool", "insight-ai-lookup-menu", "insight-ai-lookup-popup"};
    for (guint i = 0; i < G_N_ELEMENTS(menus); i++)
    {
        GtkWidget *lookup = insight_ai_menu_item("Look up selection with AI…");
        gtk_widget_set_name(lookup, names[i]);
        g_signal_connect(lookup, "activate", G_CALLBACK(lookup_selection), NULL);
        gtk_menu_shell_append(GTK_MENU_SHELL(menus[i]), lookup);
        gtk_widget_show_all(lookup);
    }
    GtkWidget *separator = gtk_separator_menu_item_new();
    gtk_menu_shell_append(GTK_MENU_SHELL(tools), separator);
    gtk_widget_show(separator);
    const gchar *help_labels[] = {"Console AI Help…", "Editor / Project AI Help…", "AI Connections Help…"};
    const gchar *topics[] = {"console-ai.md", "editor-ai.md", "ai-connections.md"};
    for (guint i = 0; i < G_N_ELEMENTS(topics); i++)
    {
        GtkWidget *help = insight_ai_menu_item(help_labels[i]);
        g_signal_connect(help, "activate", G_CALLBACK(insight_help_show), (gpointer)topics[i]);
        gtk_menu_shell_append(GTK_MENU_SHELL(tools), help);
        gtk_widget_show_all(help);
    }
}
