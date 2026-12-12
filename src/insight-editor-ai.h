/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Editor AI actions and diagnostics integration.
 * RU: Действия ИИ редактора и подключение диагностики. */
#ifndef INSIGHT_EDITOR_AI_H
#define INSIGHT_EDITOR_AI_H
#include <gtk/gtk.h>
void insight_editor_ai_init(void);
void insight_editor_ai_open(void);
GtkWidget *insight_editor_ai_open_diagnostics(const gchar *path, gint line, const gchar *context, const gchar *question);
#endif
