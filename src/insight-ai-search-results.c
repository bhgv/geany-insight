/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Show bounded project AI search matches and check their source before navigation.
 * RU: Показывает результаты поиска проектного ИИ и проверяет исходник перед переходом. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "editor.h"
#include "insight-ai-actions.h"
#include "insight-ai.h"
#include "insight-ai-drafts.h"
#include "insight-experiment-git.h"
#include "../insight/desktop/project_db.h"
#include "insight-ai-search-results.h"
#include "insight-ai-workspace.h"
#include "insight-i18n.h"
#include "msgwindow.h"
#include "project.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <string.h>

enum { RESULT_PATH, RESULT_LINE, RESULT_LABEL, RESULT_PREVIEW, RESULT_DIGEST,
	RESULT_ANCHOR, RESULT_BEFORE, RESULT_AFTER, RESULT_CHANGE, RESULT_COLUMNS, RESULT_LIMIT = 48 };

typedef struct
{
	gchar *project, *root, *operation, *question, *experiment, *baseline;
	GtkTreeStore *rows;
	GtkWidget *status, *pin;
} SearchResults;

typedef struct
{
	gchar *directory, *project;
	GtkWidget *query, *panel, *combo;
} PinnedView;

/* EN: Release data and its owned project identity and result model.
 * RU: Освобождает data, данные проекта и модель результатов. */
