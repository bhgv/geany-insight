/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Isolate generated source plans and link a saved AI experiment to its checks and transfer.
 * RU: Изолирует правки ИИ и связывает сохранённый эксперимент с проверками и переносом. */
#ifndef INSIGHT_AI_EXPERIMENT_H
#define INSIGHT_AI_EXPERIMENT_H
#include <gio/gio.h>
#include <gtk/gtk.h>

gboolean insight_ai_experiment_apply(const gchar *directory, const gchar *id, const gchar *root,
	const gchar *base, const gchar *request, const gchar *summary, const GPtrArray *files, GKeyFile *settings, GError **error);
gboolean insight_ai_experiment_apply_background(const gchar *directory, const gchar *id, const gchar *root,
	const gchar *expected, const gchar *base, const gchar *request, const gchar *summary,
	const GPtrArray *sources, GKeyFile *settings, GError **error);
void insight_ai_variants_show(const gchar *project, const gchar *root, const gchar *directory, const gchar *first_branch,
	const gchar *base, const gchar *request, const GPtrArray *answers, GKeyFile *settings, gboolean check);
void insight_ai_experiment_show(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, const gchar *id, gboolean run_checks);
#endif
