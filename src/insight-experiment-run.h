/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run project build commands and revisit their diagnostic and AI history.
 * RU: Запускает команды проекта и открывает историю диагностик и правок ИИ. */
#ifndef INSIGHT_EXPERIMENT_RUN_H
#define INSIGHT_EXPERIMENT_RUN_H
#include "document.h"
#include <gio/gio.h>

typedef struct
{
	gchar *id, *output;
	gint status;
	gboolean recorded;
} InsightExperimentCheck;

gchar *insight_experiment_process_argv(const gchar *cwd, const gchar *const *argv, GCancellable *cancel, gint *status);
gchar *insight_experiment_process_log(const gchar *cwd, const gchar *command, GCancellable *cancel, gint *status);
gchar *insight_experiment_build_directory(const gchar *files, const gchar *subdir);
InsightExperimentCheck insight_experiment_execute(const gchar *directory, const gchar *id, const gchar *commit,
	const gchar *command, const gchar *subdir, const gchar *previous, GCancellable *cancel);
void insight_experiment_check_clear(InsightExperimentCheck *check);
gchar *insight_experiment_configured_command(guint slot, const gchar *root, gchar **subdir);
guint insight_experiment_new_diagnostics(const gchar *directory, const gchar *baseline, const gchar *candidate);
void insight_experiment_regression_start(GtkWidget *parent, const gchar *directory, const gchar *bad_id);
void insight_experiment_run_commit_start(GtkWidget *parent, const gchar *directory, const gchar *id, const gchar *commit,
	const gchar *command, const gchar *working_directory, const gchar *previous);
void insight_experiment_run_start(GtkWidget *parent, const gchar *directory, const gchar *id, const gchar *command,
	const gchar *working_directory, const gchar *previous);
GtkWidget *insight_experiment_runs_page(const gchar *directory, gint64 first, gint64 last, const gchar *experiment);
gboolean insight_experiment_ai_record(GtkWidget *review, GeanyDocument *doc, const gchar *request, const gchar *before,
	const gchar *after, GError **error);
#endif
