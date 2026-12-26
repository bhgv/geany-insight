/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verifies production AI profile settings and local or parallel provider selection.
 * RU: Проверяет настройки профилей ИИ и выбор домашнего или параллельного подключения. */
#include "../desktop/ai_client.h"
#include "geany.h"
#include "document.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <glib/gstdio.h>
#include <string.h>
#define SEND(s,m,w,l) scintilla_send_message(s,m,w,l)
static GtkWidget *window,*assistant,*manager,*comparison,*diff,*review;static GeanyDocument *source;static GSubprocess *server;static gchar *endpoint,*config;static guint phase,ticks,variant_step;static gboolean editor_sent;
static GtkWidget *named(GtkWidget *w,const gchar *name) { if(!g_strcmp0(gtk_widget_get_name(w),name)) return w;if(GTK_IS_MENU_ITEM(w)) { GtkWidget *sub=gtk_menu_item_get_submenu(GTK_MENU_ITEM(w));if(sub) { GtkWidget *f=named(sub,name);if(f) return f; } }if(GTK_IS_CONTAINER(w)) { GList *children=gtk_container_get_children(GTK_CONTAINER(w));GtkWidget *found=NULL;for(GList *p=children;p && !found;p=p->next) found=named(p->data,name);g_list_free(children);return found; }return NULL; }
static GtkWidget *top(const gchar *name) { GList *windows=gtk_window_list_toplevels();GtkWidget *found=NULL;for(GList *p=windows;p;p=p->next) if(gtk_widget_get_visible(p->data) && !g_strcmp0(gtk_widget_get_name(p->data),name)) found=p->data;g_list_free(windows);return found; }
static void click(GtkWidget *root,const gchar *name) { GtkWidget *b=named(root,name);g_assert_nonnull(b);if(!gtk_widget_get_sensitive(b)) g_error("Disabled AI test control %s at phase %u",name,phase);gtk_button_clicked(GTK_BUTTON(b)); }
static void entry(GtkWidget *root,const gchar *name,const gchar *value) { GtkWidget *e=named(root,name);g_assert_nonnull(e);gtk_entry_set_text(GTK_ENTRY(e),value); }
static gchar *text(GtkWidget *root,const gchar *name) { GtkWidget *view=named(root,name);g_assert_nonnull(view);GtkTextIter a,b;GtkTextBuffer *buffer=gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));gtk_text_buffer_get_bounds(buffer,&a,&b);return gtk_text_buffer_get_text(buffer,&a,&b,TRUE); }
static gchar *page_text(GtkWidget *page) { if(GTK_IS_TEXT_VIEW(page)) { GtkTextIter a,b;GtkTextBuffer *buffer=gtk_text_view_get_buffer(GTK_TEXT_VIEW(page));gtk_text_buffer_get_bounds(buffer,&a,&b);return gtk_text_buffer_get_text(buffer,&a,&b,TRUE); }if(GTK_IS_CONTAINER(page)) { GList *children=gtk_container_get_children(GTK_CONTAINER(page));gchar *found=NULL;for(GList *p=children;p && !found;p=p->next) found=page_text(p->data);g_list_free(children);return found; }return NULL; }
static gboolean answers_ready(void) { comparison=top("insight-ai-comparison-window");if(!comparison) return FALSE;GtkWidget *tabs=named(comparison,"insight-ai-comparison-tabs");g_assert_cmpint(gtk_notebook_get_n_pages(GTK_NOTEBOOK(tabs)),==,2);for(guint i=0;i<2;i++) { gchar *value=page_text(gtk_notebook_get_nth_page(GTK_NOTEBOOK(tabs),i));gboolean ready=value && strstr(value,"concurrent answer");g_free(value);if(!ready) return FALSE; }return TRUE; }
static void choose(gint page) { GtkWidget *tabs=named(comparison,"insight-ai-comparison-tabs");gtk_notebook_set_current_page(GTK_NOTEBOOK(tabs),page);g_assert_true(gtk_widget_get_sensitive(gtk_dialog_get_widget_for_response(GTK_DIALOG(comparison),GTK_RESPONSE_ACCEPT)));gtk_dialog_response(GTK_DIALOG(comparison),GTK_RESPONSE_ACCEPT); }
static void menu(const gchar *name) { GtkWidget *item=named(window,name);g_assert_nonnull(item);gtk_menu_item_activate(GTK_MENU_ITEM(item)); }
static gboolean step(gpointer unused) {
 (void)unused;if(++ticks>160) g_error("AI profiles timeout phase %u",phase);
 if(phase==0) { source=document_get_current();if(!source) return G_SOURCE_CONTINUE;window=gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));if(!named(window,"insight-ai-lookup-menu")) return G_SOURCE_CONTINUE;SEND(source->editor->sci,SCI_SETSEL,0,3);menu("insight-ai-lookup-menu");assistant=top("insight-ai-window");g_assert_nonnull(assistant);gchar *context=text(assistant,"insight-ai-context");g_assert_cmpstr(context,==,"int");g_free(context);click(assistant,"insight-ai-connections");manager=top("insight-ai-profiles-window");g_assert_nonnull(manager);
  entry(manager,"insight-ai-profile-name","Left");entry(manager,"insight-ai-profile-endpoint",endpoint);entry(manager,"insight-ai-profile-model","left");entry(manager,"insight-ai-profile-key","secret-left");entry(manager,"insight-ai-profile-env","");click(manager,"insight-ai-profile-update");entry(manager,"insight-ai-profile-name","Right");entry(manager,"insight-ai-profile-model","right");entry(manager,"insight-ai-profile-key","secret-right");click(manager,"insight-ai-profile-add");
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(manager,"insight-ai-profile-remember")),TRUE);click(manager,"insight-ai-profile-update");gchar *raw=NULL;g_assert_true(g_file_get_contents(config,&raw,NULL,NULL));g_assert_nonnull(strstr(raw,"secret-right"));g_assert_null(strstr(raw,"secret-left"));g_free(raw);gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(manager,"insight-ai-profile-remember")),FALSE);click(manager,"insight-ai-profile-update");g_assert_true(g_file_get_contents(config,&raw,NULL,NULL));g_assert_null(strstr(raw,"secret-right"));g_assert_null(strstr(raw,"secret-left"));g_free(raw);
  gtk_widget_destroy(manager);gtk_combo_box_set_active(GTK_COMBO_BOX(named(assistant,"insight-ai-shared-profile")),2);click(assistant,"insight-ai-attach");click(assistant,"insight-ai-send");phase++;return G_SOURCE_CONTINUE;
 }
 if(phase==1) { if(!answers_ready()) return G_SOURCE_CONTINUE;choose(1);phase++;return G_SOURCE_CONTINUE; }
 if(phase==2) { if(g_object_get_data(G_OBJECT(assistant),"insight-ai-busy")) return G_SOURCE_CONTINUE;gchar *answer=text(assistant,"insight-ai-answer");g_assert_nonnull(strstr(answer,"answer right"));g_free(answer);click(assistant,"insight-ai-review");diff=top("insight-diff-window");g_assert_nonnull(diff);phase++;return G_SOURCE_CONTINUE; }
 if(phase==3) {
  if(!gtk_widget_get_sensitive(named(diff,"insight-diff-ai-apply"))) return G_SOURCE_CONTINUE;
  GtkWidget *left_choice=named(diff,"insight-diff-answer-left"),*right_choice=named(diff,"insight-diff-answer-right"),*tabs=named(diff,"insight-diff-toolbar-tabs");g_assert_nonnull(left_choice);g_assert_nonnull(right_choice);g_assert_true(GTK_IS_NOTEBOOK(tabs));g_assert_cmpint(gtk_notebook_get_n_pages(GTK_NOTEBOOK(tabs)),==,9);g_assert_true(gtk_widget_get_ancestor(named(diff,"insight-diff-ai-apply"),GTK_TYPE_NOTEBOOK)==tabs);g_assert_true(gtk_widget_get_ancestor(named(diff,"insight-diff-ai-question"),GTK_TYPE_NOTEBOOK)==tabs);
  gchar *left=text(diff,"insight-diff-left"),*right=text(diff,"insight-diff-right");
  if(variant_step==0) {
   const gchar *names[]={"insight-diff-left","insight-diff-right","insight-diff-result"};for(guint i=0;i<3;i++) { GtkTextBuffer *buffer=gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(diff,names[i])));if(!gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(buffer),"insight-syntax-5")) { g_free(left);g_free(right);return G_SOURCE_CONTINUE; } }
   g_assert_cmpstr(right,==,"int value = 3;\n");GtkTextBuffer *result=gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(diff,"insight-diff-result")));gtk_text_buffer_set_text(result,"int value = 30;\n",-1);gtk_combo_box_set_active(GTK_COMBO_BOX(right_choice),0);
  }else if(variant_step==1) { g_assert_cmpstr(right,==,"int value = 2;\n");gtk_combo_box_set_active(GTK_COMBO_BOX(left_choice),2); }
  else if(variant_step==2) { g_assert_cmpstr(left,==,"int value = 3;\n");g_assert_cmpstr(right,==,"int value = 2;\n");gtk_combo_box_set_active(GTK_COMBO_BOX(left_choice),0); }
  else if(variant_step==3) { g_assert_cmpstr(left,==,"int value = 1\n");gtk_combo_box_set_active(GTK_COMBO_BOX(right_choice),1); }
  else { g_assert_cmpstr(right,==,"int value = 30;\n");gtk_widget_destroy(diff);menu("insight-editor-ai-menu");review=top("insight-editor-ai-window");g_assert_nonnull(review);g_assert_cmpint(gtk_combo_box_get_active(GTK_COMBO_BOX(named(review,"insight-ai-shared-profile"))),==,2);GtkWidget *prompt=named(review,"insight-editor-ai-prompt");g_assert_nonnull(prompt);gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(prompt)),"Document and comment this source",-1);phase++; }
  variant_step++;g_free(left);g_free(right);return G_SOURCE_CONTINUE;
 }
 if(phase==4) { if(!editor_sent) { if(!gtk_widget_get_sensitive(named(review,"insight-diff-ai-apply"))) return G_SOURCE_CONTINUE;click(review,"insight-editor-ai-send");editor_sent=TRUE; }if(!answers_ready()) return G_SOURCE_CONTINUE;choose(0);phase++;return G_SOURCE_CONTINUE; }
 if(phase==5) { if(!gtk_widget_get_sensitive(named(review,"insight-diff-ai-apply")) || g_object_get_data(G_OBJECT(review),"insight-editor-ai-busy")) return G_SOURCE_CONTINUE;gchar *right=text(review,"insight-diff-right");g_assert_cmpstr(right,==,"int value = 2;\n");g_free(right);gtk_widget_destroy(review);GtkTextBuffer *buffer=gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(assistant,"insight-ai-answer")));GtkTextIter start,end;gtk_text_buffer_get_iter_at_mark(buffer,&start,gtk_text_buffer_get_mark(buffer,"insight-ai-prompt-start"));gtk_text_buffer_get_end_iter(buffer,&end);gtk_text_buffer_delete(buffer,&start,&end);gtk_text_buffer_insert(buffer,&start,"Cancel this parallel request safely",-1);click(assistant,"insight-ai-send");comparison=top("insight-ai-comparison-window");g_assert_nonnull(comparison);click(assistant,"insight-ai-stop");phase++;return G_SOURCE_CONTINUE; }
 if(phase==6) { if(g_object_get_data(G_OBJECT(assistant),"insight-ai-busy")) return G_SOURCE_CONTINUE;g_assert_null(top("insight-ai-comparison-window"));gchar *code=sci_get_contents(source->editor->sci,-1);g_assert_cmpstr(code,==,"int value = 1\n");g_free(code);g_assert_false(SEND(source->editor->sci,SCI_CANUNDO,0,0));gtk_widget_destroy(assistant);menu("insight-ai-connections-menu");manager=top("insight-ai-profiles-window");click(manager,"insight-panel-help");GtkWidget *help=top("insight-help-viewer");g_assert_nonnull(help);click(help,"insight-help-ai");assistant=top("insight-ai-window");g_assert_nonnull(assistant);gchar *context=text(assistant,"insight-ai-context");g_assert_cmpuint(strlen(context),>,200);g_assert_nonnull(strstr(context,"HTTP"));g_free(context);g_assert_cmpint(gtk_combo_box_get_active(GTK_COMBO_BOX(named(assistant,"insight-ai-shared-profile"))),==,2);gtk_widget_destroy(assistant);gtk_widget_destroy(help);gtk_widget_destroy(manager);g_subprocess_force_exit(server);g_subprocess_wait(server,NULL,NULL);g_object_unref(server);g_print("Shared AI profiles GUI: selection lookup, common console/editor profiles, optional key storage/privacy, genuinely parallel requests, choosing answers into guarded diff variants and cancellation passed\n");gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window,"menu_quit1")));return G_SOURCE_REMOVE; }
 return G_SOURCE_CONTINUE;
}
#include "ai_home_gui.inc"
#include "ai_home_hub_gui.inc"
#include "ai_home_dialog_gui.inc"

