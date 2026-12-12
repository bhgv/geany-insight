/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Trade-off reports and repeatable checks pinned to project experiments.
 * RU: Сравнение компромиссов и повторяемые проверки, закреплённые за экспериментами. */
#ifndef INSIGHT_AI_ASSURANCE_H
#define INSIGHT_AI_ASSURANCE_H
#include <gtk/gtk.h>
void insight_ai_assurance_show(GtkWidget *parent, const gchar *root,
	const gchar *directory, GKeyFile *record, const gchar *selected);
void insight_ai_pinned_checks(GtkWidget *parent,
	const gchar *directory, GKeyFile *record, const gchar *group);
void insight_ai_pinned_saved(const gchar *path);
#endif
