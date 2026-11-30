/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Displays and lazily expands the incoming and outgoing Swift call trees.
 * RU: Показывает деревья входящих и исходящих вызовов Swift и раскрывает их по запросу. */

#define SWIFT_CALL_TREE_LIMIT 1024
#define SWIFT_CALL_DEPTH_LIMIT 24

enum
{
	SWIFT_CALL_NAME,
	SWIFT_CALL_FILE,
	SWIFT_CALL_LINE,
	SWIFT_CALL_SITES,
	SWIFT_CALL_URI,
	SWIFT_CALL_SOURCE_LINE,
	SWIFT_CALL_COLUMN,
	SWIFT_CALL_TOKEN,
	SWIFT_CALL_UNLOADED,
	SWIFT_CALL_COLUMNS
};

typedef struct
{
	gchar *name;
	gchar *uri;
	gchar *token;
	gint line;
	gint column;
	gint sites;
} SwiftCall;

static struct
{
	GtkTreeView *tree;
	GtkTreeStore *store;
	GtkWidget *status;
	GtkWidget *callees;
	GPtrArray *roots;
	GHashTable *pending;
	gint prepare;
	guint rows;
	gboolean truncated;
} swift_calls;

/* EN: Free the call item and base64 token in data.
 * RU: Освобождает элемент вызова и токен Base64 из data. */
static void swift_call_free(gpointer data)
{
	SwiftCall *call = data;
	g_free(call->name);
	g_free(call->uri);
	g_free(call->token);
	g_free(call);
}

/* EN: Set the call hierarchy status to localized key or provided message.
 * RU: Задаёт состояние иерархии локализованным key или переданным message. */
static void swift_calls_status(const gchar *key, const gchar *message)
{
	if (!swift_calls.status)
		return;
	if (message)
		insight_i18n_text(G_OBJECT(swift_calls.status), "label", key, message);
	else
		insight_i18n_key(G_OBJECT(swift_calls.status), "label", key);
}

/* EN: Discard roots, nodes and pending requests. key describes the empty view.
 * RU: Сбрасывает корни, узлы и ожидающие запросы. key описывает пустой вид. */
static void swift_calls_clear(const gchar *key)
{
	swift_calls.prepare = 0;
	swift_calls.rows = 0;
	swift_calls.truncated = FALSE;
	g_clear_pointer(&swift_calls.pending, g_hash_table_unref);
	g_clear_pointer(&swift_calls.roots, g_ptr_array_unref);
	if (swift_calls.store)
		gtk_tree_store_clear(swift_calls.store);
	swift_calls_status(key, NULL);
}

/* EN: Invalidate loaded or in-flight relationships after an editor text change.
 * RU: Сбрасывает загруженные и запрошенные связи после изменения текста. */
static void swift_calls_source_changed(void)
{
	if (swift_calls.roots)
		swift_calls_clear("Swift source changed. Open Call Hierarchy again.");
}

/* EN: Add a status or loading placeholder under parent, with localized key.
 * A true unloaded value allows the parent to request children on expansion.
 * RU: Добавляет сообщение с локализованным key под parent. Значение unloaded
 * разрешает загрузку дочерних узлов при раскрытии родителя. */
static void swift_calls_placeholder(GtkTreeIter *parent, const gchar *key, gboolean unloaded)
{
	GtkTreeIter iter;
	gtk_tree_store_append(swift_calls.store, &iter, parent);
	gtk_tree_store_set(swift_calls.store, &iter, SWIFT_CALL_NAME, insight_tr(key),
		SWIFT_CALL_UNLOADED, unloaded, -1);
}

/* EN: Check whether call can expand under parent, limiting depth and
 * terminating at recursive declarations already present on this branch.
 * RU: Проверяет возможность раскрытия call под parent, ограничивая глубину
 * и завершая ветку, если это объявление уже встречалось в ней. */
static gboolean swift_calls_expandable(GtkTreeIter *parent, const SwiftCall *call)
{
	GtkTreeModel *model = GTK_TREE_MODEL(swift_calls.store);
	GtkTreeIter ancestor;
	guint depth = 0;
	while (parent)
	{
		gchar *uri = NULL;
		gchar *name = NULL;
		gint line, column;
		gtk_tree_model_get(model, parent, SWIFT_CALL_URI, &uri, SWIFT_CALL_NAME, &name,
			SWIFT_CALL_SOURCE_LINE, &line, SWIFT_CALL_COLUMN, &column, -1);
		gboolean recursive = g_strcmp0(uri, call->uri) == 0 && g_strcmp0(name, call->name) == 0 &&
			line == call->line && column == call->column;
		g_free(uri);
		g_free(name);
		if (recursive || ++depth >= SWIFT_CALL_DEPTH_LIMIT)
			return FALSE;
		GtkTreeIter next;
		if (!gtk_tree_model_iter_parent(model, &next, parent))
			break;
		ancestor = next;
		parent = &ancestor;
	}
	return TRUE;
}