/* EN: Fail a stalled GTK fixture at its current phase. data is unused.
 * RU: Завершает зависшую проверку GTK с номером текущего этапа. data не используется. */
static gboolean profile_test_timeout(G_GNUC_UNUSED gpointer data)
{
 g_error("AI profile fixture stalled in phase %u", phase);
 return G_SOURCE_REMOVE;
}

/* EN: Start the fixture server from argv and run the requested profile test. argc counts its arguments.
 * RU: Запускает тестовый сервер из argv и проверяет нужный сценарий профилей. argc задаёт число аргументов. */
int main(int argc, char **argv)
{
 if (!g_getenv("GEANY_RUN_GUI_TESTS") || !g_getenv("DISPLAY"))
  return 77;
 const gboolean home = argc == 3 && !strcmp(argv[2], "--home");
 const gboolean hub = argc == 3 && !strcmp(argv[2], "--hub");
 const gboolean dialog = argc == 3 && !strcmp(argv[2], "--dialog");
 g_assert_true(argc == 2 || home || hub || dialog);
 GError *error = NULL;
 server = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE, &error, "python3", "-I", argv[1],
  hub ? "--wizard" : NULL, NULL);
 g_assert_no_error(error);
 GDataInputStream *stream = g_data_input_stream_new(g_subprocess_get_stdout_pipe(server));
 g_data_input_stream_set_newline_type(stream, G_DATA_STREAM_NEWLINE_TYPE_ANY);
 gchar *port = g_data_input_stream_read_line(stream, NULL, NULL, &error);
 g_assert_no_error(error);
 g_assert_nonnull(port);
 g_assert_cmpuint(strspn(port, "0123456789"), ==, strlen(port));
 endpoint = g_strdup_printf("http://127.0.0.1:%s/v1/chat/completions", port);
 g_free(port);
 g_object_unref(stream);

 gchar *dir = g_dir_make_tmp("ai-profiles-XXXXXX", NULL);
 gchar *path = g_build_filename(dir, "source.c", NULL);
 gchar *settings = g_build_filename(dir, "geany.conf", NULL);
 config = g_build_filename(dir, "insight-ai-profiles.conf", NULL);
 g_assert_true(g_file_set_contents(path, "int value = 1\n", -1, NULL));
 if (dialog)
  write_dialog_profiles(config, endpoint);
 g_assert_true(g_file_set_contents(settings, "[geany]\nconfirm_exit=false\n", -1, NULL));
 gchar *args[] = { "ai-profiles", "--new-instance", "--no-session", "--config", dir, path, NULL };
 g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
 g_timeout_add_seconds(45, profile_test_timeout, NULL);
 g_timeout_add(250, dialog ? home_dialog_step : hub ? home_hub_step : home ? home_settings_step : step, NULL);
 return main_lib(6, args);
}
