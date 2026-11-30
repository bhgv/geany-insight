/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Declares the Swift Playground commands and panel lifecycle.
 * RU: Объявляет команды Swift Playground и жизненный цикл панели. */

#ifndef INSIGHT_SWIFT_PLAYGROUND_H
#define INSIGHT_SWIFT_PLAYGROUND_H

#include <gtk/gtk.h>
#include "document.h"

void insight_swift_playground_new(GtkWidget *widget, gpointer data);
void insight_swift_playground_run(GtkWidget *widget, gpointer data);
void insight_swift_playground_finalize(void);
void insight_swift_playground_text_changed(GeanyDocument *doc);

#endif
