/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Native search result rows for project AI.
 * RU: Нативный список результатов поиска проектного ИИ. */
#ifndef INSIGHT_AI_SEARCH_RESULTS_H
#define INSIGHT_AI_SEARCH_RESULTS_H
#include <gtk/gtk.h>

GtkWidget *insight_ai_search_results_new(const gchar *project, const gchar *root);
void insight_ai_search_results_show(GtkWidget *panel, const gchar *operation, const gchar *question);
void insight_ai_search_results_scope(GtkWidget *panel, const gchar *root, const gchar *experiment,
	const gchar *baseline);
void insight_ai_search_pins_open(void);
#endif
