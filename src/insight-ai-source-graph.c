/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Displays assistant-inferred relationships with verified source navigation.
 * RU: Показывает предполагаемые ИИ связи с проверяемыми переходами в исходники. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "editor.h"
#include "insight-ai-actions.h"
#include "insight-ai-drafts.h"
#include "insight-ai-workspace.h"
#include "insight-i18n.h"
#include "project.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <string.h>

enum { NODE_WIDTH = 250, NODE_HEIGHT = 62, COLUMN = 314, ROW = 126, MAX_NODES = 48 };

typedef struct
{
	gchar *id, *path, *digest, *label, *role;
	guint line, x, y;
} SourceNode;

typedef struct
{
	guint from, to;
	gboolean indexed;
	gchar *label;
} SourceEdge;

typedef struct
{
	gchar *project, *root;
	GtkWidget *status;
	GPtrArray *nodes, *edges;
} SourceGraph;

/* EN: Release node and its strings.
 * RU: Освобождает node и его строки. */
static void node_free(gpointer node)
{
	SourceNode *entry = node;
	g_free(entry->id);
	g_free(entry->path);
	g_free(entry->digest);
	g_free(entry->role);
	g_free(entry->label);
	g_free(entry);
}

/* EN: Release edge and its annotation.
 * RU: Освобождает edge и его подпись. */
static void edge_free(gpointer edge)
{
	SourceEdge *entry = edge;
	g_free(entry->label);
	g_free(entry);
}

/* EN: Release graph when its window is finalized.
 * RU: Освобождает graph после уничтожения его окна. */
static void graph_free(gpointer graph)
{
	SourceGraph *view = graph;
	g_ptr_array_unref(view->nodes);
	g_ptr_array_unref(view->edges);
	g_free(view->project);
	g_free(view->root);
	g_free(view);
}

/* EN: Find id in view. Return the array size for an unresolved ID.
 * RU: Ищет id в view. Для неизвестного ID возвращает размер массива. */
static guint node_index(SourceGraph *view, const gchar *id)
{
	for (guint n = 0; id && n < view->nodes->len; n++)
		if (!g_strcmp0(((SourceNode *)view->nodes->pdata[n])->id, id))
			return n;
	return view->nodes->len;
}

/* EN: Decode the checked fields in group and append a node to view when valid.
 * RU: Загружает проверенные поля group и добавляет узел в view при успехе. */
static gboolean load_node(SourceGraph *view, GKeyFile *action, const gchar *group)
{
	SourceNode *node = g_new0(SourceNode, 1);
	node->id = g_key_file_get_string(action, group, "id", NULL);
	node->path = g_key_file_get_string(action, group, "path", NULL);
	node->digest = g_key_file_get_string(action, group, "digest", NULL);
	node->label = g_key_file_get_string(action, group, "label", NULL);
	node->role = g_key_file_get_string(action, group, "role", NULL);
	gint line = g_key_file_get_integer(action, group, "line", NULL);
	gchar *path = insight_ai_action_path(view->root, node->path);
	gboolean valid = path && node->id && node_index(view, node->id) == view->nodes->len &&
		node->label && node->digest && strlen(node->digest) == 64 &&
		strspn(node->digest, "0123456789abcdef") == 64 && line > 0 && line <= 2000000;
	g_free(path);
	if (!valid)
	{
		node_free(node);
		return FALSE;
	}
	node->line = line;
	g_ptr_array_add(view->nodes, node);
	return TRUE;
}

/* EN: Decode edge group and append it to view if both endpoints exist.
 * RU: Загружает ребро group и добавляет его в view, если обе вершины существуют. */
static gboolean load_edge(SourceGraph *view, GKeyFile *action, const gchar *group)
{
	gchar *from = g_key_file_get_string(action, group, "from", NULL);
	gchar *to = g_key_file_get_string(action, group, "to", NULL);
	guint first = node_index(view, from), last = node_index(view, to);
	g_free(from);
	g_free(to);
	if (first == view->nodes->len || last == view->nodes->len)
		return FALSE;
	SourceEdge *edge = g_new0(SourceEdge, 1);
	edge->from = first;
	edge->to = last;
	edge->label = g_key_file_get_string(action, group, "label", NULL);
	gchar *evidence = g_key_file_get_string(action, group, "evidence", NULL);
	edge->indexed = !g_strcmp0(evidence, "indexed-call");
	g_free(evidence);
	g_ptr_array_add(view->edges, edge);
	return TRUE;
}

