/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef INSIGHT_AI_H
#define INSIGHT_AI_H
#include <gtk/gtk.h>
#include "insight-ai-project.h"
typedef gboolean (*InsightAiInsert)(const gchar *,gpointer);
void insight_ai_init(void);
GtkWidget *insight_ai_tools_menu(void);
GtkWidget *insight_ai_menu_item(const gchar *label);
void insight_ai_help_question(const gchar *context,const gchar *question);
void insight_ai_window_modes(void);
gchar *insight_ai_history_path(const gchar *);
void insight_ai_lookup_for(const gchar *,const gchar *,const gchar *,const gchar *);
GtkWidget *insight_ai_terminal_open(const gchar *,const gchar *,const gchar *,GtkWidget *,InsightAiInsert,gpointer);
GtkWidget *insight_ai_embed(GtkWidget *,const gchar *,const gchar *,GtkWidget *,InsightAiInsert,gpointer);
gboolean insight_ai_context_update(GtkWidget *,const gchar *);
gchar *insight_ai_suggested_command(GtkWidget *);
void insight_ai_lookup(const gchar *,const gchar *,const gchar *);
GtkWidget *insight_ai_open(const gchar *,const gchar *,GtkWidget *,InsightAiInsert,gpointer);
void insight_ai_open_source_generator(InsightAiSourceMode mode);
void insight_ai_editor_popup_init(void);
void insight_ai_open_experiment(void);
void insight_ai_open_trace_experiment(const gchar *context);
void insight_ai_open_project_selection(const gchar *origin, const gchar *context, const gchar *question);
void insight_ai_open_source_diagnostics(const gchar *context, const gchar *question);
void insight_ai_open_console_errors(const gchar *text, const gchar *directory);
void insight_ai_open_compiler_errors(void);
void insight_ai_open_search_repeat(const gchar *question, const gchar *baseline, const gchar *experiment);
void insight_ai_open_search(GtkWidget *parent, gboolean project, const gchar *origin,
 const gchar *context, const gchar *question);
#endif
