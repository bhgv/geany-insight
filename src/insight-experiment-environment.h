/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Capture reproducibility metadata for saved checks and compare it with their baseline.
 * RU: Сохраняет параметры воспроизводимости проверок и сравнивает их с исходными. */
#ifndef INSIGHT_EXPERIMENT_ENVIRONMENT_H
#define INSIGHT_EXPERIMENT_ENVIRONMENT_H
#include <gio/gio.h>
#include <gtk/gtk.h>

GKeyFile *insight_check_environment_capture(const gchar *directory, GCancellable *cancel);
void insight_check_environment_configure(GtkWidget *parent, const gchar *directory);
void insight_check_environment_show(GtkWidget *parent, const gchar *directory, const gchar *id);
#endif
