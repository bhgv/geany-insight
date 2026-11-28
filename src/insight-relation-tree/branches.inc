/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Load and publish bounded relation branches from immutable class, Clang or lexical HDL snapshots.
 * RU: Загружает и публикует ограниченные ветки из неизменяемых снимков классов, Clang или лексического HDL. */

/* EN: Collect Clang sites for job until cancel; preserve static/internal identity and complete-file coverage checks.
 * RU: Собирает места Clang для job до cancel; сохраняет проверки статической/internal идентичности и полного покрытия файла. */
static void clang_branch(BranchJob *job, GCancellable *cancel)
{
    job->total = 0;
    for (gsize i = 0; i < insight_index_count(job->calls) && !g_cancellable_is_cancelled(cancel); i++)
    {
        const InsightSymbol *row = insight_index_at(job->calls, i);
        if (strcmp(row->kind, "@clangcall") && strcmp(row->kind, "@clangvirtual"))
            continue;
        if (strcmp(job->incoming ? row->scope : row->type, job->owner))
            continue;
        const InsightSymbol *definition = NULL;
        gsize definitions = insight_index_query(job->calls, job->owner, TRUE, NULL, "@clangdef", NULL, 0, &definition, 1);
        if (definitions && !strcmp(definition->scope, "internal"))
        {
            const gchar *expected = job->target_file && *job->target_file ? job->target_file : definitions == 1 ? definition->path : NULL;
            if (!expected || strcmp(job->incoming ? row->inheritance : row->path, expected))
                continue;
        }
        const InsightSymbol *coverage = NULL;
        if (insight_index_query(job->calls, "@clangfile", TRUE, NULL, "@clangfile", row->path, 0, &coverage, 1) != 1 ||
            strcmp(coverage->type, "complete"))
            continue;
        if (job->total < BRANCH_LIMIT)
            job->found[job->total] = row;
        job->total++;
    }
}

/* EN: Query immutable job data and complete task; source is unused, cancel interrupts branch loading without touching GTK.
 * RU: Запрашивает неизменяемые данные job и завершает task; source не используется, cancel прерывает загрузку без обращения к GTK. */
static void branch_run(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    (void)source;
    BranchJob *job = data;
    job->total = SIZE_MAX;
    if (job->calls && job->hdl)
    {
        gsize total = 0;
        job->hdl_rows = insight_hdl_calls_branch(job->calls, job->owner, job->incoming, BRANCH_LIMIT, &total, cancel, NULL);
        if (job->hdl_rows)
        {
            job->total = total;
            for (guint n = 0; n < job->hdl_rows->len; n++)
                job->found[n] = g_ptr_array_index(job->hdl_rows, n);
        }
    }
    else if (job->calls)
        clang_branch(job, cancel);
    else if (!g_cancellable_is_cancelled(cancel))
        job->total = insight_relation_query_transitive(job->index, job->owner, job->mode,
            job->mode == INSIGHT_RELATION_MEMBERS ? 0 : 1, eligible, job->language, 0,
            job->found, G_N_ELEMENTS(job->found), &job->limited, &job->ambiguous);
    g_task_return_boolean(task, !g_cancellable_is_cancelled(cancel));
}

/* EN: Append symbol below parent for job/tree at depth using parent_key; exact positions/digests guard navigation and owners guard cycles.
 * RU: Добавляет symbol под parent для job/tree на depth с parent_key; точные позиции/дайджесты защищают переходы, владельцы — от циклов. */
