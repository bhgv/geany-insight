/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Build complete C3 orders and per-name binding chains, keeping dynamic/unknown callable provenance explicitly uncertain.
 * RU: Строит полные порядки C3 и цепочки привязок каждого имени, явно сохраняя неопределённость динамического происхождения вызываемых объектов. */

/* EN: Copy member's declaring location/state into a report row, retaining class-body rebinding and descriptor information.
 * RU: Копирует позицию объявления member и state в строку отчёта, сохраняя перепривязки тела класса и сведения о дескрипторах. */
static InsightClassRow *py_member_row(PyWork *work, PyClass *klass, PyMember *member, const gchar *state)
{
    const InsightSymbol *tag = member->symbol;
    InsightClassRow *row = insight_class_row_new(tag->name, klass->qualified, tag->signature, state);
    insight_class_report_locate(work->report, row, tag->path, klass->source->text, member->begin, member->end, tag->line);
    row->detail = g_strdup(member->descriptor ? "Descriptor source; getter/setter execution is not inferred" :
        member->decorated ? "Decorator can replace the callable at runtime" :
        !member->method ? "Class namespace binding; the underlying callable is not inferred" : "Static declaration source");
    return row;
}

/* EN: Add methods and every relevant shadowing binding from ordered class identities; known states require complete MRO and class bodies.
 * RU: Добавляет методы и все значимые затеняющие привязки из упорядоченных классов; точные состояния требуют полного MRO и тел классов. */
static void py_method_rows(PyWork *work, PyClass *selected, const unsigned *order, gsize total, gboolean complete)
{
    GHashTable *names = g_hash_table_new(g_str_hash, g_str_equal);
    GHashTable *first = g_hash_table_new(g_str_hash, g_str_equal);
    for (guint n = 0; n < work->classes->len; n++)
    {
        PyClass *klass = g_ptr_array_index(work->classes, n);
        for (guint m = 0; klass->reachable && m < klass->members->len; m++)
        {
            PyMember *member = g_ptr_array_index(klass->members, m);
            if (member->method)
                g_hash_table_add(names, (gpointer)member->symbol->name);
        }
    }
    gboolean uncertain = !complete;
    for (gsize n = 0; n < total; n++)
    {
        if (!order[n])
            continue;
        PyClass *klass = g_ptr_array_index(work->classes, order[n] - 1);
        uncertain |= klass->bindings_unknown;
        work->report->partial |= klass->bindings_unknown;
        for (guint m = 0; m < klass->members->len; m++)
        {
            PyMember *member = g_ptr_array_index(klass->members, m);
            const gchar *name = member->symbol->name;
            if (!member->method && !g_hash_table_contains(names, name))
                continue;
            if (work->report->methods->len >= 4096)
            {
                work->report->partial = TRUE;
                break;
            }
            gboolean current = g_hash_table_lookup(klass->bindings, name) == member;
            gboolean earlier = g_hash_table_contains(first, name);
            const gchar *state = !current ? "Replaced in class body" : uncertain ? "Uncertain lookup" :
                earlier ? "Shadowed by earlier MRO binding" : !member->method ? "Class binding (callable unknown)" :
                member->decorated ? "Decorated binding (callable unknown)" : member->descriptor ? "Descriptor binding" :
                klass == selected ? "Own method" : "Inherited method";
            work->report->partial |= member->decorated;
            g_ptr_array_add(work->report->methods, py_member_row(work, klass, member, state));
            if (current)
            {
                if (work->report->chains->len < 4096)
                {
                    InsightClassRow *chain = py_member_row(work, klass, member,
                        !complete ? "MRO unavailable" : uncertain ? "Uncertain lookup" : earlier ? "Later MRO binding" : "First MRO binding");
                    g_free(chain->signature);
                    chain->signature = g_strdup_printf("MRO #%" G_GSIZE_FORMAT " %s", n + 1, member->symbol->signature);
                    g_ptr_array_add(work->report->chains, chain);
                }
                else
                    work->report->partial = TRUE;
                g_hash_table_add(first, (gpointer)name);
            }
        }
    }
    g_hash_table_unref(names);
    g_hash_table_unref(first);
}

/* EN: Compute root's complete static C3 from reachable declarations; missing/dynamic/cyclic bases retain declarations but never publish a false order.
 * RU: Вычисляет полный статический C3 класса root; внешние/динамические/циклические базы сохраняют объявления, но не публикуют неверный порядок. */
static gboolean py_report(PyWork *work, PyClass *root, GError **error)
{
    py_members(work);
    guint count = work->classes->len + 1;
    InsightMroNode *nodes = g_new0(InsightMroNode, count);
    guint *storage = g_new0(guint, count * 64);
    gboolean known = TRUE;
    for (guint n = 0; n < work->classes->len; n++)
    {
        PyClass *klass = g_ptr_array_index(work->classes, n);
        if (!klass->reachable)
            continue;
        known &= !klass->mro_unknown;
        nodes[klass->id].bases = storage + klass->id * 64;
        for (guint b = 0; b < klass->bases->len; b++)
        {
            PyBase *base = g_ptr_array_index(klass->bases, b);
            if (!base->object && (!base->target || !base->target->reachable))
                known = FALSE;
            else
                storage[klass->id * 64 + nodes[klass->id].count++] = base->object ? 0 : base->target->id;
        }
    }
    unsigned order[512];
    size_t total = 0;
    InsightMroStatus status = known ? insight_class_mro(nodes, count, root->id, order, 512, &total) : INSIGHT_MRO_INVALID;
    g_free(nodes);
    g_free(storage);
    if (status == INSIGHT_MRO_OK)
        for (gsize n = 0; n < total; n++)
        {
            PyClass *klass = order[n] ? g_ptr_array_index(work->classes, order[n] - 1) : NULL;
            gchar *position = g_strdup_printf("%" G_GSIZE_FORMAT, n + 1);
            InsightClassRow *row = insight_class_row_new(klass ? klass->qualified : "object", "", position, "MRO entry");
            g_free(position);
            if (klass)
                insight_class_report_locate(work->report, row, klass->source->path, klass->source->text,
                    klass->token, klass->token + strlen(klass->symbol->name), klass->symbol->line);
            g_ptr_array_add(work->report->order, row);
        }
    else
    {
        work->report->partial = TRUE;
        total = 0;
        order[total++] = root->id;
        for (guint n = 0; n < work->classes->len; n++)
        {
            PyClass *klass = g_ptr_array_index(work->classes, n);
            if (klass != root && klass->reachable)
                order[total++] = klass->id;
        }
    }
    py_method_rows(work, root, order, total, status == INSIGHT_MRO_OK);
    work->report->notice = g_strdup(status == INSIGHT_MRO_OK ?
        "Static Python C3/MRO from captured declarations; project modules are not executed. Built-in methods and runtime modifications are not expanded." :
        status == INSIGHT_MRO_INCONSISTENT ? "Inconsistent Python C3 precedence; no valid MRO is shown." :
        status == INSIGHT_MRO_CYCLE ? "Cyclic Python ancestry; no valid MRO is shown." :
        status == INSIGHT_MRO_DUPLICATE ? "Duplicate Python base identity; no valid MRO is shown." :
        "Python MRO unavailable: unresolved, dynamic, decorated or excessive class ancestry. Only declaration candidates are shown.");
    if (work->cancel && g_cancellable_set_error_if_cancelled(work->cancel, error))
        return FALSE;
    return TRUE;
}