/* EN: Place view's nodes in dependency order, breaking cycles in input order. Size canvas to fit them.
 * RU: Расставляет узлы view по зависимостям, разрывая циклы в порядке ввода. Подбирает размер canvas. */
static void position_nodes(SourceGraph *view, GtkWidget *canvas)
{
	guint levels[MAX_NODES] = {0}, columns[MAX_NODES] = {0}, incoming[MAX_NODES] = {0};
	gboolean placed[MAX_NODES] = {FALSE};
	guint width = 0, height = 0;
	for (guint e = 0; e < view->edges->len; e++)
	{
		SourceEdge *edge = view->edges->pdata[e];
		incoming[edge->to]++;
	}
	for (guint n = 0; n < view->nodes->len; n++)
	{
		guint next = view->nodes->len;
		for (guint i = 0; i < view->nodes->len; i++)
			if (!placed[i] && (next == view->nodes->len || incoming[i] < incoming[next]))
				next = i;
		placed[next] = TRUE;
		SourceNode *node = view->nodes->pdata[next];
		guint column = columns[levels[next]]++;
		node->x = 30 + column * COLUMN;
		node->y = 24 + levels[next] * ROW;
		width = MAX(width, node->x + NODE_WIDTH + 32);
		height = MAX(height, node->y + NODE_HEIGHT + 35);
		for (guint e = 0; e < view->edges->len; e++)
		{
			SourceEdge *edge = view->edges->pdata[e];
			if (edge->from == next && !placed[edge->to])
			{
				incoming[edge->to]--;
				levels[edge->to] = MAX(levels[edge->to], levels[next] + 1);
			}
		}
	}
	gtk_widget_set_size_request(canvas, width, height);
}

/* EN: Draw one ellipsized line of text in widget on cr at x/y, at most width pixels.
 * RU: Рисует строку text в widget на cr в точке x/y до width пикселей с многоточием. */
static void graph_text(GtkWidget *widget, cairo_t *cr, const gchar *text, double x, double y, gint width)
{
	if (!text || !*text)
		return;
	PangoLayout *layout = gtk_widget_create_pango_layout(widget, text);
	pango_layout_set_single_paragraph_mode(layout, TRUE);
	pango_layout_set_width(layout, width * PANGO_SCALE);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
	cairo_move_to(cr, x, y);
	pango_cairo_show_layout(cr, layout);
	g_object_unref(layout);
}

/* EN: Draw a directed connector and annotation for edge in view on widget/cr.
 * RU: Рисует направленное ребро edge и его подпись для view на widget/cr. */
static void draw_edge(GtkWidget *widget, cairo_t *cr, SourceGraph *view, SourceEdge *edge)
{
	SourceNode *from = view->nodes->pdata[edge->from], *to = view->nodes->pdata[edge->to];
	double x1 = from->x + NODE_WIDTH / 2.0, y1 = from->y + NODE_HEIGHT;
	double x2 = to->x + NODE_WIDTH / 2.0, y2 = to->y;
	gboolean back = from->y >= to->y;
	if (back)
	{
		x1 = from->x + NODE_WIDTH;
		x2 = to->x + NODE_WIDTH;
		y1 = from->y + NODE_HEIGHT - 12;
		y2 = to->y + 13;
	}
	double cx = !back ? (x1 + x2) / 2 : MAX(x1, x2) + 22;
	double cy = (y1 + y2) / 2;
	const double dash[] = {5, 4};
	if (!edge->indexed)
		cairo_set_dash(cr, dash, G_N_ELEMENTS(dash), 0);
	cairo_move_to(cr, x1, y1);
	cairo_curve_to(cr, back ? cx : x1, cy, back ? cx : x2, cy, x2, y2);
	cairo_stroke(cr);
	cairo_set_dash(cr, NULL, 0, 0);
	double dx = back ? 9 : 0, dy = back ? 0 : -9;
	cairo_move_to(cr, x2, y2);
	cairo_line_to(cr, x2 + dx + dy / 2, y2 + dy - dx / 2);
	cairo_line_to(cr, x2 + dx - dy / 2, y2 + dy + dx / 2);
	cairo_close_path(cr);
	cairo_fill(cr);
	graph_text(widget, cr, edge->label, cx + 4, cy - 18, 220);
}

/* EN: Paint view's graph into widget/cr and keep the standard GTK event propagation.
 * RU: Рисует граф view в widget/cr и сохраняет стандартную обработку событий GTK. */
