/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Show graph differences and source-linked test impact from two committed project trees.
 * RU: Показывает изменения графов и влияние на тесты со ссылками на два дерева коммитов. */
#include "geany.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-graph.h"
#include "insight-experiment-graph-data.h"
#include "insight-experiment-run.h"
#include "insight-i18n.h"
#include "ui_utils.h"

enum { GRAPH_DISPLAY_LIMIT = 5000 };

typedef struct
{
	gchar *directory, *revisions[2], *experiment, *command[2], *subdir[2];
	InsightGraphSnapshot *snapshots[2];
	GArray *differences, *impact;
	GtkWidget *window, *tabs, *status, *diagram, *filter, *edge_tree;
	GtkListStore *edges, *impacted;
	gboolean closed, impact_first;
} GraphReview;

static const gchar *kind_names[] = {"Call", "Dependency", "Variable write", "Changed function",
	"Related caller", "Related test", "Changed file"};

enum { STATE, KIND, FROM, TO, POSITION, INDEX, GRAPH_COLUMNS };

/* EN: Free graph view data along with snapshots, comparison arrays and captured commands.
 * RU: Освобождает окно графов data вместе со снимками, строками сравнения и командами. */
static void free_graph_review(gpointer data)
{
	GraphReview *view = data;
	g_clear_pointer(&view->differences, g_array_unref);
	g_clear_pointer(&view->impact, g_array_unref);
	g_clear_object(&view->edges);
	g_clear_object(&view->impacted);
	for (guint n = 0; n < 2; n++)
	{
		insight_graph_snapshot_free(view->snapshots[n]);
		g_free(view->revisions[n]);
		g_free(view->command[n]);
		g_free(view->subdir[n]);
	}
	g_free(view->directory);
	g_free(view->experiment);
	g_free(view);
}

/* EN: Show readonly text of source at line under parent from exact revision.
 * RU: Открывает только для чтения source на строке line из revision в parent. */
static void graph_source(GtkWidget *parent, const InsightGraphSource *source, guint line, const gchar *revision)
{
	if (!source || !line)
		return;
	gchar *title = g_strdup_printf("%.12s · %s:%u", revision, source->path, line);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(title, GTK_WINDOW(parent),
		GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	g_free(title);
	gtk_widget_set_name(dialog, "insight-graph-snapshot");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 840, 540);
	GtkWidget *text = gtk_text_view_new();
	gtk_widget_set_name(text, "insight-graph-snapshot-text");
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(text), TRUE);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(text), FALSE);
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(text));
	gtk_text_buffer_set_text(buffer, source->text, -1);
	GtkTextIter start, end;
	gtk_text_buffer_get_iter_at_line(buffer, &start, line - 1);
	end = start;
	if (!gtk_text_iter_ends_line(&end))
		gtk_text_iter_forward_to_line_end(&end);
	gtk_text_buffer_select_range(buffer, &start, &end);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), text);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), scroll, TRUE, TRUE, 0);
	g_signal_connect_swapped(dialog, "response", G_CALLBACK(gtk_widget_destroy), dialog);
	gtk_widget_show_all(dialog);
	gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(text), gtk_text_buffer_get_insert(buffer), 0.1, TRUE, 0, 0.3);
}

typedef struct
{
	GraphReview *view;
	const InsightGraphSource *source;
	guint line, side;
} GraphLink;

/* EN: Open the committed location attached to button. data is unused.
 * RU: Открывает позицию в коммите, привязанную к button. data не используется. */
static void graph_open_link(GtkButton *button, G_GNUC_UNUSED gpointer data)
{
	GraphLink *link = g_object_get_data(G_OBJECT(button), "graph-link");
	graph_source(link->view->window, link->source, link->line, link->view->revisions[link->side]);
}

/* EN: Create a clickable graph node with label pointing to source/line on side of view.
 * RU: Создаёт узел графа с label и переходом в source/line стороны side из view. */
static GtkWidget *graph_node(GraphReview *view, const gchar *label, const InsightGraphSource *source,
	guint line, guint side)
{
	GtkWidget *button = gtk_button_new_with_label(label);
	GtkWidget *caption = gtk_bin_get_child(GTK_BIN(button));
	gtk_label_set_ellipsize(GTK_LABEL(caption), PANGO_ELLIPSIZE_MIDDLE);
	gtk_label_set_max_width_chars(GTK_LABEL(caption), 48);
	gtk_widget_set_sensitive(button, source && line);
	if (source && line)
	{
		GraphLink *link = g_new0(GraphLink, 1);
		*link = (GraphLink){view, source, line, side};
		g_object_set_data_full(G_OBJECT(button), "graph-link", link, g_free);
		g_signal_connect(button, "clicked", G_CALLBACK(graph_open_link), NULL);
		gchar *position = g_strdup_printf("%.12s · %s:%u", view->revisions[side], source->path, line);
		gtk_widget_set_tooltip_text(button, position);
		g_free(position);
	}
	return button;
}

