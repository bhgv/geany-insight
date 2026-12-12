/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Selectively reverse archived AI text changes against the current project.
 * RU: Выборочно отменяет сохранённые правки ИИ поверх актуального проекта. */
#ifndef INSIGHT_AI_ROLLBACK_H
#define INSIGHT_AI_ROLLBACK_H
#include <gtk/gtk.h>

typedef gchar *(*InsightAiRollbackRead)(gpointer data, const gchar *group, const gchar *side);

void insight_ai_rollback_show(GtkWidget *parent, const gchar *directory, const gchar *commit,
	GKeyFile *record, InsightAiRollbackRead read, gpointer data);
#endif
