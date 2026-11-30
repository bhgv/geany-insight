/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exposes Swift language commands and completion edits to the workbench.
 * RU: Предоставляет панели команды Swift и правки дополнения. */

#ifndef INSIGHT_SWIFT_LANGUAGE_H
#define INSIGHT_SWIFT_LANGUAGE_H

#include "editor.h"

typedef struct
{
	gchar *label;
	gchar *text;
	gchar *detail;
	gint start;
	gint end;
} InsightSwiftCompletion;

void insight_swift_language_init(void);
void insight_swift_language_finalize(void);
void insight_swift_language_menu(GtkWidget *menu);
gboolean insight_swift_language_complete(GeanyEditor *editor, gsize prefix, gboolean force);
gboolean insight_swift_language_cancel_completion(GeanyEditor *editor);
gboolean insight_swift_language_definition(GeanyEditor *editor);
gboolean insight_completion_show_swift(GeanyEditor *editor, const GPtrArray *items, gsize prefix);
void insight_completion_swift_fallback(GeanyEditor *editor, gint position, gboolean force);

#endif
