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

enum { SEARCH_CONTEXT_LIMIT = 12000, SEARCH_ROW_LIMIT = 160, SEARCH_LINE_LIMIT = 768 };

typedef struct
{
	GtkTreeModel *model;
	GArray *columns;
	gchar *schema;
} SearchRows;

typedef struct
{
	GString *context;
	const gint *columns;
	guint count, rows, row_limit;
	gsize byte_limit;
	gboolean truncated;
} SearchCapture;

/* EN: Release the model and column list owned by data.
 * RU: Освобождает модель и список столбцов, которыми владеет data. */
static void free_search_rows(gpointer data)
{
	SearchRows *source = data;
	g_object_unref(source->model);
	g_array_unref(source->columns);
	g_free(source->schema);
	g_free(source);
}

/* EN: Attach model as a search context source for entry, copying count displayed column indices and schema.
 * RU: Подключает model как источник контекста entry и копирует count индексов столбцов и их описание schema. */
void insight_ai_search_add_model(GtkWidget *entry, GtkTreeModel *model, const gint *columns, guint count,
	const gchar *schema)
{
	GPtrArray *sources = g_object_get_data(G_OBJECT(entry), "insight-ai-search-models");
	if (!sources)
	{
		sources = g_ptr_array_new_with_free_func(free_search_rows);
		g_object_set_data_full(G_OBJECT(entry), "insight-ai-search-models", sources,
			(GDestroyNotify)g_ptr_array_unref);
	}
	SearchRows *source = g_new(SearchRows, 1);
	source->model = g_object_ref(model);
	source->schema = g_strdup(schema);
	source->columns = g_array_sized_new(FALSE, FALSE, sizeof(gint), count);
	g_array_append_vals(source->columns, columns, count);
	g_ptr_array_add(sources, source);
}

/* EN: Append the registered columns for row in model to data. Return TRUE when the capture limit is reached.
 * RU: Добавляет значения столбцов строки row из model в data. Возвращает TRUE при достижении лимита. */
static gboolean capture_search_row(GtkTreeModel *model, G_GNUC_UNUSED GtkTreePath *path,
	GtkTreeIter *row, gpointer data)
{
	SearchCapture *capture = data;
	if (capture->rows >= capture->row_limit || capture->context->len >= capture->byte_limit)
	{
		capture->truncated = TRUE;
		return TRUE;
	}
	GString *line = g_string_new(NULL);
	gboolean populated = FALSE;
	for (guint n = 0; n < capture->count; n++)
	{
		GValue value = G_VALUE_INIT, display = G_VALUE_INIT;
		gtk_tree_model_get_value(model, row, capture->columns[n], &value);
		g_value_init(&display, G_TYPE_STRING);
		gchar *cell = g_value_transform(&value, &display) ? g_value_dup_string(&display) : NULL;
		if (n)
			g_string_append(line, " | ");
		if (cell && *cell && g_utf8_validate(cell, -1, NULL))
		{
			g_string_append(line, g_strdelimit(cell, "\r\n\t", ' '));
			populated = TRUE;
		}
		g_free(cell);
		g_value_unset(&display);
		g_value_unset(&value);
	}
	if (populated)
	{
		const gchar *end;
		gsize limit = MIN(SEARCH_LINE_LIMIT, capture->byte_limit - capture->context->len - 1);
		if (line->len > limit)
		{
			g_utf8_validate(line->str, limit, &end);
			g_string_truncate(line, end - line->str);
			capture->truncated = TRUE;
		}
		g_string_append_printf(capture->context, "%s\n", line->str);
	}
	g_string_free(line, TRUE);
	capture->rows++;
	return FALSE;
}

/* EN: Add the model rows registered for entry or the text choices from its combo. Share a capture budget.
 * RU: Добавляет строки моделей entry или варианты из выпадающего списка с общим ограничением размера. */
static void add_search_rows(GString *context, GtkWidget *entry, InsightAiSearchScope scope)
{
	SearchCapture capture = {.context = context, .row_limit = SEARCH_ROW_LIMIT, .byte_limit = SEARCH_CONTEXT_LIMIT};
	GPtrArray *sources = g_object_get_data(G_OBJECT(entry), "insight-ai-search-models");
	if (sources)
	{
		g_string_append(context, "\n\nAvailable panel rows:\n");
		gsize start = context->len;
		gsize budget = SEARCH_CONTEXT_LIMIT - MIN(context->len, SEARCH_CONTEXT_LIMIT);
		for (guint n = 0; n < sources->len; n++)
		{
			const SearchRows *source = sources->pdata[n];
			capture.byte_limit = start + budget * (n + 1) / sources->len;
			capture.row_limit = SEARCH_ROW_LIMIT * (n + 1) / sources->len - SEARCH_ROW_LIMIT * n / sources->len;
			if (context->len + strlen(source->schema) + 1 >= capture.byte_limit)
			{
				capture.truncated = TRUE;
				continue;
			}
			g_string_append_printf(context, "%s\n", source->schema);
			capture.columns = (const gint *)source->columns->data;
			capture.count = source->columns->len;
			capture.rows = 0;
			gtk_tree_model_foreach(source->model, capture_search_row, &capture);
		}
	}
	else if (scope == INSIGHT_AI_SEARCH_CHOICES)
	{
		GtkWidget *combo = gtk_widget_get_ancestor(entry, GTK_TYPE_COMBO_BOX_TEXT);
		const gint column = 0;
		if (GTK_IS_COMBO_BOX_TEXT(combo))
		{
			g_string_append(context, "\n\nAvailable choices:\n");
			capture.columns = &column;
			capture.count = 1;
			gtk_tree_model_foreach(gtk_combo_box_get_model(GTK_COMBO_BOX(combo)), capture_search_row, &capture);
		}
	}
	if (capture.truncated)
		g_string_append(context, "[Some rows or fields were omitted.]\n");
}

/* EN: Append open document names to context independently of the current text filter.
 * RU: Добавляет имена открытых документов в context независимо от текущего текстового фильтра. */
static void add_open_documents(GString *context)
{
	g_string_append(context, "\n\nOpen document paths:\n");
	guint i, captured = 0;
	foreach_document(i)
	{
		GeanyDocument *doc = documents[i];
		const gchar *name = doc->file_name;
		if (!name || !g_utf8_validate(name, -1, NULL))
			continue;
		if (captured >= SEARCH_ROW_LIMIT || context->len + strlen(name) + 1 > SEARCH_CONTEXT_LIMIT)
		{
			g_string_append(context, "[Some open documents were omitted.]\n");
			break;
		}
		g_string_append_printf(context, "%s\n", name);
		captured++;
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
	add_search_rows(context, GTK_WIDGET(entry), scope);
	if (scope == INSIGHT_AI_SEARCH_DOCUMENT)
		add_document(context, doc);
	else if (scope == INSIGHT_AI_SEARCH_OPEN_DOCUMENTS)
		add_open_documents(context);
	gchar *query = g_utf8_substring(gtk_entry_get_text(entry), 0,
		MIN(1024, g_utf8_strlen(gtk_entry_get_text(entry), -1)));
	const gchar *instruction = scope == INSIGHT_AI_SEARCH_PROJECT && app->project ?
		"Find relevant matches in the indexed project. Read the matched sources and return a search-results action with their locations. Do not edit files." :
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