/* EN: Append call under parent, with an expansion placeholder for a new branch.
 * Return false at the maximum number of loaded nodes.
 * RU: Добавляет call под parent с местом для раскрытия новой ветки.
 * Возвращает false при достижении максимального числа узлов. */
static gboolean swift_calls_add(GtkTreeIter *parent, const SwiftCall *call)
{
	if (swift_calls.rows >= SWIFT_CALL_TREE_LIMIT)
		return FALSE;
	swift_calls.rows++;
	gchar *file = swift_display_path(call->uri);
	gchar *line = g_strdup_printf("%d", call->line + 1);
	gchar *sites = call->sites ? g_strdup_printf("%d", call->sites) : NULL;
	GtkTreeIter iter;
	gtk_tree_store_append(swift_calls.store, &iter, parent);
	gtk_tree_store_set(swift_calls.store, &iter, SWIFT_CALL_NAME, call->name,
		SWIFT_CALL_FILE, file ? file : call->uri, SWIFT_CALL_LINE, line,
		SWIFT_CALL_SITES, sites, SWIFT_CALL_URI, call->uri,
		SWIFT_CALL_SOURCE_LINE, call->line, SWIFT_CALL_COLUMN, call->column,
		SWIFT_CALL_TOKEN, call->token, -1);
	if (swift_calls_expandable(parent, call))
		swift_calls_placeholder(&iter, "Expand to load calls", TRUE);
	g_free(sites);
	g_free(line);
	g_free(file);
	return TRUE;
}

/* EN: Load children of iter once when path expands in tree. data is unused.
 * RU: Однократно запрашивает потомков iter при раскрытии path в tree. data не используется. */
static void swift_calls_expand(GtkTreeView *tree, GtkTreeIter *iter, GtkTreePath *path, gpointer data)
{
	(void)data;
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter child;
	gboolean unloaded = FALSE;
	if (!gtk_tree_model_iter_children(model, &child, iter))
		return;
	gtk_tree_model_get(model, &child, SWIFT_CALL_UNLOADED, &unloaded, -1);
	if (!unloaded)
		return;
	gchar *token = NULL;
	gtk_tree_model_get(model, iter, SWIFT_CALL_TOKEN, &token, -1);
	gint identifier = ++swift.next_request;
	const gchar *direction = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(swift_calls.callees)) ?
		"outgoing" : "incoming";
	const gchar *key = "Could not request Swift call hierarchy";
	if (swift_calls.rows >= SWIFT_CALL_TREE_LIMIT)
		key = "More calls omitted";
	else if (token && insight_swift_lsp_send(swift.transport,
		g_strdup_printf("calls-expand\t%s\t%d\t%s\n", direction, identifier, token)))
	{
		GtkTreeRowReference *row = gtk_tree_row_reference_new(model, path);
		g_hash_table_insert(swift_calls.pending, GINT_TO_POINTER(identifier), row);
		key = "Loading Swift calls…";
	}
	gtk_tree_store_set(swift_calls.store, &child, SWIFT_CALL_NAME, insight_tr(key),
		SWIFT_CALL_UNLOADED, FALSE, -1);
	g_free(token);
}

/* EN: Rebuild the loaded tree from its cached roots and expand the first root.
 * RU: Строит дерево заново из сохранённых корней и раскрывает первый корень. */
static void swift_calls_show(void)
{
	g_hash_table_remove_all(swift_calls.pending);
	gtk_tree_store_clear(swift_calls.store);
	swift_calls.rows = 0;
	for (guint i = 0; i < swift_calls.roots->len; i++)
		swift_calls_add(NULL, g_ptr_array_index(swift_calls.roots, i));
	if (swift_calls.truncated)
		swift_calls_placeholder(NULL, "More calls omitted", FALSE);
	GtkTreePath *first = gtk_tree_path_new_first();
	gtk_tree_view_expand_row(swift_calls.tree, first, FALSE);
	gtk_tree_path_free(first);
}

/* EN: Rebuild the tree when the newly active direction button changes. data is unused.
 * RU: Перестраивает дерево при выборе направления button. data не используется. */
static void swift_calls_direction(GtkToggleButton *button, gpointer data)
{
	(void)data;
	if (gtk_toggle_button_get_active(button) && swift_calls.roots && !swift_calls.prepare)
		swift_calls_show();
}