/* EN: Paint one directional edge in widget with cr. data indicates the added side.
 * RU: Рисует направленное ребро в widget через cr. data указывает добавление. */
static gboolean draw_relation(GtkWidget *widget, cairo_t *cr, gpointer data)
{
	double x = gtk_widget_get_allocated_width(widget) - 7;
	double y = gtk_widget_get_allocated_height(widget) / 2.0;
	if (GPOINTER_TO_INT(data))
		cairo_set_source_rgb(cr, 0.18, 0.57, 0.33);
	else
	{
		cairo_set_source_rgb(cr, 0.74, 0.28, 0.20);
		double dashed[] = {5, 3};
		cairo_set_dash(cr, dashed, 2, 0);
	}
	cairo_set_line_width(cr, 2.5);
	cairo_move_to(cr, 5, y);
	cairo_line_to(cr, x, y);
	cairo_stroke(cr);
	cairo_set_dash(cr, NULL, 0, 0);
	cairo_move_to(cr, x - 7, y - 5);
	cairo_line_to(cr, x, y);
	cairo_line_to(cr, x - 7, y + 5);
	cairo_stroke(cr);
	return FALSE;
}

/* EN: Draw one changed relationship identified by index from view as a lane of clickable nodes.
 * RU: Рисует связь index из view как ряд узлов с переходами к исходникам. */
static void add_relation_lane(GraphReview *view, guint index)
{
	InsightGraphDifference difference = g_array_index(view->differences, InsightGraphDifference, index);
	guint side = difference.edges[1] != NULL;
	const InsightGraphEdge *edge = difference.edges[side];
	GtkWidget *lane = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
	gtk_box_pack_start(GTK_BOX(view->diagram), lane, FALSE, FALSE, 0);
	GtkWidget *state = gtk_label_new(insight_tr(side ? "Added" : "Removed"));
	gtk_widget_set_size_request(state, 90, -1);
	gtk_box_pack_start(GTK_BOX(lane), state, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(lane), graph_node(view, edge->origin, edge->source, edge->line, side),
		TRUE, TRUE, 0);
	GtkWidget *arrow = gtk_drawing_area_new();
	gtk_widget_set_size_request(arrow, 75, 36);
	g_signal_connect(arrow, "draw", G_CALLBACK(draw_relation), GUINT_TO_POINTER(side));
	gtk_box_pack_start(GTK_BOX(lane), arrow, FALSE, FALSE, 0);
	GtkWidget *target = graph_node(view, edge->target, edge->destination ? edge->destination : edge->source,
		edge->destination ? edge->target_line : edge->line, side);
	gtk_box_pack_start(GTK_BOX(lane), target, TRUE, TRUE, 0);
}

/* EN: Show up to five selected relationships on data's shared diagram. selection supplies row identities.
 * RU: Показывает до пяти связей на общей диаграмме data. selection задаёт выбранные строки. */
static void select_relation(GtkTreeSelection *selection, gpointer data)
{
	GraphReview *view = data;
	GList *children = gtk_container_get_children(GTK_CONTAINER(view->diagram));
	for (GList *item = children; item; item = item->next)
		gtk_widget_destroy(item->data);
	g_list_free(children);
	GtkTreeModel *model;
	GList *selected = gtk_tree_selection_get_selected_rows(selection, &model);
	guint lanes = 0;
	for (GList *item = selected; item && lanes < 5; item = item->next, lanes++)
	{
		GtkTreeIter row;
		guint index;
		if (gtk_tree_model_get_iter(model, &row, item->data))
		{
			gtk_tree_model_get(model, &row, INDEX, &index, -1);
			add_relation_lane(view, index);
		}
	}
	g_list_free_full(selected, (GDestroyNotify)gtk_tree_path_free);
	gtk_widget_show_all(view->diagram);
}

/* EN: Refill data's graph list for the kind selected in combo, preserving the original row indexes.
 * RU: Заполняет список графа data по виду из combo, сохраняя исходные индексы. */
