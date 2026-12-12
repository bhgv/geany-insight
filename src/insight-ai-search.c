/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Adds a shared context-menu command to search inputs and collects bounded search context.
 * RU: Добавляет общую команду в контекстное меню полей поиска и собирает ограниченный контекст. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "insight-ai.h"
#include "insight-ai-search.h"
#include "insight-i18n.h"
#include "sciwrappers.h"
#include <string.h>

/* EN: Add label and scope metadata to an ordinary search entry or specialize a GtkSearchEntry.
 * RU: Добавляет label и scope обычному полю поиска или уточняет контекст GtkSearchEntry. */
void insight_ai_search_register(GtkWidget *entry, const gchar *label, InsightAiSearchScope scope)
{
	g_object_set_data_full(G_OBJECT(entry), "insight-ai-search-label", g_strdup(label), g_free);
	g_object_set_data(G_OBJECT(entry), "insight-ai-search-scope", GINT_TO_POINTER(scope));
}

/* EN: Append the visible selector model labels for entry to context, with a byte limit.
 * RU: Добавляет подписи из списка entry в context с ограничением по байтам. */
static void add_choices(GString *context, GtkWidget *entry)
{
	GtkWidget *combo = gtk_widget_get_ancestor(entry, GTK_TYPE_COMBO_BOX_TEXT);
	if (!GTK_IS_COMBO_BOX_TEXT(combo))
		return;
	GtkTreeModel *model = gtk_combo_box_get_model(GTK_COMBO_BOX(combo));
	GtkTreeIter row;
	g_string_append(context, "\n\nAvailable choices:\n");
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *label;
		gtk_tree_model_get(model, &row, 0, &label, -1);
		gboolean fits = label && context->len + strlen(label) + 1 <= 12000;
		if (fits)
			g_string_append_printf(context, "%s\n", label);
		g_free(label);
		if (!fits)
		{
			g_string_append(context, "[truncated]\n");
			break;
		}
	}
}

/* EN: Append the current document doc to context when the whole UTF-8 buffer fits.
 * RU: Добавляет текущий документ doc в context, если его буфер UTF-8 целиком помещается. */
static void add_document(GString *context, GeanyDocument *doc)
{
	if (!DOC_VALID(doc))
		return;
	gint length = sci_get_length(doc->editor->sci);
	if (length > 12000)
	{
		g_string_append(context, "\n\nCurrent document exceeds the automatic context limit.");
		return;
	}
	gchar *text = sci_get_contents(doc->editor->sci, -1);
	if (strlen(text) == (gsize)length && g_utf8_validate(text, -1, NULL))
		g_string_append_printf(context, "\n\nCurrent document:\n%s", text);
	g_free(text);
}

/* EN: Draft an AI search from entry and its registered scope. item is unused.
 * RU: Создаёт черновик поиска ИИ из entry и его области. item не используется. */
static void open_ai_search(G_GNUC_UNUSED GtkMenuItem *item, GtkEntry *entry)
{
	const gchar *label = g_object_get_data(G_OBJECT(entry), "insight-ai-search-label");
	if (!label)
		label = gtk_entry_get_placeholder_text(entry);
	InsightAiSearchScope scope = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(entry), "insight-ai-search-scope"));
	GtkWidget *parent = gtk_widget_get_toplevel(GTK_WIDGET(entry));
	GeanyDocument *doc = document_get_current();
	GString *context = g_string_new(insight_tr(label ? label : "Search"));
	if (scope == INSIGHT_AI_SEARCH_CHOICES)
		add_choices(context, GTK_WIDGET(entry));
	else if (scope == INSIGHT_AI_SEARCH_DOCUMENT)
		add_document(context, doc);
	gchar *query = g_utf8_substring(gtk_entry_get_text(entry), 0,
		MIN(1024, g_utf8_strlen(gtk_entry_get_text(entry), -1)));
	const gchar *instruction = scope == INSIGHT_AI_SEARCH_PROJECT && app->project ?
		"Find relevant matches in the indexed project. Report file paths and line numbers. Do not edit files." :
		"Find matches in the provided search context. If there is not enough context, suggest a precise query for this search.";
	gchar *question = g_strdup_printf("%s\n\n%s", insight_tr(instruction), query);
	insight_ai_open_search(parent, scope == INSIGHT_AI_SEARCH_PROJECT && app->project,
		DOC_VALID(doc) ? doc->file_name : NULL, context->str, question);
	g_free(question);
	g_free(query);
	g_string_free(context, TRUE);
}

/* EN: Add the AI command for search entries whenever a GTK entry popup is populated.
 * hint and data are unused. values contains the entry and its context menu.
 * RU: Добавляет команду ИИ при открытии меню поля поиска. hint и data не используются.
 * values содержит поле ввода и его контекстное меню. */
static gboolean add_search_menu(G_GNUC_UNUSED GSignalInvocationHint *hint, guint count,
	const GValue *values, G_GNUC_UNUSED gpointer data)
{
	if (count < 2)
		return TRUE;
	GtkWidget *entry = g_value_get_object(&values[0]);
	GtkWidget *menu = g_value_get_object(&values[1]);
	if (GTK_IS_MENU(menu) && gtk_entry_get_visibility(GTK_ENTRY(entry)) &&
		(GTK_IS_SEARCH_ENTRY(entry) || g_object_get_data(G_OBJECT(entry), "insight-ai-search-label")))
	{
		GtkWidget *item = insight_ai_menu_item("Search with AI…");
		gtk_widget_set_name(item, "insight-ai-search-popup");
		g_signal_connect_object(item, "activate", G_CALLBACK(open_ai_search), entry, 0);
		gtk_menu_shell_prepend(GTK_MENU_SHELL(menu), item);
		gtk_widget_show(item);
	}
	return TRUE;
}

/* EN: Install the search popup integration once for GTK search inputs.
 * RU: Один раз подключает команду к контекстным меню полей поиска GTK. */
void insight_ai_search_init(void)
{
	gpointer klass = g_type_class_ref(GTK_TYPE_ENTRY);
	g_signal_add_emission_hook(g_signal_lookup("populate-popup", GTK_TYPE_ENTRY), 0, add_search_menu, NULL, NULL);
	g_type_class_unref(klass);
}
