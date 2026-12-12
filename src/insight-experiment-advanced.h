/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Checked merge rehearsal, portable patches and debugging of saved experiment runs.
 * RU: Проверка пробного слияния, перенос патчей и отладка сохранённых проверок. */
#ifndef INSIGHT_EXPERIMENT_ADVANCED_H
#define INSIGHT_EXPERIMENT_ADVANCED_H
#include <gio/gio.h>
#include <gtk/gtk.h>

#define INSIGHT_SAVED_CHECK_TASK "insight-saved-check-task"

void insight_experiment_preview_check(GtkWidget *parent, const gchar *directory, const gchar *experiment,
	const gchar *root, const GPtrArray *files);
void insight_experiment_export_patch(GtkWidget *parent, const gchar *directory, const gchar *experiment);
gchar *insight_experiment_import_patch(GtkWidget *parent, const gchar *directory);
void insight_experiment_debug_check(GtkWidget *parent, const gchar *directory, const gchar *check);
void insight_experiment_debug_revision(GtkWidget *parent, const gchar *directory, const gchar *commit,
	const gchar *target, const gchar *subdir, const gchar *command, const gchar *args);
GtkWidget *insight_debug_saved_executable(const gchar *target, const gchar *cwd, const gchar *args,
	const gchar *source, guint line);
#endif