static void filter_relations(GtkComboBox *combo, gpointer data)
{
	GraphReview *view = data;
	gint kind = gtk_combo_box_get_active(combo) - 1;
	gtk_list_store_clear(view->edges);
	guint added = 0;
	GtkTreeIter first[2];
	gboolean found[2] = {FALSE, FALSE};
	for (guint n = 0; n < view->differences->len && added < GRAPH_DISPLAY_LIMIT; n++)
	{
		InsightGraphDifference row = g_array_index(view->differences, InsightGraphDifference, n);
		guint side = row.edges[1] != NULL;
		const InsightGraphEdge *edge = row.edges[side];
		if (kind >= 0 && (gint)edge->kind != kind)
			continue;
		gchar *position = g_strdup_printf("%s:%u", edge->source->path, edge->line);
		GtkTreeIter item;
		gtk_list_store_insert_with_values(view->edges, &item, -1, STATE, insight_tr(side ? "Added" : "Removed"),
			KIND, insight_tr(kind_names[edge->kind]), FROM, edge->origin, TO, edge->target,
			POSITION, position, INDEX, n, -1);
		g_free(position);
		if (!found[side])
		{
			first[side] = item;
			found[side] = TRUE;
		}
		added++;
	}
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->edge_tree));
	for (guint side = 0; side < 2; side++)
		if (found[side])
			gtk_tree_selection_select_iter(selection, &first[side]);
}

/* EN: Open data's impact row path in tree at its exact revision. column is unused.
 * RU: Открывает выбранную строку path дерева tree из data на точном коммите. column не используется. */
static void open_impact(GtkTreeView *tree, GtkTreePath *path, G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer data)
{
	GraphReview *view = data;
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter item;
	if (!gtk_tree_model_get_iter(model, &item, path))
		return;
	guint index;
	gtk_tree_model_get(model, &item, INDEX, &index, -1);
	InsightGraphImpact row = g_array_index(view->impact, InsightGraphImpact, index);
	const InsightGraphSource *source = g_hash_table_lookup(view->snapshots[row.side]->paths, row.path);
	graph_source(view->window, source, row.line, view->revisions[row.side]);
}

/* EN: Create a resizable, scrollable tree for store and return it through tree.
 * RU: Создаёт прокручиваемое дерево store с изменяемыми столбцами и возвращает его через tree. */
static GtkWidget *graph_table(GtkListStore *store, GtkWidget **tree)
{
	*tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
	const gchar *labels[] = {"Change", "Type", "From", "To", "Source location"};
	for (guint n = 0; n < G_N_ELEMENTS(labels); n++)
	{
		GtkCellRenderer *cell = gtk_cell_renderer_text_new();
		g_object_set(cell, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
		GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(insight_tr(labels[n]), cell, "text", n, NULL);
		gtk_tree_view_column_set_resizable(column, TRUE);
		gtk_tree_view_column_set_min_width(column, n >= FROM ? 140 : 100);
		gtk_tree_view_append_column(GTK_TREE_VIEW(*tree), column);
	}
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), *tree);
	return scroll;
}

/* EN: Run the configured check corresponding to button from data at the compared experiment commit.
 * RU: Запускает выбранную через button настроенную проверку data на сравниваемом коммите. */
static void run_impact_check(GtkButton *button, gpointer data)
{
	GraphReview *view = data;
	guint n = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "check-slot"));
	if (n < G_N_ELEMENTS(view->command))
		insight_experiment_run_commit_start(view->window, view->directory, view->experiment, view->revisions[1],
			view->command[n], view->subdir[n], NULL);
}

/* EN: Populate the graph and impact tabs of view from the completed worker lists.
 * RU: Заполняет вкладки графа и влияния view по спискам фоновой задачи. */
