/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Source locations for the native AI relationship report.
 * RU: Переходы к исходникам в отчёте о связях ИИ. */
#ifndef INSIGHT_AI_RELATION_LINKS_H
#define INSIGHT_AI_RELATION_LINKS_H

#include <gtk/gtk.h>

typedef struct
{
	GString *text;
	GPtrArray *links;
} InsightAiRelationReport;

InsightAiRelationReport *insight_ai_relation_report_new(const gchar *heading);
void insight_ai_relation_report_free(InsightAiRelationReport *report);
void insight_ai_relation_append_location(InsightAiRelationReport *report, const gchar *path,
	const gchar *source, GArray **checkpoints, gulong line, gsize column);
void insight_ai_relation_view_bind(GtkTextView *view, GtkLabel *status,
	const gchar *project, const gchar *root);
void insight_ai_relation_view_report(GtkTextView *view, const InsightAiRelationReport *report);
void insight_ai_relation_view_reset(GtkTextView *view, const gchar *status);

#endif
