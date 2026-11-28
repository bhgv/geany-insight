/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Capture immutable graph cards for drawing/copy/printing, distinguishing lexical HDL links from semantic edges.
 * RU: Снимает неизменяемые карточки для рисования/копирования/печати, отличая лексические HDL-связи от семантических рёбер. */
typedef struct {
    InsightGraphRect rect, parent, toggle;
    gchar *title, *detail;
    gboolean selected, connected, branch, expanded, lexical;
} GraphCard;
typedef struct {
    GPtrArray *cards;
    PangoContext *font;
    gboolean vertical, hierarchical;
} GraphSnapshot;

/* EN: Release captured card data and owned strings.
 * RU: Освобождает захваченную карточку data и собственные строки. */
static void card_free(gpointer data)
{
    GraphCard *card = data;
    g_free(card->title);
    g_free(card->detail);
    g_free(card);
}

/* EN: Release owned snapshot s, all cards and its independent font context.
 * RU: Освобождает собственный снимок s, карточки и независимый контекст шрифта. */
static void snapshot_free(GraphSnapshot *s)
{
    g_ptr_array_unref(s->cards);
    g_object_unref(s->font);
    g_free(s);
}

/* EN: Capture graph g without GTK references in cards; stable row keys/kinds mark lexical and ambiguous HDL edges.
 * RU: Снимает граф g без GTK-ссылок в карточках; устойчивые ключи/виды строк отмечают лексические и неоднозначные HDL-рёбра. */
static GraphSnapshot *snapshot_new(RelationGraph *g)
{
    GraphSnapshot *s = g_new0(GraphSnapshot, 1);
    s->cards = g_ptr_array_new_with_free_func(card_free);
    s->vertical = g->vertical;
    s->hierarchical = g->hierarchical;
    PangoContext *font = gtk_widget_get_pango_context(g->canvas);
    s->font = pango_font_map_create_context(pango_context_get_font_map(font));
    pango_context_set_font_description(s->font, pango_context_get_font_description(font));
    pango_context_set_language(s->font, pango_context_get_language(font));
    pango_context_set_base_dir(s->font, pango_context_get_base_dir(font));
    pango_context_set_base_gravity(s->font, pango_context_get_base_gravity(font));
    pango_context_set_gravity_hint(s->font, pango_context_get_gravity_hint(font));
    pango_context_set_matrix(s->font, pango_context_get_matrix(font));
    pango_cairo_context_set_resolution(s->font, pango_cairo_context_get_resolution(font));
    pango_cairo_context_set_font_options(s->font, pango_cairo_context_get_font_options(font));
    GtkTreeModel *model = NULL;
    GtkTreeIter selected;
    GtkTreePath *selected_path = NULL;
    if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(g->tree), &model, &selected))
        selected_path = gtk_tree_model_get_path(model, &selected);
    gint count = count_nodes(g);
    InsightGraphRect root = insight_graph_rect(-1, g->vertical);
    for (gint n = 0; n < count; n++)
    {
        GtkTreePath *path = node_path(g, n);
        GtkTreeIter iter;
        if (!gtk_tree_model_get_iter(g->model, &iter, path))
        {
            gtk_tree_path_free(path);
            continue;
        }
        GraphCard *card = g_new0(GraphCard, 1);
        card->rect = node_rect(g, n);
        card->parent = root;
        card->connected = TRUE;
        if (g->hierarchical)
        {
            GtkTreePath *ancestor = gtk_tree_path_copy(path);
            gtk_tree_path_up(ancestor);
            gint row = path_row(g, ancestor);
            if (row >= 0)
                card->parent = node_rect(g, row);
            gtk_tree_path_free(ancestor);
        }
        gchar *file = NULL, *key = NULL, *kind = NULL;
        gulong line = 0;
        gtk_tree_model_get(g->model, &iter, g->name, &card->title, g->file, &file, g->line, &line, -1);
        if (g->hierarchical && gtk_tree_model_get_n_columns(g->model) > 14 &&
            gtk_tree_model_get_column_type(g->model, 12) == G_TYPE_STRING &&
            gtk_tree_model_get_column_type(g->model, 14) == G_TYPE_STRING)
            gtk_tree_model_get(g->model, &iter, 12, &key, 14, &kind, -1);
        card->lexical = key && g_str_has_prefix(key, "hdl:");
        gboolean uncertain = kind && (!strcmp(kind, "@hdlampiguous") || !strcmp(kind, "@hdlunknown"));
        gchar *base = file ? g_path_get_basename(file) : g_strdup("untitled");
        card->detail = g_strdup_printf("%s%s:%lu", card->lexical ? (uncertain ? "? " : "≈ ") : "", base, line);
        g_free(base);
        g_free(file);
        g_free(key);
        g_free(kind);
        card->selected = selected_path && !gtk_tree_path_compare(path, selected_path);
        card->branch = branch_node(g, path);
        card->expanded = card->branch && gtk_tree_view_row_expanded(g->tree, path);
        card->toggle = toggle_rect(g, card->rect);
        g_ptr_array_add(s->cards, card);
        gtk_tree_path_free(path);
    }
    GraphCard *card = g_new0(GraphCard, 1);
    card->rect = root;
    card->title = g_strdup(gtk_entry_get_text(g->query));
    card->detail = g_strdup(count ? "Relation query" : "No visible results");
    GtkTreePath *path = gtk_tree_path_new_from_indices(0, -1);
    card->branch = branch_node(g, path);
    card->expanded = card->branch && gtk_tree_view_row_expanded(g->tree, path);
    card->toggle = toggle_rect(g, root);
    gtk_tree_path_free(path);
    g_ptr_array_add(s->cards, card);
    if (selected_path)
        gtk_tree_path_free(selected_path);
    return s;
}