static void populate_graph_review(GraphReview *view)
{
	view->edges = gtk_list_store_new(GRAPH_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_UINT);
	view->impacted = gtk_list_store_new(GRAPH_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_UINT);
	GtkWidget *edges = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	GtkWidget *impact = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_notebook_append_page(GTK_NOTEBOOK(view->tabs), edges, gtk_label_new(insight_tr("Graph differences")));
	gtk_notebook_append_page(GTK_NOTEBOOK(view->tabs), impact, gtk_label_new(insight_tr("Review impact")));
	view->filter = gtk_combo_box_text_new();
	gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(view->filter), insight_tr("All relationships"));
	for (guint n = 0; n <= GRAPH_WRITE; n++)
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(view->filter), insight_tr(kind_names[n]));
	gtk_box_pack_start(GTK_BOX(edges), view->filter, FALSE, FALSE, 0);
	view->diagram = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_widget_set_name(view->diagram, "insight-graph-comparison-diagram");
	gtk_box_pack_start(GTK_BOX(edges), view->diagram, FALSE, FALSE, 4);
	gtk_box_pack_start(GTK_BOX(edges), graph_table(view->edges, &view->edge_tree), TRUE, TRUE, 0);
	gtk_widget_set_name(view->edge_tree, "insight-graph-comparison-edges");
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->edge_tree));
	gtk_tree_selection_set_mode(selection, GTK_SELECTION_MULTIPLE);
	g_signal_connect(selection, "changed", G_CALLBACK(select_relation), view);
	g_signal_connect(view->filter, "changed", G_CALLBACK(filter_relations), view);
	gtk_combo_box_set_active(GTK_COMBO_BOX(view->filter), 0);

	GtkWidget *list;
	gtk_box_pack_start(GTK_BOX(impact), graph_table(view->impacted, &list), TRUE, TRUE, 0);
	gtk_widget_set_name(list, "insight-graph-impact-list");
	gtk_tree_view_column_set_visible(gtk_tree_view_get_column(GTK_TREE_VIEW(list), TO), FALSE);
	g_signal_connect(list, "row-activated", G_CALLBACK(open_impact), view);
	const InsightGraphKind order[] = {GRAPH_TEST, GRAPH_FUNCTION, GRAPH_CALLER, GRAPH_FILE};
	guint count = 0;
	for (guint k = 0; k < G_N_ELEMENTS(order); k++)
		for (guint n = 0; n < view->impact->len && count < GRAPH_DISPLAY_LIMIT; n++)
		{
			InsightGraphImpact row = g_array_index(view->impact, InsightGraphImpact, n);
			if (row.kind != order[k])
				continue;
			gchar *position = g_strdup_printf("%s:%u", row.path, row.line);
			gtk_list_store_insert_with_values(view->impacted, NULL, -1, STATE,
				insight_tr(row.side ? "Current revision" : "Baseline revision"),
				KIND, insight_tr(kind_names[row.kind]), FROM, row.label, POSITION, position, INDEX, n, -1);
			g_free(position);
			count++;
		}
	GtkWidget *checks = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(impact), checks, FALSE, FALSE, 0);
	for (guint n = 0; n < G_N_ELEMENTS(view->command); n++)
		if (view->command[n] && *view->command[n] && view->experiment)
		{
			GtkWidget *button = gtk_button_new_with_label(insight_tr(n ? "Run configured tests" : "Run configured build"));
			gtk_widget_set_tooltip_text(button, view->command[n]);
			g_object_set_data(G_OBJECT(button), "check-slot", GUINT_TO_POINTER(n));
			g_signal_connect(button, "clicked", G_CALLBACK(run_impact_check), view);
			gtk_box_pack_start(GTK_BOX(checks), button, FALSE, FALSE, 0);
		}
	gtk_widget_show_all(view->tabs);
	gtk_notebook_set_current_page(GTK_NOTEBOOK(view->tabs), view->impact_first ? 1 : 0);
}

/* EN: Load the two committed trees for view in data and return result to task; object is unused.
 * cancel interrupts snapshot loading. All GTK updates happen in the completion callback.
 * RU: Загружает два дерева коммитов view из data и завершает task. object не используется.
 * cancel прекращает загрузку. GTK обновляется только по завершении. */
static void graph_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	GraphReview *view = data;
	GHashTable *changed = insight_graph_changed_paths(view->directory, view->revisions[0], view->revisions[1], cancel);
	for (guint side = 0; changed && side < 2 && !g_cancellable_is_cancelled(cancel); side++)
	{
		view->snapshots[side] = insight_graph_snapshot_load(view->directory, view->revisions[side], changed, cancel);
		if (view->snapshots[side])
			insight_graph_collect(view->snapshots[side], cancel);
	}
	g_clear_pointer(&changed, g_hash_table_unref);
	gboolean ok = view->snapshots[0] && view->snapshots[1] && !g_cancellable_is_cancelled(cancel);
	if (ok)
	{
		view->differences = insight_graph_differences(view->snapshots[0], view->snapshots[1]);
		view->impact = insight_graph_impact(view->snapshots[0], view->snapshots[1]);
	}
	g_task_return_boolean(task, ok);
}