static void branch_append(RelationTree *tree, BranchJob *job, const InsightSymbol *symbol,
    GtkTreeIter *parent, guint depth, const gchar *parent_key)
{
    gchar *owner = job->calls ? g_strdup(job->incoming ? symbol->type : symbol->scope) : symbol_owner(symbol);
    gchar *key = job->hdl ? g_strdup_printf("%s/%" G_GSIZE_FORMAT ":%s:%s", parent_key, strlen(owner), owner, symbol->signature) :
        g_strdup_printf("%s/%" G_GSIZE_FORMAT ":%s", parent_key, strlen(owner), owner);
    gboolean repeated = *owner && cycle(tree, parent, owner);
    guint type = insight_symbol_kind_type(symbol->path, symbol->kind, NULL);
    gboolean branch = job->calls ? !job->hdl || *owner :
        (type & (tm_tag_class_t | tm_tag_struct_t | tm_tag_interface_t | tm_tag_union_t |
            tm_tag_enum_t | tm_tag_namespace_t | tm_tag_typedef_t)) != 0;
    const gchar *name = symbol->name, *digest = "";
    const InsightSymbol *coverage = NULL, *definition = NULL;
    gulong begin = 0, end = 0, column = 0;
    if (job->calls)
    {
        const gchar *kind = job->hdl ? "@hdlfunc" : "@clangdef";
        if (insight_index_query(job->calls, owner, TRUE, NULL, kind, NULL, 0, &definition, 1) && job->incoming)
            name = definition->signature;
        else if (job->hdl && job->incoming && !*owner)
            name = insight_tr("Caller body unknown");
        if (insight_index_query(job->calls, job->hdl ? "@file" : "@clangfile", TRUE, NULL,
            job->hdl ? "@file" : "@clangfile", symbol->path, 0, &coverage, 1))
            digest = coverage->inheritance;
        gchar **positions = g_strsplit(symbol->signature, ":", 3);
        if (g_strv_length(positions) == 3)
        {
            begin = g_ascii_strtoull(positions[0], NULL, 10);
            end = g_ascii_strtoull(positions[1], NULL, 10);
            column = g_ascii_strtoull(positions[2], NULL, 10);
        }
        g_strfreev(positions);
    }
    gchar *detail = job->calls && definition ? g_strconcat(name, definition->type, NULL) : g_strdup(name);
    const gchar *label = symbol->kind;
    if (job->hdl)
        label = !strcmp(symbol->kind, "@hdlampiguous") ? "HDL ambiguous name" :
            !strcmp(symbol->kind, "@hdlunknown") ? "HDL unresolved call" : "HDL lexical candidate";
    else if (job->calls)
        label = !strcmp(symbol->kind, "@clangvirtual") ? "Virtual call: static target" : "Clang call site";
    gchar *description = g_strdup_printf("%s • %s%s%s", insight_tr(label), job->calls ? detail : symbol->scope,
        repeated ? " • " : "", repeated ? insight_tr("Cycle: branch stopped") : "");
    GtkTreeIter child;
    gtk_tree_store_append(tree->store, &child, parent);
    gtk_tree_store_set(tree->store, &child, DISPLAY, symbol->path, PATH, symbol->path, LINE, symbol->line,
        NAME, name, START, begin, END, end, COLUMN, column, DIGEST, digest, SNIPPET, description,
        OWNER, owner, TARGETFILE, job->calls ? (job->incoming ? symbol->path : symbol->inheritance) : "",
        KEY, key, KIND, symbol->kind, STATE, repeated ? CYCLE : branch ? UNLOADED : LOADED, -1);
    tree->nodes++;
    if (branch && !repeated)
    {
        if (depth >= DEPTH_LIMIT)
        {
            gtk_tree_store_set(tree->store, &child, STATE, LOADED, -1);
            notice(tree, &child, "Relation tree depth limit reached");
        }
        else
            notice(tree, &child, "Expand to load relations…");
    }
    g_free(description);
    g_free(detail);
    g_free(key);
    g_free(owner);
}

/* EN: Publish current result on the main thread; source/data are unused, stale generations and removed branch rows are ignored.
 * RU: Публикует актуальный result в главном потоке; source/data не используются, старые поколения и удалённые ветки игнорируются. */
static void branch_done(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    (void)data;
    GTask *task = G_TASK(result);
    BranchJob *job = g_task_get_task_data(task);
    gboolean ok = g_task_propagate_boolean(task, NULL);
    GtkWidget *box = g_weak_ref_get(&job->box);
    if (!box)
        return;
    RelationTree *tree = g_object_get_data(G_OBJECT(box), "insight-relation-tree");
    GtkTreePath *path = gtk_tree_row_reference_get_path(job->row);
    GtkTreeIter parent;
    if (!tree || !ok || tree->generation != job->generation || !path ||
        !gtk_tree_model_get_iter(GTK_TREE_MODEL(tree->store), &parent, path))
    {
        if (path)
            gtk_tree_path_free(path);
        g_object_unref(box);
        return;
    }
    GtkTreePath *shown = gtk_tree_model_filter_convert_child_path_to_path(tree->filter, path);
    gboolean was_expanded = shown && gtk_tree_view_row_expanded(tree->view, shown);
    if (shown)
        gtk_tree_path_free(shown);
    guint depth = gtk_tree_path_get_depth(path);
    gtk_tree_path_free(path);
    tree->setting = TRUE;
    clear_children(tree, &parent);
    gtk_tree_store_set(tree->store, &parent, STATE, LOADED, -1);
    if (job->total == SIZE_MAX)
        notice(tree, &parent, "Relation query could not be computed");
    else
    {
        gchar *parent_key = NULL;
        gtk_tree_model_get(GTK_TREE_MODEL(tree->store), &parent, KEY, &parent_key, -1);
        for (size_t n = 0; n < MIN(job->total, G_N_ELEMENTS(job->found)) && tree->nodes < TREE_LIMIT; n++)
            branch_append(tree, job, job->found[n], &parent, depth, parent_key);
        g_free(parent_key);
        if (job->total > BRANCH_LIMIT)
            notice(tree, &parent, "Branch result limit reached (200)");
        if (tree->nodes >= TREE_LIMIT)
            notice(tree, &parent, "Relation tree node limit reached");
        if (job->ambiguous)
            notice(tree, &parent, "Ambiguous class names omitted");
        if (!job->total)
            notice(tree, &parent, "No indexed relations");
    }
    tree->setting = FALSE;
    if (was_expanded)
        restore_branch(tree, &parent);
    status(tree, job->hdl ? "HDL lexical snapshot; double-click opens the call site" :
        job->calls ? "Clang call snapshot; double-click opens the call site" :
        job->ambiguous ? "Ambiguous class names omitted" : NULL);
    GtkTreeIter child;
    for (gboolean valid = gtk_tree_model_iter_children(GTK_TREE_MODEL(tree->store), &child, &parent);
        valid; valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(tree->store), &child))
        restore_branch(tree, &child);
    g_object_unref(box);
}