static gboolean draw_graph(GtkWidget *widget, cairo_t *cr, gpointer view)
{
	SourceGraph *graph = view;
	cairo_set_source_rgb(cr, 0.95, 0.97, 0.99);
	cairo_paint(cr);
	cairo_set_source_rgb(cr, 0.20, 0.33, 0.48);
	cairo_set_line_width(cr, 1.4);
	for (guint e = 0; e < graph->edges->len; e++)
		draw_edge(widget, cr, graph, graph->edges->pdata[e]);
	for (guint n = 0; n < graph->nodes->len; n++)
	{
		SourceNode *node = graph->nodes->pdata[n];
		cairo_rectangle(cr, node->x, node->y, NODE_WIDTH, NODE_HEIGHT);
		cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
		cairo_fill_preserve(cr);
		cairo_set_source_rgb(cr, 0.16, 0.34, 0.53);
		cairo_stroke(cr);
		gchar *location = g_strdup_printf("%s:%u", node->path, node->line);
		graph_text(widget, cr, node->label, node->x + 10, node->y + 10, NODE_WIDTH - 20);
		graph_text(widget, cr, location, node->x + 10, node->y + 34, NODE_WIDTH - 20);
		g_free(location);
	}
	return FALSE;
}

/* EN: Open node n from graph only when the active project and the source snapshot still match.
 * RU: Открывает узел n из graph только при совпадении активного проекта и снимка исходника. */
static void open_node(SourceGraph *graph, guint n)
{
	SourceNode *node = graph->nodes->pdata[n];
	gchar *base = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(app->project->file_name, graph->project) &&
		!g_strcmp0(base, graph->root);
	g_free(base);
	gchar *path = same ? insight_ai_action_path(graph->root, node->path) : NULL;
	InsightAiFile source = {.name = node->path, .base_sha256 = node->digest};
	gchar *text = path ? insight_ai_workspace_original(graph->root, &source) : NULL;
	gchar *digest = text ? g_compute_checksum_for_string(G_CHECKSUM_SHA256, text, -1) : NULL;
	gchar *native = path ? g_filename_from_utf8(path, -1, NULL, NULL, NULL) : NULL;
	GeanyDocument *doc = NULL;
	if (native && !g_strcmp0(digest, node->digest))
		doc = insight_ai_drafts_project_has(path) ? insight_ai_drafts_open(path) :
			document_open_file(native, FALSE, NULL, NULL);
	gboolean opened = DOC_VALID(doc) && node->line <= (guint)sci_get_line_count(doc->editor->sci);
	if (opened)
	{
		editor_goto_pos(doc->editor, sci_get_position_from_line(doc->editor->sci, node->line - 1), TRUE);
		gtk_window_present(GTK_WINDOW(main_widgets.window));
	}
	gtk_label_set_text(GTK_LABEL(graph->status), insight_tr(opened ? "Select a diagram step to open its source." :
		"The diagram source has changed or is unavailable. Rebuild the diagram."));
	g_free(native);
	g_free(digest);
	g_free(text);
	g_free(path);
}

/* EN: Activate a source node at event's coordinates inside canvas, using view for lookup.
 * RU: Активирует узел по координатам event внутри canvas, используя view для поиска. */
static gboolean graph_click(G_GNUC_UNUSED GtkWidget *canvas, GdkEventButton *event, gpointer view)
{
	SourceGraph *graph = view;
	for (guint n = 0; event->button == 1 && n < graph->nodes->len; n++)
	{
		SourceNode *node = graph->nodes->pdata[n];
		if (event->x >= node->x && event->x <= node->x + NODE_WIDTH &&
			event->y >= node->y && event->y <= node->y + NODE_HEIGHT)
		{
			open_node(graph, n);
			return TRUE;
		}
	}
	return FALSE;
}

/* EN: Open the graph node selected by path in list, with column unused and view the graph.
 * RU: Открывает узел view по path в list. Столбец column не используется. */
static void node_activated(G_GNUC_UNUSED GtkTreeView *list, GtkTreePath *path,
	G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer view)
{
	SourceGraph *graph = view;
	gint *indices = gtk_tree_path_get_indices(path);
	if (indices && indices[0] >= 0 && (guint)indices[0] < graph->nodes->len)
		open_node(graph, indices[0]);
}

/* EN: Return the localized role corresponding to node.
 * RU: Возвращает переведённое название роли node. */
static const gchar *node_role(const SourceNode *node)
{
	const gchar *roles[] = {"read", "write", "condition", "call-site", "function"};
	const gchar *names[] = {"Read", "Write", "Condition", "Call site", "Function"};
	for (guint n = 0; n < G_N_ELEMENTS(roles); n++)
		if (!g_strcmp0(node->role, roles[n]))
			return insight_tr(names[n]);
	return insight_tr("Step");
}

