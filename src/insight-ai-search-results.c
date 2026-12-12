/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Show bounded project AI search matches and check their source before navigation.
 * RU: Показывает результаты поиска проектного ИИ и проверяет исходник перед переходом. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "editor.h"
#include "insight-ai-actions.h"
#include "insight-ai-drafts.h"
#include "insight-ai-search-results.h"
#include "insight-ai-workspace.h"
#include "insight-i18n.h"
#include "project.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <string.h>

enum { RESULT_PATH, RESULT_LINE, RESULT_LABEL, RESULT_DIGEST, RESULT_COLUMNS, RESULT_LIMIT = 48 };

typedef struct
{
	gchar *project, *root;
	GtkListStore *rows;
	GtkWidget *status;
} SearchResults;

/* EN: Release data and its owned project identity and result model.
 * RU: Освобождает data, данные проекта и модель результатов. */
static void free_results(gpointer data)
{
	SearchResults *view = data;
	g_free(view->project);
	g_free(view->root);
	g_object_unref(view->rows);
	g_free(view);
}

/* EN: Open the result at row_path in tree for data when the active project and source snapshot still match.
 * column is unused.
 * RU: Открывает результат row_path в tree из data при совпадении активного проекта и снимка исходника.
 * column не используется. */
static void open_result(GtkTreeView *tree, GtkTreePath *row_path, G_GNUC_UNUSED GtkTreeViewColumn *column,
	gpointer data)
{
	SearchResults *view = data;
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter row;
	if (!gtk_tree_model_get_iter(model, &row, row_path))
		return;

	gchar *relative, *digest;
	guint line;
	gtk_tree_model_get(model, &row, RESULT_PATH, &relative, RESULT_LINE, &line, RESULT_DIGEST, &digest, -1);
	gchar *root = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(view->project, app->project->file_name) &&
		!g_strcmp0(view->root, root);
	gchar *path = same ? insight_ai_action_path(root, relative) : NULL;
	InsightAiFile source = {.name = relative, .base_sha256 = digest};
	gchar *text = path ? insight_ai_workspace_original(root, &source) : NULL;
	gchar *current = text ? g_compute_checksum_for_string(G_CHECKSUM_SHA256, text, -1) : NULL;
	GeanyDocument *doc = NULL;
	if (path && current && !g_strcmp0(digest, current))
	{
		gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
		if (native)
			doc = insight_ai_drafts_project_has(path) ? insight_ai_drafts_open(path) :
				document_open_file(native, FALSE, NULL, NULL);
		g_free(native);
	}
	gboolean opened = DOC_VALID(doc) && line <= (guint)sci_get_line_count(doc->editor->sci);
	if (opened)
	{
		editor_goto_pos(doc->editor, sci_get_position_from_line(doc->editor->sci, line - 1), TRUE);
		gtk_window_present(GTK_WINDOW(main_widgets.window));
	}
	gtk_label_set_text(GTK_LABEL(view->status), opened ? "" :
		insight_tr("The search source has changed or is unavailable. Run the search again."));
	g_free(relative);
	g_free(digest);
	g_free(root);
	g_free(path);
	g_free(text);
	g_free(current);
}

/* EN: Create a hidden result panel for project and root; it is shown once it has matches.
 * RU: Создаёт скрытую панель для project и root. Показывает её после получения совпадений. */
GtkWidget *insight_ai_search_results_new(const gchar *project, const gchar *root)
{
	SearchResults *view = g_new0(SearchResults, 1);
	view->project = g_strdup(project);
	view->root = g_strdup(root);
	view->rows = gtk_list_store_new(RESULT_COLUMNS, G_TYPE_STRING, G_TYPE_UINT, G_TYPE_STRING, G_TYPE_STRING);
	GtkWidget *panel = gtk_expander_new(insight_tr("Source matches"));
	gtk_expander_set_expanded(GTK_EXPANDER(panel), TRUE);
	g_object_set_data_full(G_OBJECT(panel), "insight-search-results", view, free_results);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
	gtk_container_add(GTK_CONTAINER(panel), box);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_size_request(scroll, -1, 120);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view->rows));
	gtk_widget_set_name(tree, "insight-ai-source-search-results");
	const gchar *headings[] = {"File", "Line", "Match"};
	for (guint n = 0; n < G_N_ELEMENTS(headings); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr(headings[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
	gtk_widget_set_tooltip_text(tree, insight_tr("Double-click a match to open its source"));
	gtk_container_add(GTK_CONTAINER(scroll), tree);
	g_signal_connect(tree, "row-activated", G_CALLBACK(open_result), view);
	view->status = gtk_label_new("");
	gtk_label_set_line_wrap(GTK_LABEL(view->status), TRUE);
	gtk_widget_set_name(view->status, "insight-ai-source-search-status");
	gtk_box_pack_start(GTK_BOX(box), view->status, FALSE, FALSE, 0);
	gtk_widget_show_all(box);
	gtk_widget_set_no_show_all(panel, TRUE);
	return panel;
}

/* EN: Populate panel with checked search matches from operation only. Hide it on an empty or unrelated reply.
 * RU: Заполняет panel проверенными совпадениями из operation. Скрывает при пустом или другом ответе. */
void insight_ai_search_results_show(GtkWidget *panel, const gchar *operation)
{
	SearchResults *view = g_object_get_data(G_OBJECT(panel), "insight-search-results");
	gtk_list_store_clear(view->rows);
	gtk_label_set_text(GTK_LABEL(view->status), "");
	GKeyFile *action = g_key_file_new();
	gint count = 0;
	if (operation && strlen(operation) <= 65536 && g_key_file_load_from_data(action, operation, -1, 0, NULL))
	{
		gchar *kind = g_key_file_get_string(action, "action", "kind", NULL);
		if (!g_strcmp0(kind, "search-results"))
			count = CLAMP(g_key_file_get_integer(action, "action", "matches", NULL), 0, RESULT_LIMIT);
		g_free(kind);
	}
	for (gint n = 0; n < count; n++)
	{
		gchar *group = g_strdup_printf("match-%d", n);
		gchar *relative = g_key_file_get_string(action, group, "path", NULL);
		gchar *label = g_key_file_get_string(action, group, "label", NULL);
		gchar *digest = g_key_file_get_string(action, group, "digest", NULL);
		gint line = g_key_file_get_integer(action, group, "line", NULL);
		gchar *path = insight_ai_action_path(view->root, relative);
		if (path && label && digest && strlen(digest) == 64 &&
			strspn(digest, "0123456789abcdef") == 64 && line > 0 && line <= 2000000)
			gtk_list_store_insert_with_values(view->rows, NULL, -1, RESULT_PATH, relative, RESULT_LINE,
				(guint)line, RESULT_LABEL, label, RESULT_DIGEST, digest, -1);
		g_free(path);
		g_free(relative);
		g_free(label);
		g_free(digest);
		g_free(group);
	}
	gtk_widget_set_visible(panel, gtk_tree_model_iter_n_children(GTK_TREE_MODEL(view->rows), NULL) > 0);
	g_key_file_unref(action);
}
