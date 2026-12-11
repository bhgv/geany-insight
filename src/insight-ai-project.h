/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Connects source generation to project review and the main toolbar.
 * RU: Связывает генерацию исходников с проверкой проекта и главным тулбаром. */
#ifndef INSIGHT_AI_PROJECT_H
#define INSIGHT_AI_PROJECT_H

#include <gtk/gtk.h>

typedef enum
{
	INSIGHT_AI_NEW_PROJECT = 1,
	INSIGHT_AI_PROJECT_FILES,
	INSIGHT_AI_EDIT_PROJECT
} InsightAiSourceMode;

void insight_ai_project_init(void);
gboolean insight_ai_project_review(GtkWindow *parent, InsightAiSourceMode mode,
	const gchar *project_file, const gchar *project_root, const GPtrArray *files,
	gboolean *opened, guint *save_failures);

#endif
