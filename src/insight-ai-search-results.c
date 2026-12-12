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

enum { RESULT_PATH, RESULT_LINE, RESULT_LABEL, RESULT_DIGEST,
	RESULT_ANCHOR, RESULT_BEFORE, RESULT_AFTER, RESULT_COLUMNS, RESULT_LIMIT = 48 };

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

/* EN: Validate a SHA-256 field digest in the result model.
 * RU: Проверяет поле SHA-256 digest в модели результатов. */
static gboolean valid_digest(const gchar *digest)
{
	return digest && strlen(digest) == 64 && strspn(digest, "0123456789abcdef") == 64;
}

/* EN: Return whether the first line at text has digest, ignoring its line terminator.
 * RU: Проверяет совпадение хеша digest с первой строкой text без перевода строки. */
static gboolean line_matches(const gchar *text, const gchar *digest)
{
	if (!text || !digest)
		return FALSE;
	gsize length = strcspn(text, "\r\n");
	if (!length)
		return FALSE;
	gchar *actual = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)text, length);
	gboolean match = !strcmp(actual, digest);
	g_free(actual);
	return match;
}

/* EN: Locate anchor in text. Use before and after to disambiguate exact line matches.
 * Return a one-based line or zero if the best match is missing or tied.
 * RU: Ищет anchor в text. Использует before и after, чтобы различать одинаковые строки.
 * Возвращает номер строки от единицы либо ноль при отсутствии или неоднозначности. */
static guint relocate_result(const gchar *text, const gchar *anchor, const gchar *before, const gchar *after)
{
	if (!text || !anchor)
		return 0;
	const gchar *previous = NULL;
	guint found = 0;
	gint best_score = -1;
	for (guint line = 1; text; line++)
	{
		const gchar *end = strpbrk(text, "\r\n");
		const gchar *next = end ? end + (*end == '\r' && end[1] == '\n' ? 2 : 1) : NULL;
		if (line_matches(text, anchor))
		{
			gint score = line_matches(previous, before) + line_matches(next, after);
			if (score == best_score)
				found = 0;
			else if (score > best_score)
			{
				best_score = score;
				found = line;
			}
		}
		previous = text;
		text = next;
	}
	return found;
}

/* EN: Open the result at row_path in tree for data after verifying or relocating its source.
 * column is unused.
 * RU: Открывает результат row_path в tree из data после проверки или поиска прежней строки исходника.
 * column не используется. */
static void open_result(GtkTreeView *tree, GtkTreePath *row_path, G_GNUC_UNUSED GtkTreeViewColumn *column,
	gpointer data)
{
	SearchResults *view = data;
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter row;
	if (!gtk_tree_model_get_iter(model, &row, row_path))
		return;

	gchar *relative, *digest, *anchor, *before, *after;
	guint line;
	gtk_tree_model_get(model, &row, RESULT_PATH, &relative, RESULT_LINE, &line, RESULT_DIGEST, &digest,
		RESULT_ANCHOR, &anchor, RESULT_BEFORE, &before, RESULT_AFTER, &after, -1);
	gchar *root = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(view->project, app->project->file_name) &&
		!g_strcmp0(view->root, root);
	gchar *path = same ? insight_ai_action_path(root, relative) : NULL;
	InsightAiFile source = {.name = relative, .base_sha256 = digest};
	gchar *text = path ? insight_ai_workspace_original(root, &source) : NULL;
	gchar *current = text ? g_compute_checksum_for_string(G_CHECKSUM_SHA256, text, -1) : NULL;
	GeanyDocument *doc = NULL;
	guint destination = current && !g_strcmp0(digest, current) ? line : relocate_result(text, anchor, before, after);
	if (path && destination)
	{
		gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
		if (native)
			doc = insight_ai_drafts_project_has(path) ? insight_ai_drafts_open(path) :
				document_open_file(native, FALSE, NULL, NULL);
		g_free(native);
	}
	gboolean opened = DOC_VALID(doc) && destination <= (guint)sci_get_line_count(doc->editor->sci);
	if (opened)
	{
		editor_goto_pos(doc->editor, sci_get_position_from_line(doc->editor->sci, destination - 1), TRUE);
		gtk_window_present(GTK_WINDOW(main_widgets.window));
	}
	gchar *moved = opened && destination != line ?
		g_strdup_printf(insight_tr("Source match moved to line %u."), destination) : NULL;
	gtk_label_set_text(GTK_LABEL(view->status), moved ? moved : opened ? "" :
		insight_tr("The search source has changed or is unavailable. Run the search again."));
	g_free(moved);
	g_free(relative);
	g_free(digest);
	g_free(anchor);
	g_free(before);
	g_free(after);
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
	view->rows = gtk_list_store_new(RESULT_COLUMNS, G_TYPE_STRING, G_TYPE_UINT, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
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
		gchar *anchor = g_key_file_get_string(action, group, "anchor", NULL);
		gchar *before = g_key_file_get_string(action, group, "before", NULL);
		gchar *after = g_key_file_get_string(action, group, "after", NULL);
		gint line = g_key_file_get_integer(action, group, "line", NULL);
		gchar *path = insight_ai_action_path(view->root, relative);
		if (path && label && valid_digest(digest) && line > 0 && line <= 2000000)
			gtk_list_store_insert_with_values(view->rows, NULL, -1, RESULT_PATH, relative, RESULT_LINE,
				(guint)line, RESULT_LABEL, label, RESULT_DIGEST, digest,
				RESULT_ANCHOR, valid_digest(anchor) ? anchor : NULL,
				RESULT_BEFORE, valid_digest(before) ? before : NULL,
				RESULT_AFTER, valid_digest(after) ? after : NULL, -1);
		g_free(anchor);
		g_free(before);
		g_free(after);
		g_free(path);
		g_free(relative);
		g_free(label);
		g_free(digest);
		g_free(group);
	}
	gtk_widget_set_visible(panel, gtk_tree_model_iter_n_children(GTK_TREE_MODEL(view->rows), NULL) > 0);
	g_key_file_unref(action);
}
