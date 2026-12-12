/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Inspect portable end-to-end reports and source references in Geany.
 * RU: Показывает переносимые сквозные отчёты и их ссылки на исходники в Geany. */
#ifndef INSIGHT_AI_E2E_REPORT_H
#define INSIGHT_AI_E2E_REPORT_H
#include <gtk/gtk.h>
void insight_ai_e2e_open(void);
void insight_ai_e2e_report(GtkWidget *parent, const gchar *root, const gchar *directory,
	const gchar *commit, const gchar *text);
#endif