/* EN: Jump to the declaration line for path in tree. column and data are unused.
 * Index-provided columns can be UTF-8 byte columns in SourceKit-LSP.
 * RU: Переходит к строке объявления для path в tree. column и data не используются.
 * SourceKit-LSP может возвращать из индекса байтовые столбцы UTF-8. */
static void swift_calls_activate(GtkTreeView *tree, GtkTreePath *path, GtkTreeViewColumn *column, gpointer data)
{
	(void)column;
	(void)data;
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter iter;
	if (!gtk_tree_model_get_iter(model, &iter, path))
		return;
	gchar *uri = NULL;
	SwiftSpan span = {0};
	gtk_tree_model_get(model, &iter, SWIFT_CALL_URI, &uri, SWIFT_CALL_SOURCE_LINE, &span.line, -1);
	if (uri && !swift_jump(uri, &span))
		ui_set_statusbar(TRUE, "%s", insight_tr("Swift source location is unavailable"));
	g_free(uri);
}

/* EN: Create the hierarchy tree and its direction controls within the Swift pane.
 * RU: Создаёт дерево и переключатель направления в панели Swift. */
static GtkWidget *swift_calls_panel(void)
{
	GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	GtkWidget *callers = gtk_radio_button_new(NULL);
	swift_calls.callees = gtk_radio_button_new_from_widget(GTK_RADIO_BUTTON(callers));
	swift_calls.status = gtk_label_new(NULL);
	gtk_widget_set_name(callers, "insight-swift-callers");
	gtk_widget_set_name(swift_calls.callees, "insight-swift-callees");
	gtk_widget_set_name(swift_calls.status, "insight-swift-calls-status");
	gtk_label_set_xalign(GTK_LABEL(swift_calls.status), 0);
	gtk_label_set_ellipsize(GTK_LABEL(swift_calls.status), PANGO_ELLIPSIZE_END);
	insight_i18n_key(G_OBJECT(callers), "label", "Callers");
	insight_i18n_key(G_OBJECT(swift_calls.callees), "label", "Callees");
	swift_calls_status("Open Swift Call Hierarchy on a symbol", NULL);
	gtk_box_pack_start(GTK_BOX(controls), callers, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(controls), swift_calls.callees, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(controls), swift_calls.status, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(panel), controls, FALSE, FALSE, 0);

	swift_calls.store = gtk_tree_store_new(SWIFT_CALL_COLUMNS, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT, G_TYPE_INT, G_TYPE_STRING, G_TYPE_BOOLEAN);
	swift_calls.tree = GTK_TREE_VIEW(gtk_tree_view_new_with_model(GTK_TREE_MODEL(swift_calls.store)));
	g_object_unref(swift_calls.store);
	gtk_widget_set_name(GTK_WIDGET(swift_calls.tree), "insight-swift-call-hierarchy");
	static const gchar *const titles[] = {"Symbol", "File", "Line", "Call Sites"};
	for (guint i = 0; i < G_N_ELEMENTS(titles); i++)
	{
		GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
		GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(insight_tr(titles[i]),
			renderer, "text", i, NULL);
		if (i == SWIFT_CALL_NAME || i == SWIFT_CALL_FILE)
		{
			g_object_set(renderer, "ellipsize",
				i == SWIFT_CALL_FILE ? PANGO_ELLIPSIZE_START : PANGO_ELLIPSIZE_END, NULL);
			gtk_tree_view_column_set_sizing(column, GTK_TREE_VIEW_COLUMN_FIXED);
			gtk_tree_view_column_set_fixed_width(column, i == SWIFT_CALL_FILE ? 250 : 210);
			gtk_tree_view_column_set_expand(column, i == SWIFT_CALL_FILE);
			gtk_tree_view_column_set_resizable(column, TRUE);
		}
		insight_i18n_key(G_OBJECT(column), "title", titles[i]);
		gtk_tree_view_append_column(swift_calls.tree, column);
	}
	gtk_tree_view_set_tooltip_column(swift_calls.tree, SWIFT_CALL_FILE);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), GTK_WIDGET(swift_calls.tree));
	gtk_box_pack_start(GTK_BOX(panel), scroll, TRUE, TRUE, 0);
	g_signal_connect(callers, "toggled", G_CALLBACK(swift_calls_direction), NULL);
	g_signal_connect(swift_calls.callees, "toggled", G_CALLBACK(swift_calls_direction), NULL);
	g_signal_connect(swift_calls.tree, "row-expanded", G_CALLBACK(swift_calls_expand), NULL);
	g_signal_connect(swift_calls.tree, "row-activated", G_CALLBACK(swift_calls_activate), NULL);
	return panel;
}

