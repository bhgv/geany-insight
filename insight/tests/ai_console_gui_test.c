/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verifies the console assistant, local API cancellation and guarded edit review.
 * RU: Проверяет помощника консоли, отмену через локальный API и контролируемый просмотр правок. */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "../desktop/ai_client.h"
#include "geany.h"
#include "document.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "vte.h"
#include <gio/gio.h>
#include <gdk/gdkkeysyms.h>
#include <string.h>
#define SEND(s,m,w,l) scintilla_send_message(s,m,w,l)
static GtkWidget *window,*assistant,*diff;
static GeanyDocument *source;
static gchar *path,*profile,*endpoint,*attachment_path,*received_path;static gint chooser_action;
static gboolean recovery_checked;static guint phase;static gint collapsed_height;
static gint64 after;
static GSubprocess *server;
static const gchar *base="int value = 1\n",*proposal="int value = 2;\n";
static GtkWidget *named(GtkWidget *w,const gchar *name) {
 if(!strcmp(name,"insight-ai-question")) name="insight-ai-answer";
 if(!g_strcmp0(gtk_widget_get_name(w),name)) return w;
 if(GTK_IS_NOTEBOOK(w)) { for(guint i=0;i<2;i++) { GtkWidget *action=gtk_notebook_get_action_widget(GTK_NOTEBOOK(w),i ? GTK_PACK_END:GTK_PACK_START);if(action) { GtkWidget *found=named(action,name);if(found) return found; } } }
 if(GTK_IS_MENU_ITEM(w)) { GtkWidget *m=gtk_menu_item_get_submenu(GTK_MENU_ITEM(w));if(m) { GtkWidget *v=named(m,name);if(v) return v; } }
 if(GTK_IS_CONTAINER(w)) { GList *list=gtk_container_get_children(GTK_CONTAINER(w));GtkWidget *v=NULL;for(GList *p=list;p && !v;p=p->next) v=named(p->data,name);g_list_free(list);return v; }return NULL;
}
static GtkWidget *top(const gchar *name) { GList *list=gtk_window_list_toplevels();GtkWidget *v=NULL;for(GList *p=list;p;p=p->next) if(gtk_widget_get_visible(p->data) && !g_strcmp0(gtk_widget_get_name(p->data),name)) v=p->data;g_list_free(list);return v; }
static void click(GtkWidget *w,const gchar *name) { GtkWidget *b=named(w,name);g_assert_nonnull(b);g_assert_true(gtk_widget_get_sensitive(b));gtk_button_clicked(GTK_BUTTON(b)); }
static gchar *prompt_text(GtkWidget *view) { GtkTextBuffer *buffer=gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));GtkTextIter a,z;gtk_text_buffer_get_iter_at_mark(buffer,&a,gtk_text_buffer_get_mark(buffer,"insight-ai-prompt-start"));gtk_text_buffer_get_end_iter(buffer,&z);return gtk_text_buffer_get_text(buffer,&a,&z,TRUE); }
static void prompt_replace(GtkWidget *view,const gchar *value) { GtkTextBuffer *buffer=gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));GtkTextIter a,z;gtk_text_buffer_begin_user_action(buffer);gtk_text_buffer_get_iter_at_mark(buffer,&a,gtk_text_buffer_get_mark(buffer,"insight-ai-prompt-start"));gtk_text_buffer_get_end_iter(buffer,&z);gtk_text_buffer_delete(buffer,&a,&z);gtk_text_buffer_insert(buffer,&a,value,-1);gtk_text_buffer_end_user_action(buffer); }
static void prompt_key(GtkWidget *view,guint keyval,guint modifiers) { GdkEvent *event=gdk_event_new(GDK_KEY_PRESS);event->key.window=g_object_ref(gtk_widget_get_window(view));event->key.keyval=keyval;event->key.state=modifiers;gboolean handled=FALSE;g_signal_emit_by_name(view,"key-press-event",event,&handled);g_assert_true(handled);gdk_event_free(event); }
static void assert_prompt(GtkWidget *view,const gchar *expected) { gchar *actual=prompt_text(view);g_assert_cmpstr(actual,==,expected);g_free(actual); }
static void prompt_menu(GtkWidget *view,const gchar *name) { GtkWidget *menu=gtk_menu_new();g_object_ref_sink(menu);g_signal_emit_by_name(view,"populate-popup",menu);GtkWidget *item=named(menu,name);g_assert_nonnull(item);g_assert_true(gtk_widget_get_sensitive(item));gtk_menu_item_activate(GTK_MENU_ITEM(item));gtk_widget_destroy(menu);g_object_unref(menu); }
static void draft_edits(GtkWidget *view) {
 GtkTextBuffer *buffer=gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));GtkTextIter a,z;gtk_text_buffer_get_start_iter(buffer,&a);gtk_text_buffer_get_iter_at_mark(buffer,&z,gtk_text_buffer_get_mark(buffer,"insight-ai-prompt-start"));gchar *prefix=gtk_text_buffer_get_text(buffer,&a,&z,TRUE);GtkTextIter anchor;gtk_text_buffer_get_iter_at_offset(buffer,&anchor,2);gtk_text_buffer_create_mark(buffer,"draft-history-anchor",&anchor,TRUE);
 prompt_replace(view,"First α\nsecond line");prompt_replace(view,"Second β");prompt_key(view,GDK_KEY_z,GDK_CONTROL_MASK);assert_prompt(view,"First α\nsecond line");prompt_key(view,GDK_KEY_y,GDK_CONTROL_MASK);assert_prompt(view,"Second β");prompt_key(view,GDK_KEY_z,GDK_CONTROL_MASK);prompt_replace(view,"New branch γ");prompt_key(view,GDK_KEY_z,GDK_CONTROL_MASK|GDK_SHIFT_MASK);assert_prompt(view,"New branch γ");
 prompt_replace(view,"Menu first");prompt_replace(view,"Menu second");prompt_menu(view,"insight-ai-console-undo");assert_prompt(view,"Menu first");prompt_menu(view,"insight-ai-console-redo");assert_prompt(view,"Menu second");prompt_menu(view,"insight-ai-console-select-prompt");g_assert_true(gtk_text_buffer_get_selection_bounds(buffer,&a,&z));gchar *selected=gtk_text_buffer_get_text(buffer,&a,&z,TRUE);g_assert_cmpstr(selected,==,"Menu second");g_free(selected);
 for(guint i=0;i<=70;i++) { gchar *step=g_strdup_printf("Draft %u",i);prompt_replace(view,step);g_free(step); }for(guint i=0;i<80;i++) prompt_key(view,GDK_KEY_z,GDK_CONTROL_MASK);assert_prompt(view,"Draft 6");for(guint i=0;i<80;i++) prompt_key(view,GDK_KEY_y,GDK_CONTROL_MASK);assert_prompt(view,"Draft 70");
 gtk_text_buffer_get_start_iter(buffer,&a);gtk_text_buffer_get_iter_at_mark(buffer,&z,gtk_text_buffer_get_mark(buffer,"insight-ai-prompt-start"));gchar *after=gtk_text_buffer_get_text(buffer,&a,&z,TRUE);g_assert_cmpstr(after,==,prefix);gtk_text_buffer_get_iter_at_mark(buffer,&anchor,gtk_text_buffer_get_mark(buffer,"draft-history-anchor"));g_assert_cmpint(gtk_text_iter_get_offset(&anchor),==,2);g_free(after);g_free(prefix);
}
static void entry(GtkWidget *w,const gchar *name,const gchar *value) { GtkWidget *v=named(w,name);g_assert_nonnull(v);if(!strcmp(name,"insight-ai-question")) prompt_replace(v,value);else gtk_entry_set_text(GTK_ENTRY(v),value); }
static gchar *text(GtkWidget *w,const gchar *name) { GtkTextBuffer *b=gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(w,name)));GtkTextIter a,z;gtk_text_buffer_get_bounds(b,&a,&z);return gtk_text_buffer_get_text(b,&a,&z,TRUE); }
static void source_is(const gchar *expected) { gchar *s=sci_get_contents(source->editor->sci,-1);g_assert_cmpstr(s,==,expected);g_free(s); }
static void capture(GtkWidget *w,const gchar *env) { if(!g_getenv(env)) return;GdkPixbuf *im=gdk_pixbuf_get_from_window(gtk_widget_get_window(w),0,0,gtk_widget_get_allocated_width(w),gtk_widget_get_allocated_height(w));g_assert_nonnull(im);g_assert_true(gdk_pixbuf_save(im,g_getenv(env),"jpeg",NULL,"quality","88",NULL));g_object_unref(im); }
static gboolean choose_file(gpointer data) {
 (void)data;if(!chooser_action) return G_SOURCE_CONTINUE;GList *windows=gtk_window_list_toplevels();for(GList *p=windows;p;p=p->next) if(GTK_IS_FILE_CHOOSER_DIALOG(p->data) && gtk_widget_get_visible(p->data)) { GtkWidget *d=p->data;if(chooser_action==1) { gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(d),attachment_path);chooser_action=3; }else if(chooser_action==2) { gchar *folder=g_path_get_dirname(received_path),*name=g_path_get_basename(received_path);gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(d),folder);gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d),name);g_free(folder);g_free(name);chooser_action=4; }else { gchar *selected=gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));if(!g_strcmp0(selected,chooser_action==3 ? attachment_path:received_path)) { chooser_action=0;gtk_dialog_response(GTK_DIALOG(d),GTK_RESPONSE_ACCEPT); }g_free(selected); }break; }g_list_free(windows);return G_SOURCE_CONTINUE;
}
static void drag_ai(GtkWidget *b) {
 GtkWidget *overlay=gtk_widget_get_parent(b);gint old_x=gtk_widget_get_margin_start(b);GdkEvent *event=gdk_event_new(GDK_BUTTON_PRESS);event->button.window=g_object_ref(gtk_widget_get_window(b));event->button.button=1;event->button.x_root=500;event->button.y_root=100;gboolean handled=FALSE;g_signal_emit_by_name(b,"button-press-event",event,&handled);g_assert_true(handled);gdk_event_free(event);
 event=gdk_event_new(GDK_MOTION_NOTIFY);event->motion.window=g_object_ref(gtk_widget_get_window(b));event->motion.x_root=100;event->motion.y_root=180;g_signal_emit_by_name(b,"motion-notify-event",event,&handled);gdk_event_free(event);
 event=gdk_event_new(GDK_BUTTON_RELEASE);event->button.window=g_object_ref(gtk_widget_get_window(b));event->button.button=1;g_signal_emit_by_name(b,"button-release-event",event,&handled);gdk_event_free(event);g_assert_cmpint(gtk_widget_get_margin_start(b),<,old_x);g_assert_cmpint(gtk_widget_get_margin_top(b),>=,0);g_assert_cmpint(gtk_widget_get_margin_top(b),<=,gtk_widget_get_allocated_height(overlay));
}
static void terminal_geometry(void) {
 GtkWidget *group=named(window,"insight-terminal-group"),*page=named(window,"insight-ssh-page"),*view=named(window,"insight-ssh-output"),*state=named(window,"insight-ssh-status"),*clip=gtk_widget_get_ancestor(state,GTK_TYPE_SCROLLED_WINDOW),*root=gtk_widget_get_parent(group);g_assert_true(GTK_IS_OVERLAY(root));g_assert_nonnull(clip);g_assert_true(gtk_widget_get_mapped(clip));g_assert_true(gtk_widget_get_parent(clip)==root);g_assert_null(named(page,"insight-panel-help-header"));gint page_y,view_y,x;g_assert_true(gtk_widget_translate_coordinates(page,root,0,0,&x,&page_y));g_assert_true(gtk_widget_translate_coordinates(view,root,0,0,&x,&view_y));g_assert_cmpint(view_y,<=,page_y+3);g_assert_cmpint(view_y+gtk_widget_get_allocated_height(view),>=,page_y+gtk_widget_get_allocated_height(page)-3);
 GtkAllocation allocation;gtk_widget_get_allocation(clip,&allocation);g_assert_true(gtk_widget_translate_coordinates(clip,root,0,0,&allocation.x,&allocation.y));g_printerr("terminal status actual=%d,%d %dx%d target=%d width=%d root=%dx%d\n",allocation.x,allocation.y,allocation.width,allocation.height,GPOINTER_TO_INT(g_object_get_data(G_OBJECT(clip),"terminal-status-target-x")),GPOINTER_TO_INT(g_object_get_data(G_OBJECT(clip),"terminal-status-target-width")),gtk_widget_get_allocated_width(root),gtk_widget_get_allocated_height(root));for(gint i=0;i<gtk_notebook_get_n_pages(GTK_NOTEBOOK(group));i++) { GtkWidget *tab=gtk_notebook_get_tab_label(GTK_NOTEBOOK(group),gtk_notebook_get_nth_page(GTK_NOTEBOOK(group),i));gint tx,ty;if(gtk_widget_translate_coordinates(tab,root,0,0,&tx,&ty)) g_assert_cmpint(allocation.x,>=,tx+gtk_widget_get_allocated_width(tab)); }g_assert_cmpint(allocation.width,>=,MIN(80,MAX(1,gtk_widget_get_allocated_width(root)-allocation.x)));g_assert_cmpint(allocation.height,>=,10);g_assert_cmpint(allocation.y+allocation.height,<=,view_y+3);g_assert_cmpint(allocation.x+allocation.width,<=,gtk_widget_get_allocated_width(root)+1);gchar *tooltip=gtk_widget_get_tooltip_text(clip);g_assert_cmpstr(tooltip,==,gtk_label_get_text(GTK_LABEL(state)));g_free(tooltip);
}
/* EN: Drive the console fixture until review and cancellation pass. data is unused.
 * RU: Управляет тестом консоли до проверки правки и отмены. data не используется. */