/* EN: Draw text through context onto cr at x/y within width using one ellipsized line.
 * RU: Рисует text через context на cr в x/y внутри width одной строкой с многоточием. */
static void text_at(PangoContext *context, cairo_t *cr, const gchar *text, double x, double y, int width)
{
    PangoLayout *layout = pango_layout_new(context);
    pango_layout_set_text(layout, text ? text : "", -1);
    pango_layout_set_width(layout, width * PANGO_SCALE);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_single_paragraph_mode(layout, TRUE);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

/* EN: Draw captured card c from snapshot s to cr, including selection and branch toggle without GTK access.
 * RU: Рисует захваченную карточку c снимка s на cr с выделением и переключателем ветки без обращения к GTK. */
static void card(GraphSnapshot *s, cairo_t *cr, GraphCard *c)
{
    InsightGraphRect r = c->rect;
    cairo_set_source_rgba(cr, 0.18, 0.18, 0.18, 0.6);
    cairo_rectangle(cr, r.x + 3, r.y + 3, r.width, r.height);
    cairo_fill(cr);
    if (c->selected)
        cairo_set_source_rgb(cr, 0.19, 0.42, 0.77);
    else
        cairo_set_source_rgb(cr, 1, 0.995, 0.93);
    cairo_rectangle(cr, r.x, r.y, r.width, r.height);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.36, 0.36, 0.34);
    cairo_set_line_width(cr, c->selected ? 2 : 1);
    cairo_rectangle(cr, r.x + 0.5, r.y + 0.5, r.width - 1, r.height - 1);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.05, 0.64, 0.66);
    cairo_rectangle(cr, r.x + 6, r.y + 6, 14, 14);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.02, 0.36, 0.46);
    cairo_rectangle(cr, r.x + 6.5, r.y + 6.5, 13, 13);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.94, 1, 1);
    cairo_move_to(cr, r.x + 10, r.y + 10);
    cairo_line_to(cr, r.x + 16, r.y + 10);
    cairo_line_to(cr, r.x + 11, r.y + 16);
    cairo_line_to(cr, r.x + 16, r.y + 16);
    cairo_set_line_width(cr, 1.4);
    cairo_stroke(cr);
    if (c->selected)
        cairo_set_source_rgb(cr, 1, 1, 1);
    else
        cairo_set_source_rgb(cr, 0.10, 0.13, 0.16);
    text_at(s->font, cr, c->title, r.x + 25, r.y + 4, s->hierarchical ? 148 : 164);
    text_at(s->font, cr, c->detail, r.x + 8, r.y + 25, s->hierarchical ? 168 : 184);
    if (c->branch)
    {
        r = c->toggle;
        cairo_set_source_rgb(cr, 0.19, 0.5, 0.82);
        cairo_set_line_width(cr, 1);
        cairo_rectangle(cr, r.x + 0.5, r.y + 0.5, r.width - 1, r.height - 1);
        cairo_stroke(cr);
        cairo_move_to(cr, r.x + 3, r.y + 6);
        cairo_line_to(cr, r.x + 9, r.y + 6);
        if (!c->expanded)
        {
            cairo_move_to(cr, r.x + 6, r.y + 3);
            cairo_line_to(cr, r.x + 6, r.y + 9);
        }
        cairo_stroke(cr);
    }
}

/* EN: Draw immutable snapshot s to cr; lexical HDL connectors are dashed and Cairo line state is restored per connector.
 * RU: Рисует неизменяемый снимок s в cr; лексические HDL-связи пунктирные, состояние линий Cairo восстанавливается для каждого ребра. */
static void snapshot_draw(GraphSnapshot *s, cairo_t *cr)
{
    for (guint n = 0; n < s->cards->len; n++)
    {
        GraphCard *c = g_ptr_array_index(s->cards, n);
        InsightGraphRect r = c->rect, parent = c->parent;
        if (c->connected)
        {
            cairo_set_source_rgb(cr, 0.83, 0.31, 0.33);
            cairo_set_line_width(cr, 1);
            double dash[] = {5, 3};
            cairo_set_dash(cr, c->lexical ? dash : NULL, c->lexical ? 2 : 0, 0);
            if (s->vertical)
            {
                double middle = (parent.y + parent.height + r.y) / 2;
                cairo_move_to(cr, parent.x + 100, parent.y + 48);
                cairo_line_to(cr, parent.x + 100, middle);
                cairo_line_to(cr, r.x + 100, middle);
                cairo_line_to(cr, r.x + 100, r.y);
            }
            else
            {
                double middle = (parent.x + parent.width + r.x) / 2;
                cairo_move_to(cr, parent.x + 200, parent.y + 24);
                cairo_line_to(cr, middle, parent.y + 24);
                cairo_line_to(cr, middle, r.y + 24);
                cairo_line_to(cr, r.x, r.y + 24);
            }
            cairo_stroke(cr);
            cairo_set_dash(cr, NULL, 0, 0);
        }
        card(s, cr, c);
    }
}