/* EN: Show the completed graph in object using result. data is unused.
 * RU: Показывает завершённый граф result в object. data не используется. */
static void graph_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	GraphReview *view = g_object_get_data(object, "experiment-graph-review");
	gboolean ok = g_task_propagate_boolean(G_TASK(result), NULL);
	if (view->closed)
		return;
	if (!ok)
	{
		gtk_label_set_text(GTK_LABEL(view->status), insight_tr("Could not read the selected Git snapshots."));
		return;
	}
	gchar *summary = g_strdup_printf(insight_tr("%u relationship changes · %u impact locations"),
		view->differences->len, view->impact->len);
	gchar *message = g_strconcat(summary, "\n", insight_tr("Lexical calls, literal dependencies and assignment sites."),
		view->snapshots[0]->limited || view->snapshots[1]->limited ||
		view->differences->len > GRAPH_DISPLAY_LIMIT || view->impact->len > GRAPH_DISPLAY_LIMIT ?
		insight_tr(" Some sources or locations exceed the analysis limits.") : "", NULL);
	gtk_label_set_text(GTK_LABEL(view->status), message);
	g_free(message);
	g_free(summary);
	populate_graph_review(view);
}

/* EN: Stop graph work in window on close using cancel.
 * RU: Прерывает построение графа window при закрытии через cancel. */
static void graph_closed(GtkWidget *window, gpointer cancel)
{
	GraphReview *view = g_object_get_data(G_OBJECT(window), "experiment-graph-review");
	view->closed = TRUE;
	g_cancellable_cancel(cancel);
}

/* EN: Compare left/right in directory under parent. Optional experiment/project_root enable configured checks.
 * impact_first selects the review-impact tab after loading.
 * RU: Сравнивает left/right из directory в parent. experiment/project_root включают настроенные проверки.
 * impact_first открывает вкладку влияния после загрузки. */
void insight_experiment_graph_show(GtkWidget *parent, const gchar *directory, const gchar *left,
	const gchar *right, const gchar *experiment, const gchar *project_root, gboolean impact_first)
{
	if (!insight_private_git_object_id(left) || !insight_private_git_object_id(right))
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Save both revisions before comparing their graphs."));
		return;
	}
	GraphReview *view = g_new0(GraphReview, 1);
	view->directory = g_strdup(directory);
	view->revisions[0] = g_strdup(left);
	view->revisions[1] = g_strdup(right);
	view->experiment = g_strdup(experiment);
	view->impact_first = impact_first;
	if (experiment && project_root)
		for (guint n = 0; n < G_N_ELEMENTS(view->command); n++)
			view->command[n] = insight_experiment_configured_command(n, project_root, &view->subdir[n]);
	GtkWidget *window = view->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(window, "insight-experiment-graph-compare");
	gtk_window_set_title(GTK_WINDOW(window), insight_tr("Compare committed graphs…"));
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
	gtk_window_set_destroy_with_parent(GTK_WINDOW(window), TRUE);
	gtk_window_set_modal(GTK_WINDOW(window), gtk_window_get_modal(GTK_WINDOW(parent)));
	gtk_window_set_default_size(GTK_WINDOW(window), 940, 580);
	g_object_set_data_full(G_OBJECT(window), "experiment-graph-review", view, free_graph_review);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	gtk_container_add(GTK_CONTAINER(window), box);
	gchar *caption = g_strdup_printf("%.12s → %.12s", left, right);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(caption), FALSE, FALSE, 0);
	g_free(caption);
	view->status = gtk_label_new(insight_tr("Reading committed sources for comparison…"));
	gtk_widget_set_name(view->status, "insight-experiment-graph-status");
	gtk_label_set_line_wrap(GTK_LABEL(view->status), TRUE);
	gtk_box_pack_start(GTK_BOX(box), view->status, FALSE, FALSE, 0);
	view->tabs = gtk_notebook_new();
	gtk_box_pack_start(GTK_BOX(box), view->tabs, TRUE, TRUE, 0);
	GCancellable *cancel = g_cancellable_new();
	g_object_set_data_full(G_OBJECT(window), "experiment-graph-cancel", cancel, g_object_unref);
	g_signal_connect(window, "destroy", G_CALLBACK(graph_closed), cancel);
	GTask *task = g_task_new(window, cancel, graph_ready, NULL);
	g_task_set_task_data(task, view, NULL);
	gtk_widget_show_all(window);
	g_task_run_in_thread(task, graph_worker);
	g_object_unref(task);
}