static gboolean step(gpointer data) {
 (void)data;
 if (phase == 7 && after)
 {
  if (g_get_monotonic_time() < after)
   return G_SOURCE_CONTINUE;
  g_assert_true(gtk_widget_get_sensitive(named(assistant, "insight-ai-stop")));
  click(assistant, "insight-ai-stop");
  after = 0;
  return G_SOURCE_CONTINUE;
 }
 if(phase && assistant && g_object_get_data(G_OBJECT(assistant),"insight-ai-busy")) return G_SOURCE_CONTINUE;
 switch(phase) {
 case 0: {
  source=document_get_current();if(!source || g_strcmp0(source->file_name,path)) return G_SOURCE_CONTINUE;
  window=gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
  GtkWidget *out=named(window,"insight-ssh-output");g_assert_nonnull(out);gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(out)),"source.c:1: error: expected ';' before end of input\n",-1);
  GtkTextBuffer *diagnostic=gtk_text_view_get_buffer(GTK_TEXT_VIEW(out));GtkTextIter begin,end;gtk_text_buffer_get_bounds(diagnostic,&begin,&end);gtk_text_buffer_select_range(diagnostic,&begin,&end);click(window,"insight-ssh-open-diagnostic");g_assert_true(document_get_current()==source);g_assert_cmpint(sci_get_current_line(source->editor->sci),==,0);g_assert_cmpfloat(gtk_widget_get_opacity(named(window,"insight-ssh-ai")),==,0.8);
  click(window,"insight-ssh-ai");assistant=top("insight-ai-window");g_assert_nonnull(assistant);
  g_assert_true(GTK_IS_WINDOW(assistant));g_assert_true(gtk_window_get_resizable(GTK_WINDOW(assistant)));g_assert_true(gtk_widget_get_toplevel(named(assistant,"insight-ai-question"))==assistant);g_assert_null(named(window,"insight-ai-window"));
  GtkWidget *child=named(window,"insight-ssh-session-1");while(gtk_widget_get_parent(child)) { GtkWidget *parent=gtk_widget_get_parent(child);if(GTK_IS_NOTEBOOK(parent)) gtk_notebook_set_current_page(GTK_NOTEBOOK(parent),gtk_notebook_page_num(GTK_NOTEBOOK(parent),child));child=parent; }
  GtkWidget *group=named(window,"insight-terminal-group");g_assert_true(GTK_IS_NOTEBOOK(group));g_assert_true(gtk_widget_get_parent(named(window,"insight-ssh-page"))==group);g_assert_true(gtk_widget_get_parent(named(window,"insight-tty-page"))==group);
  GtkWidget *options=named(assistant,"insight-ai-options"),*fold=named(assistant,"insight-ai-options-collapse");g_assert_nonnull(fold);gtk_notebook_set_current_page(GTK_NOTEBOOK(options),gtk_notebook_page_num(GTK_NOTEBOOK(options),fold));g_assert_true(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(options),"insight-ai-options-folded")));gtk_notebook_set_current_page(GTK_NOTEBOOK(options),0);g_assert_false(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(options),"insight-ai-options-folded")));
  click(assistant,"insight-ai-standard-0");gchar *staged=prompt_text(named(assistant,"insight-ai-question"));g_assert_nonnull(strstr(staged,"Diff / Merge"));g_free(staged);g_assert_null(g_object_get_data(G_OBJECT(assistant),"insight-ai-busy"));
  GtkWidget *same=assistant;click(window,"insight-ssh-ai");g_assert_true(same==top("insight-ai-window"));
  gchar *context=text(assistant,"insight-ai-context");g_assert_nonnull(strstr(context,"source.c:1"));g_free(context);
  gtk_combo_box_set_active(GTK_COMBO_BOX(named(assistant,"insight-ai-provider")),INSIGHT_AI_LM_STUDIO);entry(assistant,"insight-ai-endpoint",endpoint);entry(assistant,"insight-ai-model","mock-model");entry(assistant,"insight-ai-key","fixture-secret-key");click(assistant,"insight-ai-attach");chooser_action=1;click(assistant,"insight-ai-attach-files");entry(assistant,"insight-ai-question","Explain this compiler error and propose a correction.");click(assistant,"insight-ai-send");phase++;break;
 }
 case 1: {
  GdkMonitor *monitor=gdk_display_get_monitor_at_window(gtk_widget_get_display(assistant),gtk_widget_get_window(assistant));GdkRectangle work,frame;gdk_monitor_get_workarea(monitor,&work);gdk_window_get_frame_extents(gtk_widget_get_window(assistant),&frame);gint minimum,natural;gtk_widget_get_preferred_width(assistant,&minimum,&natural);g_printerr("AI frame %d,%d %dx%d work=%d,%d %dx%d minimum=%d natural=%d attempts=%u\n",frame.x,frame.y,frame.width,frame.height,work.x,work.y,work.width,work.height,minimum,natural,GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(assistant),"insight-ai-fit-attempts")));g_assert_cmpint(frame.x,>=,work.x);g_assert_cmpint(frame.y,>=,work.y);g_assert_cmpint(frame.x+frame.width,<=,work.x+work.width);g_assert_cmpint(frame.y+frame.height,<=,work.y+work.height);GtkWidget *header=gtk_window_get_titlebar(GTK_WINDOW(assistant));g_assert_nonnull(named(header,"insight-ai-window-minimize"));g_assert_nonnull(named(header,"insight-ai-window-maximize"));g_assert_nonnull(named(header,"insight-ai-window-close"));
  terminal_geometry();GtkWidget *console=named(assistant,"insight-ai-answer");GtkTextBuffer *chat=gtk_text_view_get_buffer(GTK_TEXT_VIEW(console));GtkTextIter start,end;gtk_text_buffer_get_start_iter(chat,&start);end=start;gtk_text_iter_forward_chars(&end,3);g_assert_false(gtk_text_buffer_delete_interactive(chat,&start,&end,TRUE));prompt_replace(console,"editable tail");gtk_text_buffer_get_end_iter(chat,&end);g_assert_true(gtk_text_buffer_insert_interactive(chat,&end," + edit",-1,TRUE));gchar *tail=prompt_text(console);g_assert_cmpstr(tail,==,"editable tail + edit");g_free(tail);draft_edits(console);
  GtkWidget *options=named(assistant,"insight-ai-options"),*model=named(assistant,"insight-ai-model"),*python=named(assistant,"insight-ai-python");g_assert_cmpint(gtk_widget_get_allocated_width(model),>=,70);g_assert_cmpint(gtk_widget_get_allocated_width(python),>=,70);gchar *tip=gtk_widget_get_tooltip_text(model);g_assert_nonnull(tip);g_free(tip);GtkWidget *fold=named(assistant,"insight-ai-options-collapse");collapsed_height=gtk_widget_get_allocated_height(console);gtk_notebook_set_current_page(GTK_NOTEBOOK(options),gtk_notebook_page_num(GTK_NOTEBOOK(options),fold));
  gchar *long_status=g_strnfill(2000,'S');gtk_label_set_text(GTK_LABEL(named(window,"insight-ssh-status")),long_status);g_free(long_status);drag_ai(named(window,"insight-ssh-ai"));
  gchar *answer=text(assistant,"insight-ai-answer");g_assert_nonnull(strstr(answer,"Mock analysis"));g_free(answer);g_assert_true(gtk_text_view_get_editable(GTK_TEXT_VIEW(named(assistant,"insight-ai-answer"))));
  GtkWidget *requests=named(assistant,"insight-ai-request-history");g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(GTK_COMBO_BOX(requests)),NULL),==,1);entry(assistant,"insight-ai-question","");gtk_combo_box_set_active(GTK_COMBO_BOX(requests),0);gchar *staged_prompt=prompt_text(named(assistant,"insight-ai-question"));g_assert_cmpstr(staged_prompt,==,"Explain this compiler error and propose a correction.");g_free(staged_prompt);click(assistant,"insight-ai-frequent-0");staged_prompt=prompt_text(named(assistant,"insight-ai-question"));g_assert_cmpstr(staged_prompt,==,"Explain this compiler error and propose a correction.");g_free(staged_prompt);
  GtkWidget *history=named(assistant,"insight-ai-answer-history");g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(GTK_COMBO_BOX(history)),NULL),==,1);g_assert_nonnull(named(assistant,"insight-ai-options"));g_assert_true(gtk_widget_get_sensitive(named(assistant,"insight-ai-save-file")));chooser_action=2;click(assistant,"insight-ai-save-file");gchar *received=NULL;g_assert_true(g_file_get_contents(received_path,&received,NULL,NULL));g_assert_cmpstr(received,==,"fixture attachment\n");g_free(received);
  click(assistant,"insight-ai-insert");g_assert_nonnull(strstr(gtk_label_get_text(GTK_LABEL(named(assistant,"insight-ai-status"))),"Cannot insert"));source_is(base);
  gchar *config=g_build_filename(profile,"insight-ai.conf",NULL),*saved=NULL;g_assert_true(g_file_get_contents(config,&saved,NULL,NULL));g_assert_null(strstr(saved,"fixture-secret-key"));g_assert_null(strstr(saved,"compiler error"));g_assert_null(strstr(saved,"int value"));g_free(config);g_free(saved);
  after=g_get_monotonic_time()+200*G_TIME_SPAN_MILLISECOND;phase++;break;
 }
 case 2:
  if(g_get_monotonic_time()<after) { break; }
  terminal_geometry();g_assert_cmpint(gtk_widget_get_allocated_height(named(assistant,"insight-ai-answer")),>,collapsed_height);GtkWidget *options=named(assistant,"insight-ai-options");g_assert_cmpint(gtk_widget_get_allocated_height(options),<,60);gtk_notebook_set_current_page(GTK_NOTEBOOK(options),0);capture(GTK_IS_WINDOW(assistant) ? assistant:window,"GEANY_CONSOLE_AI_CAPTURE");click(assistant,"insight-ai-review");diff=top("insight-diff-window");g_assert_nonnull(diff);
  GtkWidget *tabs=named(diff,"insight-diff-toolbar-tabs");g_assert_nonnull(named(diff,"insight-ai-options-collapse"));gchar *followup_tip=gtk_widget_get_tooltip_text(named(diff,"insight-diff-ai-question"));g_assert_nonnull(followup_tip);g_free(followup_tip);g_assert_true(gtk_widget_get_ancestor(named(diff,"insight-diff-ai-question"),GTK_TYPE_NOTEBOOK)==tabs);g_assert_true(gtk_widget_get_ancestor(named(diff,"insight-diff-ai-apply"),GTK_TYPE_NOTEBOOK)==tabs);phase++;break;
 case 3: {
  if(!gtk_widget_get_sensitive(named(diff,"insight-diff-ai-apply"))) break;
  gchar *left=text(diff,"insight-diff-left"),*right=text(diff,"insight-diff-right"),*explanation=text(diff,"insight-diff-ai-explanation");g_assert_cmpstr(left,==,base);g_assert_cmpstr(right,==,proposal);g_assert_nonnull(strstr(explanation,"Mock analysis"));g_free(left);g_free(right);g_free(explanation);
  g_assert_false(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(named(diff,"insight-diff-ai-tools"))));gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(diff,"insight-diff-ai-tools")),TRUE);g_assert_true(gtk_widget_get_visible(gtk_widget_get_parent(named(diff,"insight-diff-replacement"))));gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(diff,"insight-diff-ai-tools")),FALSE);click(diff,"insight-diff-all-right");entry(diff,"insight-diff-ai-question","Why is this terminator required?");click(diff,"insight-diff-ai-ask");after=g_get_monotonic_time()+200*G_TIME_SPAN_MILLISECOND;phase++;break;
 }
 case 4: {
  if(g_get_monotonic_time()<after) { break; }
  GtkWidget *history=named(assistant,"insight-ai-answer-history");g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(GTK_COMBO_BOX(history)),NULL),==,2);gtk_combo_box_set_active(GTK_COMBO_BOX(history),0);g_assert_true(gtk_widget_get_sensitive(named(assistant,"insight-ai-review")));gtk_combo_box_set_active(GTK_COMBO_BOX(history),1);
  gtk_window_present(GTK_WINDOW(diff));after=g_get_monotonic_time()+200*G_TIME_SPAN_MILLISECOND;phase++;break;
 }
 case 5: {
  if(g_get_monotonic_time()<after) { break; }
  capture(diff,"GEANY_AI_REVIEW_CAPTURE");source_is(base);
  sci_set_text(source->editor->sci,"later source edit\n");click(diff,"insight-diff-ai-apply");source_is("later source edit\n");SEND(source->editor->sci,SCI_UNDO,0,0);source_is(base);
  SEND(source->editor->sci,SCI_SETREADONLY,TRUE,0);click(diff,"insight-diff-ai-apply");source_is(base);SEND(source->editor->sci,SCI_SETREADONLY,FALSE,0);
  click(diff,"insight-diff-ai-apply");source_is(proposal);SEND(source->editor->sci,SCI_UNDO,0,0);source_is(base);SEND(source->editor->sci,SCI_REDO,0,0);source_is(proposal);
  gchar *disk=NULL;g_assert_true(g_file_get_contents(path,&disk,NULL,NULL));g_assert_cmpstr(disk,==,base);g_free(disk);gtk_widget_destroy(diff);diff=NULL;
  click(assistant,"insight-ai-review");diff=top("insight-diff-window");g_assert_nonnull(diff);click(diff,"insight-diff-cancel");phase++;break;
 }
 case 6:
  if(gtk_widget_get_sensitive(named(diff,"insight-diff-cancel"))) break;
  g_assert_false(gtk_widget_get_sensitive(named(diff,"insight-diff-ai-apply")));gtk_widget_destroy(diff);diff=NULL;entry(assistant,"insight-ai-model","slow");entry(assistant,"insight-ai-question","Why is this terminator required?");click(assistant,"insight-ai-send");prompt_key(named(assistant,"insight-ai-answer"),GDK_KEY_z,GDK_CONTROL_MASK);assert_prompt(named(assistant,"insight-ai-answer"),"");after=g_get_monotonic_time()+400*G_TIME_SPAN_MILLISECOND;phase++;break;
 case 7:
  if(!recovery_checked) { assert_prompt(named(assistant,"insight-ai-answer"),"Why is this terminator required?");recovery_checked=TRUE;entry(assistant,"insight-ai-model","fail");click(assistant,"insight-ai-send");entry(assistant,"insight-ai-question","Newer unsent draft");break; }
  assert_prompt(named(assistant,"insight-ai-answer"),"Newer unsent draft");g_assert_nonnull(strstr(gtk_label_get_text(GTK_LABEL(named(assistant,"insight-ai-status"))),"503"));
  g_assert_false(gtk_widget_get_sensitive(named(assistant,"insight-ai-review")));gtk_widget_destroy(assistant);assistant=NULL;
  click(window,"insight-ssh-ai");assistant=top("insight-ai-window");GtkWidget *requests=named(assistant,"insight-ai-request-history");g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(GTK_COMBO_BOX(requests)),NULL),==,2);gtk_combo_box_set_active(GTK_COMBO_BOX(requests),0);entry(assistant,"insight-ai-question","Edited before explicit Send");g_assert_null(g_object_get_data(G_OBJECT(assistant),"insight-ai-busy"));click(assistant,"insight-ai-history-delete");g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(GTK_COMBO_BOX(requests)),NULL),==,1);gtk_widget_destroy(assistant);click(window,"insight-ssh-ai");assistant=top("insight-ai-window");requests=named(assistant,"insight-ai-request-history");g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(GTK_COMBO_BOX(requests)),NULL),==,1);click(assistant,"insight-ai-history-clear");g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(GTK_COMBO_BOX(requests)),NULL),==,0);gtk_widget_destroy(assistant);assistant=NULL;

