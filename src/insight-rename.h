/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Install the compiler-bound rename command in native navigation and editor menus.
 * RU: Устанавливает команду переименования по привязкам компилятора в меню навигации и редактора. */
#ifndef INSIGHT_RENAME_H
#define INSIGHT_RENAME_H
#include <gtk/gtk.h>
void insight_rename_init(GtkWidget *menu);
#endif
