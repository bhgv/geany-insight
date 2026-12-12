/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Open the three-way experiment review and the project transfer restore points.
 * RU: Открывает трёхсторонний просмотр эксперимента и точки восстановления переносов. */
#ifndef INSIGHT_EXPERIMENT_TRANSFER_H
#define INSIGHT_EXPERIMENT_TRANSFER_H
#include <gtk/gtk.h>

void insight_experiment_transfer_show(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, const gchar *experiment);
void insight_experiment_transfer_restore(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory);
#endif