#ifdef HAVE_VTE
  g_assert_cmpfloat(gtk_widget_get_opacity(named(window,"insight-local-ai")),==,0.8);click(window,"insight-local-ai");assistant=top("insight-ai-window");g_assert_nonnull(assistant);g_assert_nonnull(named(assistant,"insight-ai-request-history"));g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(GTK_COMBO_BOX(named(assistant,"insight-ai-request-history"))),NULL),==,0);gtk_widget_destroy(assistant);assistant=NULL;
  GtkWidget *terminal=named(window,"insight-local-terminal");g_assert_nonnull(terminal);GList *menus=gtk_menu_get_for_attach_widget(terminal);g_assert_nonnull(menus);GtkWidget *item=named(menus->data,"insight-terminal-ai");g_assert_nonnull(item);gtk_menu_item_activate(GTK_MENU_ITEM(item));assistant=top("insight-ai-window");g_assert_nonnull(assistant);g_assert_nonnull(named(assistant,"insight-ai-context"));gtk_widget_destroy(assistant);assistant=NULL;
#endif
  GtkWidget *tty=named(window,"insight-tty-ai-1");g_assert_nonnull(tty);g_assert_cmpfloat(gtk_widget_get_opacity(tty),==,0.8);click(window,"insight-tty-ai-1");assistant=top("insight-ai-window");g_assert_nonnull(assistant);gchar *tty_context=text(assistant,"insight-ai-context");g_assert_nonnull(strstr(tty_context,"TTY / RS-232 terminal 1"));g_free(tty_context);gtk_widget_destroy(assistant);assistant=NULL;
  gtk_menu_item_activate(GTK_MENU_ITEM(named(window,"insight-ai-menu")));assistant=top("insight-ai-window");g_assert_nonnull(assistant);entry(assistant,"insight-ai-model","slow");entry(assistant,"insight-ai-question","Cancel safely on close");click(assistant,"insight-ai-send");gtk_widget_destroy(assistant);assistant=NULL;after=g_get_monotonic_time()+300*G_TIME_SPAN_MILLISECOND;phase++;break;
 case 8:
  if(g_get_monotonic_time()<after) { break; }
  document_set_text_changed(source,FALSE);g_subprocess_force_exit(server);g_subprocess_wait(server,NULL,NULL);g_object_unref(server);g_print("Console AI native GUI: SSH output, compatible API, key privacy, explicit source attachment, command insertion without execution, Diff/Merge explanation and follow-up, stale/read-only guards, one Undo, unchanged disk, cancellation, local VTE and close while pending passed\n");gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window,"menu_quit1")));return G_SOURCE_REMOVE;
 }
 return G_SOURCE_CONTINUE;
}
static gboolean timeout(gpointer p) { (void)p;g_error("Console AI timeout phase %u",phase);return G_SOURCE_REMOVE; }
int main(int argc,char **argv) {
 if(!g_getenv("GEANY_RUN_GUI_TESTS") || !g_getenv("DISPLAY")) { return 77; }
 g_assert_cmpint(argc,==,2);GError *error=NULL;server=g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE,&error,"python3","-I",argv[1],NULL);g_assert_no_error(error);GDataInputStream *stream=g_data_input_stream_new(g_subprocess_get_stdout_pipe(server));gchar *port=g_data_input_stream_read_line(stream,NULL,NULL,&error);g_assert_no_error(error);g_assert_nonnull(port);endpoint=g_strdup_printf("http://127.0.0.1:%s/v1/chat/completions",port);g_free(port);g_object_unref(stream);
 gchar *dir=g_dir_make_tmp("console-ai-native-XXXXXX",NULL);profile=g_build_filename(dir,"profile",NULL);path=g_build_filename(dir,"source.c",NULL);attachment_path=g_build_filename(dir,"notes.txt",NULL);received_path=g_build_filename(dir,"received.txt",NULL);g_assert_true(g_file_set_contents(attachment_path,"compiler notes\n",-1,NULL));g_timeout_add(150,choose_file,NULL);g_assert_true(g_file_set_contents(path,base,-1,NULL));gchar *args[]={"console-ai-native","--new-instance","--no-session","--config",profile,path,NULL};g_log_set_always_fatal(G_LOG_FATAL_MASK|G_LOG_LEVEL_CRITICAL);g_timeout_add(100,step,NULL);g_timeout_add_seconds(50,timeout,NULL);return main_lib(6,args);
}
