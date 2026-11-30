/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exposes the native Java tools to the workbench.
 * RU: Объявляет инструменты Java для рабочего пространства. */
#ifndef INSIGHT_JAVA_H
#define INSIGHT_JAVA_H

#include <gtk/gtk.h>

void insight_java_menu(GtkWidget *menu);
void insight_java_finalize(void);

#endif
