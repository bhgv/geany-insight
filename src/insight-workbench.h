/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef GEANY_INSIGHT_WORKBENCH_H
#define GEANY_INSIGHT_WORKBENCH_H
#include <glib.h>
#include <gtk/gtk.h>
#include "../insight/desktop/project_report.h"
#include "../insight/desktop/source_mask.h"
struct SCNotification;
struct GeanyEditor;
struct GeanyDocument;
typedef enum
{
    INSIGHT_DEBUG_PAUSE, INSIGHT_DEBUG_CONTINUE, INSIGHT_DEBUG_INTO,
    INSIGHT_DEBUG_OVER, INSIGHT_DEBUG_OUT, INSIGHT_DEBUG_RUN, INSIGHT_DEBUG_STOP,
    INSIGHT_DEBUG_COMMAND_COUNT
} InsightDebugCommand;
typedef void (*InsightDebugPoint)(const gchar *filename, guint line, gpointer data);
void insight_debug_register(GtkWidget *window, GtkWidget *ready, InsightDebugPoint toggle,
                            gpointer data, GtkWidget *const commands[INSIGHT_DEBUG_COMMAND_COUNT]);
gboolean insight_debug_active(void);
gboolean insight_debug_toggle(const gchar *filename, guint line);
gboolean insight_debug_toggle_current(void);
gchar *insight_debug_value_tooltip(const gchar *filename, const gchar *name);
#define INSIGHT_TEMPLATE_COMPLETION_LIST 74
gboolean insight_workbench_complete_template(struct GeanyEditor *,gint);
GPtrArray *insight_workbench_completion_templates(struct GeanyEditor *,const gchar *,gboolean,guint64 *);
gboolean insight_workbench_completion_template_insert(struct GeanyEditor *,const gchar *,gint,gint,guint64);
void insight_workbench_template_selected(struct GeanyEditor *,const gchar *);
gboolean insight_workbench_show_file_search(void);
gboolean insight_workbench_show_project_search(const gchar *text, const gchar *dir);
gboolean insight_workbench_find_usage(const gchar *text, guint flags, gboolean session);
gboolean insight_workbench_focus_file_symbols(void);
gboolean insight_workbench_file_find_again(gboolean);
void insight_workbench_source_link_notify(struct GeanyEditor *,struct SCNotification *);
gboolean insight_workbench_source_link_key(GdkEventKey *);
void insight_workbench_symbol_edit(guint action);
/* Stable panel actions: project files/folders/symbols, relations, bookmarks, clips,
 * types, categories, file symbols, context, windows, file/project search, results, editor. */
gboolean insight_workbench_activate(guint action);
/* Symbol Info, prototype, implementation, nominal base type. */
void insight_workbench_symbol_navigation(guint action);
/* Named open documents form a temporary source workspace without a project.
 * Captures native/Clang symbols only; services parse copied buffers in workers.
 * No folder scan, project file, project cache or source write is performed. */
InsightReportSnapshot *insight_workbench_source_snapshot(GError **);
/* GUI-thread capture of project membership only; no parsing or disk access. */
/* Returns at most limit matching paths; NULL eligible accepts all. */
GPtrArray *insight_workbench_source_paths(gboolean (*eligible)(const gchar *),guint limit);
void insight_workbench_manage_project_files(void);
void insight_workbench_ai_control_flow(void);
void insight_workbench_ai_call_paths(const gchar *const names[2], const gchar *const paths[2],
 const guint lines[2], gboolean branches);
void insight_workbench_ai_relation_graph(const gchar *symbol, guint mode);
gboolean insight_workbench_descendants_graph(const gchar *symbol, struct GeanyDocument *origin);
gchar *insight_workbench_ai_relations(const gchar *root, GHashTable *allowed, const gchar *origin);
void insight_workbench_drafts_refresh(void);
void insight_workbench_drafts_removed(const GPtrArray *paths);
struct GeanyFiletype;
gboolean insight_workbench_source_dialect(struct GeanyFiletype *type, InsightCodeDialect *out);
gboolean insight_workbench_path_in_project(const gchar *path);
/* EN: Borrow inferred language for an unambiguous project include, or NULL.
 * RU: Возвращает заимствованный язык однозначного подключения проекта либо NULL. */
const gchar *insight_workbench_include_language(const gchar *path);
GHashTable *insight_workbench_include_languages(void);
void insight_workbench_init(void);
void insight_workbench_finalize(void);
void insight_workbench_set_independent(gboolean active);
void insight_workbench_tools_changed(void);
void insight_workbench_refresh(void);
gboolean insight_workbench_add_ai_sources(const GPtrArray *paths, GError **error);
void insight_workbench_bookmarks_changed(void);
void insight_workbench_editor_updated(gboolean);
void insight_workbench_index_changed(void);
void insight_workbench_semantic_changed(guint document);
void insight_workbench_languages_changed(void);
void insight_workbench_locale_changed(void);
gboolean insight_workbench_goto_definition(void);
gboolean insight_workbench_browser_definition(gint position);
void insight_workbench_panel_font(void);
#endif