/* EN: Request the hierarchy root at the current caret. widget and data are unused.
 * RU: Запрашивает корень иерархии в позиции курсора. widget и data не используются. */
static void swift_calls_open(GtkWidget *widget, gpointer data)
{
	(void)widget;
	(void)data;
	GeanyDocument *doc = document_get_current();
	if (!swift_start(doc, TRUE))
		return;
	swift_remember(doc);
	swift_calls_clear("Loading Swift calls…");
	swift_reveal(2);
	gint identifier = ++swift.next_request;
	if (swift_source_request("calls", doc, sci_get_current_position(doc->editor->sci), identifier, NULL))
	{
		swift_calls.prepare = identifier;
		swift_calls.roots = g_ptr_array_new_with_free_func(swift_call_free);
		swift_calls.pending = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL,
			(GDestroyNotify)gtk_tree_row_reference_free);
	}
	else
		swift_calls_status("Could not request Swift call hierarchy", NULL);
}

/* EN: Decode the seven hierarchy item fields after the message name in fields.
 * Return the owned item or NULL for invalid metadata.
 * RU: Разбирает поля элемента иерархии из fields. Возвращает элемент либо NULL
 * при неверных метаданных. */
static SwiftCall *swift_calls_decode(gchar **fields)
{
	SwiftCall *call = g_new0(SwiftCall, 1);
	call->token = g_strdup(fields[2]);
	call->name = swift_decode(fields[3]);
	call->uri = swift_decode(fields[4]);
	if (!call->name || !call->uri || !*call->token ||
		!swift_read_number(fields[5], 0, &call->line) || call->line == G_MAXINT ||
		!swift_read_number(fields[6], 0, &call->column) ||
		!swift_read_number(fields[7], 0, &call->sites))
	{
		swift_call_free(call);
		return NULL;
	}
	return call;
}

/* EN: Process fields (count columns) from the bridge for a root or expanded
 * row. Keep the expanded row stable as its children arrive asynchronously.
 * RU: Обрабатывает fields (count столбцов) для корня или раскрытой строки.
 * Сохраняет раскрытую строку при асинхронной загрузке дочерних элементов. */
static void swift_calls_receive(gchar **fields, guint count)
{
	gint identifier;
	if (!swift_calls.pending || count < 3 || !swift_read_number(fields[1], 1, &identifier))
		return;
	gboolean root = identifier == swift_calls.prepare;
	GtkTreeRowReference *row = g_hash_table_lookup(swift_calls.pending, GINT_TO_POINTER(identifier));
	if (!root && !row)
		return;
	GtkTreeIter parent, first;
	GtkTreeModel *model = GTK_TREE_MODEL(swift_calls.store);
	GtkTreePath *path = row ? gtk_tree_row_reference_get_path(row) : NULL;
	gboolean expanded = path && gtk_tree_model_get_iter(model, &parent, path);
	if (path)
		gtk_tree_path_free(path);

	if (count == 8 && g_str_equal(fields[0], "calls-node"))
	{
		SwiftCall *call = swift_calls_decode(fields);
		if (!call)
			return;
		if (root)
			g_ptr_array_add(swift_calls.roots, call);
		else
		{
			if (expanded)
				swift_calls_add(&parent, call);
			swift_call_free(call);
		}
	}
	else if (count == 4 && g_str_equal(fields[0], "calls-done"))
	{
		gchar *error = swift_decode(fields[2]);
		gboolean truncated = g_str_equal(fields[3], "1");
		if (root)
		{
			swift_calls.prepare = 0;
			swift_calls.truncated = truncated;
			swift_calls_status(error && *error ? "{value}" : swift_calls.roots->len ?
				"Expand a symbol to follow its calls" : "No Swift call hierarchy available",
				error && *error ? error : NULL);
			swift_calls_show();
		}
		else
		{
			if (expanded && gtk_tree_model_iter_children(model, &first, &parent))
			{
				gint children = gtk_tree_model_iter_n_children(model, &parent);
				if (truncated || swift_calls.rows >= SWIFT_CALL_TREE_LIMIT)
					swift_calls_placeholder(&parent, "More calls omitted", FALSE);
				else if (children == 1)
					swift_calls_placeholder(&parent, "No calls found", FALSE);
				gtk_tree_store_remove(swift_calls.store, &first);
				if (error && *error)
					swift_calls_status("{value}", error);
			}
			g_hash_table_remove(swift_calls.pending, GINT_TO_POINTER(identifier));
		}
		g_free(error);
	}
}
