/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Install native C++/Python class inspection commands in navigation and editor menus.
 * RU: Устанавливает нативные команды исследования классов C++/Python в меню навигации и редактора. */
#ifndef INSIGHT_CLASS_INSPECTOR_H
#define INSIGHT_CLASS_INSPECTOR_H
#include <gtk/gtk.h>
struct GeanyDocument;
typedef enum
{
    INSIGHT_CLASS_ANCESTRY = 0,
    INSIGHT_CLASS_METHODS = 1,
    INSIGHT_CLASS_DATA = 5
} InsightClassPage;

void insight_class_inspector_query(struct GeanyDocument *doc, const gchar *query,
    InsightClassPage page, const gchar *member_filter);
void insight_class_inspector_init(GtkWidget *);
#endif
