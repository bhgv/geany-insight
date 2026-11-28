/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Initialize semantic Clang or explicitly lexical HDL call roots while sharing branch UI, history and graph navigation.
 * RU: Инициализирует семантические корни Clang либо явно лексические корни HDL с общим интерфейсом веток, истории и графа. */

/* EN: Initialize box from calls/identity/label/source in incoming direction; hdl selects lexical row kinds and status labels.
 * RU: Инициализирует box по calls/identity/label/source в направлении incoming; hdl выбирает лексические виды строк и подписи. */
static void call_tree_query(GtkWidget *box, InsightIndex *calls, const gchar *identity,
    const gchar *label, gboolean incoming, const gchar *source, gboolean hdl)
{
    RelationTree *tree = g_object_get_data(G_OBJECT(box), "insight-relation-tree");
    if (!tree || !calls || !label)
        return;
    g_object_set_data_full(G_OBJECT(box), "insight-call-root-usr", g_strdup(identity), g_free);
    g_object_set_data_full(G_OBJECT(box), "insight-call-root-source", g_strdup(source), g_free);
    g_cancellable_cancel(tree->cancel);
    g_clear_object(&tree->cancel);
    tree->cancel = g_cancellable_new();
    tree->generation++;
    tree->setting = TRUE;
    gtk_tree_store_clear(tree->store);
    tree->nodes = 0;
    insight_index_free(tree->index);
    tree->index = insight_index_ref(calls);
    insight_index_free(tree->calls);
    tree->calls = insight_index_ref(calls);
    tree->incoming = incoming;
    tree->hdl = hdl;
    g_free(tree->root);
    tree->root = g_strdup(identity ? identity : label);
    g_free(tree->source);
    tree->source = g_strdup(source);
    tree->filetype = NULL;
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    const gchar *kind = hdl ? "@hdlfunc" : "@clangdef";
    if (identity && (!hdl || insight_index_query(calls, identity, TRUE, NULL, kind, NULL, 0, NULL, 0)))
    {
        gchar *key = g_strdup_printf("%s:%d:%s:%s", hdl ? "hdl" : "clang", incoming, identity, source ? source : "");
        GtkTreeIter root;
        gtk_tree_store_append(tree->store, &root, NULL);
        gtk_tree_store_set(tree->store, &root, NAME, label, OWNER, identity,
            TARGETFILE, source, KEY, key, STATE, UNLOADED, -1);
        g_free(key);
        notice(tree, &root, "Expand to load relations…");
        tree->nodes++;
    }
    else if (!identity)
    {
        gchar *wanted = canonical(label);
        for (gsize n = 0; n < insight_index_count(calls) && tree->nodes < BRANCH_LIMIT; n++)
        {
            const InsightSymbol *d = insight_index_at(calls, n);
            if (strcmp(d->kind, kind) || (!hdl && !strchr(d->type, '(')))
                continue;
            gchar *qualified = *d->scope ? g_strdup_printf("%s.%s", d->scope, d->signature) : g_strdup(d->signature);
            gchar *normalized = canonical(qualified);
            gboolean match = !strcmp(d->signature, label) || (hdl && !strcmp(normalized, wanted));
            g_free(normalized);
            g_free(qualified);
            if (!match)
                continue;
            gchar *id = g_strdup_printf("%s:%s", d->name, !hdl && !strcmp(d->scope, "internal") ? d->path : "");
            if (g_hash_table_contains(seen, id))
            {
                g_free(id);
                continue;
            }
            g_hash_table_add(seen, id);
            gchar *caption = hdl ? g_strdup_printf("%s%s%s%s — %s:%lu", d->scope,
                *d->scope ? "::" : "", d->signature, d->type, d->path, d->line) :
                g_strdup_printf("%s%s — %s:%lu", label, d->type, d->path, d->line);
            gchar *key = g_strdup_printf("%s:%d:%s", hdl ? "hdl" : "clang", incoming, id);
            GtkTreeIter root;
            gtk_tree_store_append(tree->store, &root, NULL);
            gtk_tree_store_set(tree->store, &root, NAME, caption, OWNER, d->name, TARGETFILE, d->path,
                SNIPPET, caption, KEY, key, STATE, UNLOADED, -1);
            notice(tree, &root, "Expand to load relations…");
            tree->nodes++;
            g_free(caption);
            g_free(key);
        }
        g_free(wanted);
    }
    g_hash_table_unref(seen);
    tree->setting = FALSE;
    if (tree->nodes)
    {
        GtkTreePath *path = gtk_tree_path_new_first();
        gtk_tree_view_expand_row(tree->view, path, FALSE);
        gtk_tree_path_free(path);
    }
    else
        notice(tree, NULL, "No indexed relations");
    gtk_widget_set_sensitive(GTK_WIDGET(tree->view), TRUE);
    status(tree, hdl ? "HDL lexical snapshot; double-click opens the call site" :
        identity ? "Clang call snapshot; double-click opens the call site" : "Choose a function overload in the Clang tree");
}

/* EN: Show immutable compiler calls in box for exact usr or label candidates; incoming/source control direction/internal linkage.
 * RU: Показывает неизменяемые compiler calls в box по точному usr либо кандидатам label; incoming/source задают направление/internal linkage. */
void insight_relation_tree_calls(GtkWidget *box, InsightIndex *calls, const gchar *usr,
    const gchar *label, gboolean incoming, const gchar *source)
{
    call_tree_query(box, calls, usr, label, incoming, source, FALSE);
}

/* EN: Show immutable lexical HDL calls in box for identity or label candidates; incoming/source select direction/root file.
 * RU: Показывает неизменяемые лексические HDL calls в box по identity либо кандидатам label; incoming/source выбирают направление/файл корня. */
void insight_relation_tree_hdl_calls(GtkWidget *box, InsightIndex *calls, const gchar *identity,
    const gchar *label, gboolean incoming, const gchar *source)
{
    call_tree_query(box, calls, identity, label, incoming, source, TRUE);
}
