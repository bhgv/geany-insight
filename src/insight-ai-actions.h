/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Native graph and report actions requested by the project assistant.
 * RU: Нативные диаграммы и отчёты по запросу проектного помощника. */
#ifndef INSIGHT_AI_ACTIONS_H
#define INSIGHT_AI_ACTIONS_H
#include <gtk/gtk.h>

void insight_ai_project_action(const gchar *project, const gchar *root, const gchar *operation);
gchar *insight_ai_action_path(const gchar *root, const gchar *relative);
void insight_ai_source_graph(const gchar *project, const gchar *root, GKeyFile *operation);
void insight_ai_work_report(const gchar *project, const gchar *start, const gchar *end);
void insight_ai_work_report_choose(void);

#endif