/* EN: Return a keyboard-navigable list of view's nodes and their exact source locations.
 * RU: Возвращает список узлов view и точных мест в исходнике для навигации с клавиатуры. */
static GtkWidget *node_list(SourceGraph *view)
{
	GtkListStore *store = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
	for (guint n = 0; n < view->nodes->len; n++)
	{
		SourceNode *node = view->nodes->pdata[n];
		gchar *location = g_strdup_printf("%s:%u", node->path, node->line);
		GtkTreeIter row;
		gtk_list_store_insert_with_values(store, &row, -1, 0, node->label, 1, node_role(node), 2, location, -1);
		g_free(location);
	}
	GtkWidget *list = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
	g_object_unref(store);
	const gchar *columns[] = {"Step", "Role", "Source location"};
	for (guint i = 0; i < G_N_ELEMENTS(columns); i++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(list), -1, insight_tr(columns[i]),
			gtk_cell_renderer_text_new(), "text", i, NULL);
	gtk_widget_set_name(list, "insight-ai-source-graph-list");
	g_signal_connect(list, "row-activated", G_CALLBACK(node_activated), view);
	return list;
}

/* EN: Display the source diagram in action for project and root. Reject malformed or out-of-project nodes.
 * RU: Показывает диаграмму action для project и root. Отклоняет неверные и чужие узлы. */
void insight_ai_source_graph(const gchar *project, const gchar *root, GKeyFile *action)
{
	gint nodes = g_key_file_get_integer(action, "action", "nodes", NULL);
	gint edges = g_key_file_get_integer(action, "action", "edges", NULL);
	if (nodes < 1 || nodes > MAX_NODES || edges < 0 || edges > 96)
		return;
	SourceGraph *view = g_new0(SourceGraph, 1);
	view->project = g_strdup(project);
	view->root = g_strdup(root);
	view->nodes = g_ptr_array_new_with_free_func(node_free);
	view->edges = g_ptr_array_new_with_free_func(edge_free);
	gboolean valid = TRUE;
	for (gint i = 0; i < nodes + edges && valid; i++)
	{
		gchar *key = i < nodes ? g_strdup_printf("node-%d", i) : g_strdup_printf("edge-%d", i - nodes);
		valid = i < nodes ? load_node(view, action, key) : load_edge(view, action, key);
		g_free(key);
	}
	if (!valid)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("The diagram source has changed or is unavailable. Rebuild the diagram."));
		graph_free(view);
		return;
	}
	GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(window, "insight-ai-source-graph");
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(main_widgets.window));
	gtk_window_set_destroy_with_parent(GTK_WINDOW(window), TRUE);
	gtk_window_set_default_size(GTK_WINDOW(window), 850, 620);
	gchar *title = g_key_file_get_string(action, "action", "title", NULL);
	gtk_window_set_title(GTK_WINDOW(window), title ? title : insight_tr("AI source diagram"));
	g_free(title);
	g_object_set_data_full(G_OBJECT(window), "source-graph", view, graph_free);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_add(GTK_CONTAINER(window), box);
	view->status = gtk_label_new(insight_tr("Select a diagram step to open its source."));
	gtk_box_pack_start(GTK_BOX(box), view->status, FALSE, FALSE, 6);
	GtkWidget *legend = gtk_label_new(insight_tr("Solid: indexed static call. Dashed: relationship suggested by AI."));
	gtk_widget_set_name(legend, "insight-ai-source-graph-evidence");
	gtk_label_set_line_wrap(GTK_LABEL(legend), TRUE);
	gtk_box_pack_start(GTK_BOX(box), legend, FALSE, FALSE, 0);
	GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
	gtk_box_pack_start(GTK_BOX(box), paned, TRUE, TRUE, 0);
	GtkWidget *canvas = gtk_drawing_area_new();
	position_nodes(view, canvas);
	gtk_widget_add_events(canvas, GDK_BUTTON_PRESS_MASK);
	g_signal_connect(canvas, "draw", G_CALLBACK(draw_graph), view);
	g_signal_connect(canvas, "button-press-event", G_CALLBACK(graph_click), view);
	GtkWidget *graph_scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(graph_scroll), canvas);
	gtk_paned_pack1(GTK_PANED(paned), graph_scroll, TRUE, FALSE);
	GtkWidget *list_scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(list_scroll), node_list(view));
	gtk_widget_set_size_request(list_scroll, -1, 125);
	gtk_paned_pack2(GTK_PANED(paned), list_scroll, FALSE, FALSE);
	gtk_widget_show_all(window);
}
