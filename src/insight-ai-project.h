/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Connects source generation to project review and the main toolbar.
 * RU: Связывает генерацию исходников с проверкой проекта и главным тулбаром. */
#ifndef INSIGHT_AI_PROJECT_H
#define INSIGHT_AI_PROJECT_H

#include <gtk/gtk.h>
#include <gio/gio.h>

typedef enum
{
	INSIGHT_AI_NEW_PROJECT = 1,
	INSIGHT_AI_PROJECT_FILES,
	INSIGHT_AI_EDIT_PROJECT,
	INSIGHT_AI_EDITOR_FILES
} InsightAiSourceMode;

typedef struct
{
	InsightAiSourceMode mode;
	const gchar *name, *request;
	gboolean save_edits, save_new, open_new, analyse;
} InsightAiPlacement;

gboolean insight_ai_apply_sources(GFile *root, const GPtrArray *files,
	const InsightAiPlacement *placement, gboolean *opened, guint *save_failures, GError **error);
void insight_ai_analyze_sources(const GPtrArray *paths, gboolean project);
void insight_ai_analyze_open_sources(void);
void insight_ai_project_init(void);
gboolean insight_ai_project_review(GtkWindow *parent, InsightAiSourceMode mode,
	const gchar *project_file, const gchar *project_root, const GPtrArray *files, const gchar *request,
	gboolean *opened, guint *save_failures);

#endif
