/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run project build commands and revisit their diagnostic and AI history.
 * RU: Запускает команды проекта и открывает историю диагностик и правок ИИ. */
#ifndef INSIGHT_EXPERIMENT_RUN_H
#define INSIGHT_EXPERIMENT_RUN_H
#include "document.h"
#include <gio/gio.h>

void insight_experiment_run_start(GtkWidget *parent, const gchar *directory, const gchar *id, const gchar *command,
	const gchar *working_directory, const gchar *previous);
GtkWidget *insight_experiment_runs_page(const gchar *directory, gint64 first, gint64 last, const gchar *experiment);
gboolean insight_experiment_ai_record(GtkWidget *review, GeanyDocument *doc, const gchar *request, const gchar *before,
	const gchar *after, GError **error);
#endif
