/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Compare source relationships and estimate review impact from exact experiment commits.
 * RU: Сравнивает связи и оценивает объём проверки по точным коммитам эксперимента. */
#ifndef INSIGHT_EXPERIMENT_GRAPH_H
#define INSIGHT_EXPERIMENT_GRAPH_H
#include <gtk/gtk.h>

void insight_experiment_graph_show(GtkWidget *parent, const gchar *directory, const gchar *left,
	const gchar *right, const gchar *experiment, const gchar *project_root, gboolean impact_first);
#endif
