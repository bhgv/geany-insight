/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Connects editor search fields to an editable AI search request.
 * RU: Связывает поля поиска редактора с редактируемым запросом к ИИ. */
#ifndef INSIGHT_AI_SEARCH_H
#define INSIGHT_AI_SEARCH_H
#include <gtk/gtk.h>

typedef enum
{
	INSIGHT_AI_SEARCH_GENERIC,
	INSIGHT_AI_SEARCH_DOCUMENT,
	INSIGHT_AI_SEARCH_PROJECT,
	INSIGHT_AI_SEARCH_CHOICES,
	INSIGHT_AI_SEARCH_OPEN_DOCUMENTS
} InsightAiSearchScope;

void insight_ai_search_init(void);
void insight_ai_search_add_model(GtkWidget *entry, GtkTreeModel *model, const gint *columns, guint count, const gchar *schema);
void insight_ai_search_register(GtkWidget *entry, const gchar *label, InsightAiSearchScope scope);
#endif
