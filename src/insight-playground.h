/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Declares Playground menu installation and the editor panels' lifecycle.
 * RU: Объявляет добавление команд Playground и жизненный цикл панелей редактора. */
#ifndef INSIGHT_PLAYGROUND_H
#define INSIGHT_PLAYGROUND_H

#include <gtk/gtk.h>
#include "../insight/desktop/playground_run.h"

void insight_playground_menu(GtkWidget *menu, InsightPlaygroundLanguage language);
void insight_playground_finalize(void);

#endif
