/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exposes the editor's Bash and ash tools.
 * RU: Объявляет инструменты редактора для Bash и ash. */
#ifndef INSIGHT_SHELL_H
#define INSIGHT_SHELL_H

#include <gtk/gtk.h>

void insight_shell_menu(GtkWidget *menu, gboolean ash);
void insight_shell_finalize(void);

#endif