static void free_results(gpointer data)
{
	SearchResults *view = data;
	g_free(view->project);
	g_free(view->root);
	g_free(view->operation);
	g_free(view->question);
	g_free(view->experiment);
	g_free(view->baseline);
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

#include "insight-ai-search-repeat.inc"

/* EN: Resolve relative in view's working project or experiment scope.
 * RU: Определяет путь relative в проекте или эксперименте view. */
static gchar *result_path(SearchResults *view, const gchar *relative)
{
	return view->experiment ? insight_experiment_source_path(view->root, relative, FALSE) :
		insight_ai_action_path(view->root, relative);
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
	if (!line)
	{
		g_free(relative);
		g_free(digest);
		g_free(anchor);
		g_free(before);
		g_free(after);
		return;
	}
	gchar *root = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(view->project, app->project->file_name) &&
		(view->experiment || !g_strcmp0(view->root, root));
	gchar *path = same ? result_path(view, relative) : NULL;
	InsightAiFile source = {.name = relative, .base_sha256 = digest};
	gchar *text = path ? insight_ai_workspace_original(view->root, &source) : NULL;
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

/* EN: Store the visible results and original query from data in its project's private storage.
 * RU: Сохраняет результаты data и исходный запрос в закрытом хранилище проекта. */
static void pin_search(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	SearchResults *view = data;
	if (!view->operation || !view->question)
		return;
	gchar *directory = insight_project_db_history_path(app->configdir, view->project);
	gchar *id = g_uuid_string_random();
	GKeyFile *record = g_key_file_new();
	g_key_file_set_int64(record, "search", "time", g_get_real_time());
	g_key_file_set_string(record, "search", "question", view->question);
	g_key_file_set_string(record, "search", "operation", view->operation);
	if (view->experiment)
		g_key_file_set_string(record, "search", "experiment", view->experiment);
	gboolean saved = insight_experiment_store(directory, "pinned-searches", id, record);
	gtk_label_set_text(GTK_LABEL(view->status), insight_tr(saved ? "AI search pinned to the project." :
		"Could not pin the AI search."));
	gtk_widget_set_sensitive(view->pin, !saved);
	g_key_file_unref(record);
	g_free(id);
	g_free(directory);
}

/* EN: Render an individual match's line in cell, leaving the file group row blank.
 * column and data are unused.
 * RU: Выводит в cell номер строки совпадения. Для группы файла поле пустое.
 * column и data не используются. */
static void render_result_line(G_GNUC_UNUSED GtkTreeViewColumn *column, GtkCellRenderer *cell,
	GtkTreeModel *model, GtkTreeIter *row, G_GNUC_UNUSED gpointer data)
{
	guint line;
	gtk_tree_model_get(model, row, RESULT_LINE, &line, -1);
	gchar *text = line ? g_strdup_printf("%u", line) : NULL;
	g_object_set(cell, "text", text, NULL);
	g_free(text);
}

/* EN: Create a hidden result panel for project and root; it is shown once it has matches.
 * RU: Создаёт скрытую панель для project и root. Показывает её после получения совпадений. */
GtkWidget *insight_ai_search_results_new(const gchar *project, const gchar *root)
{
	SearchResults *view = g_new0(SearchResults, 1);
	view->project = g_strdup(project);
	view->root = g_strdup(root);
	view->rows = gtk_tree_store_new(RESULT_COLUMNS, G_TYPE_STRING, G_TYPE_UINT, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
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
	const gchar *headings[] = {"File", "Line", "Why this matched", "Source preview", "Change"};
	for (guint n = 0; n < G_N_ELEMENTS(headings); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr(headings[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
	gtk_tree_view_column_set_visible(gtk_tree_view_get_column(GTK_TREE_VIEW(tree), 4), FALSE);
	GtkTreeViewColumn *line = gtk_tree_view_get_column(GTK_TREE_VIEW(tree), RESULT_LINE);
	GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(line));
	gtk_tree_view_column_set_cell_data_func(line, cells->data, render_result_line, NULL, NULL);
	g_list_free(cells);
	gtk_widget_set_tooltip_text(tree, insight_tr("Double-click a match to open its source"));
	gtk_container_add(GTK_CONTAINER(scroll), tree);
	g_signal_connect(tree, "row-activated", G_CALLBACK(open_result), view);
	view->status = gtk_label_new("");
	gtk_label_set_line_wrap(GTK_LABEL(view->status), TRUE);
	gtk_widget_set_name(view->status, "insight-ai-source-search-status");
	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
	view->pin = gtk_button_new_with_label(insight_tr("Pin AI search"));
	gtk_widget_set_name(view->pin, "insight-ai-search-pin");
	g_signal_connect(view->pin, "clicked", G_CALLBACK(pin_search), view);
	gtk_box_pack_start(GTK_BOX(bar), view->pin, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(bar), view->status, TRUE, TRUE, 0);
	g_object_set_data(G_OBJECT(panel), "search-results-tree", tree);
	gtk_widget_show_all(box);
	gtk_widget_set_no_show_all(panel, TRUE);
	return panel;
}

/* EN: Display operation's checked matches and retain question for pinning. Hide panel for unrelated replies.
 * RU: Показывает проверенные совпадения operation и хранит question для закрепления. Иначе скрывает panel. */
void insight_ai_search_results_show(GtkWidget *panel, const gchar *operation, const gchar *question)
{
	SearchResults *view = g_object_get_data(G_OBJECT(panel), "insight-search-results");
	gtk_tree_store_clear(view->rows);
	g_free(view->operation);
	g_free(view->question);
	view->operation = g_strdup(operation);
	view->question = g_strdup(question);
	gtk_widget_set_sensitive(view->pin, question && *question);
	gtk_label_set_text(GTK_LABEL(view->status), "");
	GKeyFile *action = g_key_file_new();
	gint count = 0;
	gboolean is_search = FALSE;
	if (operation && strlen(operation) <= 65536 && g_key_file_load_from_data(action, operation, -1, 0, NULL))
	{
		gchar *kind = g_key_file_get_string(action, "action", "kind", NULL);
		is_search = !g_strcmp0(kind, "search-results");
		if (is_search)
			count = CLAMP(g_key_file_get_integer(action, "action", "matches", NULL), 0, RESULT_LIMIT);
		g_free(kind);
	}
	GHashTable *groups = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
	for (gint n = 0; n < count; n++)
	{
		gchar *group = g_strdup_printf("match-%d", n);
		gchar *relative = g_key_file_get_string(action, group, "path", NULL);
		gchar *label = g_key_file_get_string(action, group, "label", NULL);
		gchar *preview = g_key_file_get_string(action, group, "preview", NULL);
		gchar *digest = g_key_file_get_string(action, group, "digest", NULL);
		gchar *anchor = g_key_file_get_string(action, group, "anchor", NULL);
		gchar *before = g_key_file_get_string(action, group, "before", NULL);
		gchar *after = g_key_file_get_string(action, group, "after", NULL);
		gint line = g_key_file_get_integer(action, group, "line", NULL);
		gchar *path = result_path(view, relative);
		if (path && label && valid_digest(digest) && line > 0 && line <= 2000000)
		{
			GtkTreeIter *parent = g_hash_table_lookup(groups, relative);
			if (!parent)
			{
				parent = g_new(GtkTreeIter, 1);
				gtk_tree_store_insert_with_values(view->rows, parent, NULL, -1, RESULT_PATH, relative, -1);
				g_hash_table_insert(groups, g_strdup(relative), parent);
			}
			gtk_tree_store_insert_with_values(view->rows, NULL, parent, -1, RESULT_PATH, relative, RESULT_LINE,
				(guint)line, RESULT_LABEL, label, RESULT_PREVIEW, preview ? preview : "", RESULT_DIGEST, digest,
				RESULT_ANCHOR, valid_digest(anchor) ? anchor : NULL,
				RESULT_BEFORE, valid_digest(before) ? before : NULL,
				RESULT_AFTER, valid_digest(after) ? after : NULL, -1);
		}
		g_free(preview);
		g_free(anchor);
		g_free(before);
		g_free(after);
		g_free(path);
		g_free(relative);
		g_free(label);
		g_free(digest);
		g_free(group);
	}
	if (is_search && view->baseline)
		compare_search_results(view);
	gtk_widget_set_visible(panel, g_hash_table_size(groups) > 0 || is_search);
	gtk_tree_view_expand_all(GTK_TREE_VIEW(g_object_get_data(G_OBJECT(panel), "search-results-tree")));
	g_hash_table_unref(groups);
	g_key_file_unref(action);
}

/* EN: Release the private directory of pinned view data.
 * RU: Освобождает каталог закреплённого поиска data. */
static void free_pinned_view(gpointer data)
{
	PinnedView *view = data;
	g_free(view->directory);
	g_free(view->project);
	g_free(view);
}

/* EN: Show the saved prompt and verified matches selected by combo in data.
 * RU: Показывает сохранённый запрос и проверенные совпадения, выбранные в combo для data. */
static void select_pinned(GtkComboBox *combo, gpointer data)
{
	PinnedView *view = data;
	GKeyFile *record = insight_experiment_load(view->directory, "pinned-searches", gtk_combo_box_get_active_id(combo));
	gchar *question = record ? g_key_file_get_string(record, "search", "question", NULL) : NULL;
	gchar *operation = record ? g_key_file_get_string(record, "search", "operation", NULL) : NULL;
	gtk_label_set_text(GTK_LABEL(view->query), question ? question : insight_tr("No AI searches are pinned."));
	gchar *experiment = record ? g_key_file_get_string(record, "search", "experiment", NULL) : NULL;
	gchar *tree = insight_experiment_worktree(view->directory, experiment, FALSE);
	gchar *root = tree ? g_build_filename(tree, "files", NULL) : project_get_base_path();
	insight_ai_search_results_scope(view->panel, root, experiment, NULL);
	insight_ai_search_results_show(view->panel, operation, NULL);
	g_free(root);
	g_free(tree);
	g_free(experiment);
	g_free(question);
	g_free(operation);
	g_clear_pointer(&record, g_key_file_unref);
}

/* EN: Read project pins into the selector combo for view, ordered by save time.
 * RU: Загружает закреплённые запросы проекта view в combo по времени сохранения. */
static void load_pins(PinnedView *view, GtkComboBoxText *combo)
{
	GPtrArray *ids = insight_experiment_records(view->directory, "pinned-searches");
	GtkListStore *items = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT64);
	for (guint n = 0; n < ids->len; n++)
	{
		const gchar *id = ids->pdata[n];
		GKeyFile *record = insight_experiment_load(view->directory, "pinned-searches", id);
		if (!record)
			continue;
		gchar *query = g_key_file_get_string(record, "search", "question", NULL);
		if (query && g_utf8_validate(query, -1, NULL))
		{
			const gchar *prompt = strstr(query, "\n\n");
			prompt = prompt && prompt[2] ? prompt + 2 : query;
			gchar *summary = g_utf8_substring(prompt, 0, MIN(90, g_utf8_strlen(prompt, -1)));
			gtk_list_store_insert_with_values(items, NULL, -1, 0, id, 1, g_strdelimit(summary, "\r\n\t", ' '),
				2, g_key_file_get_int64(record, "search", "time", NULL), -1);
			g_free(summary);
		}
		g_free(query);
		g_key_file_unref(record);
	}
	gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(items), 2, GTK_SORT_DESCENDING);
	GtkTreeIter row;
	for (gboolean have = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(items), &row); have;
		have = gtk_tree_model_iter_next(GTK_TREE_MODEL(items), &row))
	{
		gchar *id, *summary;
		gtk_tree_model_get(GTK_TREE_MODEL(items), &row, 0, &id, 1, &summary, -1);
		gtk_combo_box_text_append(combo, id, summary);
		g_free(id);
		g_free(summary);
	}
	g_object_unref(items);
	g_ptr_array_unref(ids);
}

/* EN: Open the active project's pinned searches in the native message-area results notebook.
 * RU: Открывает закреплённые запросы активного проекта в штатной панели результатов. */
void insight_ai_search_pins_open(void)
{
	gchar *root = project_get_base_path();
	if (!app->project || !root)
	{
		g_free(root);
		return;
	}
	GtkNotebook *notebook = GTK_NOTEBOOK(main_widgets.message_window_notebook);
	GtkWidget *old = g_object_get_data(G_OBJECT(notebook), "pinned-ai-search-page");
	if (old)
		gtk_notebook_remove_page(notebook, gtk_notebook_page_num(notebook, old));
	PinnedView *view = g_new0(PinnedView, 1);
	view->directory = insight_project_db_history_path(app->configdir, app->project->file_name);
	view->project = g_strdup(app->project->file_name);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_widget_set_name(box, "insight-pinned-ai-searches");
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	g_object_set_data_full(G_OBJECT(box), "pinned-ai-searches", view, free_pinned_view);
	g_object_set_data(G_OBJECT(notebook), "pinned-ai-search-page", box);
	GtkWidget *combo = view->combo = gtk_combo_box_text_new();
	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(bar), combo, TRUE, TRUE, 0);
	GtkWidget *repeat = gtk_button_new_with_label(insight_tr("Repeat pinned search…"));
	gtk_widget_set_name(repeat, "insight-pinned-search-repeat");
	gtk_box_pack_start(GTK_BOX(bar), repeat, FALSE, FALSE, 0);
	g_signal_connect(repeat, "clicked", G_CALLBACK(repeat_pinned), view);
	view->query = gtk_label_new(insight_tr("No AI searches are pinned."));
	gtk_label_set_line_wrap(GTK_LABEL(view->query), TRUE);
	gtk_label_set_selectable(GTK_LABEL(view->query), TRUE);
	gtk_box_pack_start(GTK_BOX(box), view->query, FALSE, FALSE, 0);
	view->panel = insight_ai_search_results_new(app->project->file_name, root);
	SearchResults *results = g_object_get_data(G_OBJECT(view->panel), "insight-search-results");
	gtk_widget_set_no_show_all(results->pin, TRUE);
	gtk_widget_hide(results->pin);
	gtk_box_pack_start(GTK_BOX(box), view->panel, TRUE, TRUE, 0);
	load_pins(view, GTK_COMBO_BOX_TEXT(combo));
	g_signal_connect(combo, "changed", G_CALLBACK(select_pinned), view);
	gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
	gint page = gtk_notebook_append_page(notebook, box, gtk_label_new(insight_tr("Pinned AI searches")));
	gtk_widget_show_all(box);
	msgwin_show_hide(TRUE);
	gtk_notebook_set_current_page(notebook, page);
	g_free(root);
}
