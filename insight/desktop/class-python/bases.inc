/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Resolve explicit Python import/local base bindings by identity and preserve incomplete/cyclic ancestry as visible leaves.
 * RU: Разрешает явные импортированные/локальные базы Python по идентичности и сохраняет неполных/циклических предков видимыми листьями. */

/* EN: Return the graph class corresponding to the exact indexed declaration symbol, or NULL for nonclass/out-of-scope bindings.
 * RU: Возвращает класс графа для точного индексированного объявления symbol либо NULL для иной/внешней привязки. */
static PyClass *py_symbol_class(PyWork *work, const InsightSymbol *symbol)
{
    for (guint n = 0; n < work->classes->len; n++)
    {
        PyClass *klass = g_ptr_array_index(work->classes, n);
        if (klass->symbol == symbol)
            return klass;
    }
    return NULL;
}

/* EN: Find the latest preceding literal binding of base in klass's lexical scope chain; a nonclass/rebound name deliberately blocks fallback.
 * RU: Находит последнюю предшествующую буквальную привязку base в лексических областях klass; неклассовое/перепривязанное имя запрещает fallback. */
static PyClass *py_local_base(PyWork *work, PyClass *klass, const gchar *base, gboolean *bound)
{
    gchar *scope = g_strdup(klass->scope);
    PyClass *result = NULL;
    *bound = FALSE;
    for (;;)
    {
        gchar *full = *scope ? g_strconcat(scope, ".", base, NULL) : g_strdup(base);
        const InsightSymbol *latest = NULL;
        gboolean ambiguous = FALSE;
        for (gsize n = 0; n < insight_index_count(work->index); n++)
        {
            const InsightSymbol *tag = insight_index_at(work->index, n);
            if (strcmp(tag->path, klass->symbol->path) || tag->line >= klass->symbol->line)
                continue;
            gchar *owner = py_scope(tag->scope);
            gchar *name = *owner ? g_strconcat(owner, ".", tag->name, NULL) : g_strdup(tag->name);
            if (!strcmp(name, full))
            {
                if (!latest || tag->line > latest->line)
                {
                    latest = tag;
                    ambiguous = FALSE;
                }
                else if (tag->line == latest->line && tag != latest)
                    ambiguous = TRUE;
            }
            g_free(owner);
            g_free(name);
        }
        g_free(full);
        if (latest)
        {
            *bound = TRUE;
            result = ambiguous ? NULL : py_symbol_class(work, latest);
            break;
        }
        gchar *dot = strrchr(scope, '.');
        if (dot)
            *dot = 0;
        else if (*scope)
            *scope = 0;
        else
            break;
    }
    g_free(scope);
    return result;
}

/* EN: Bind every written base in work through explicit import resolution first, then preceding local declarations; never select a same-name foreign class.
 * RU: Привязывает все написанные базы work сначала по явному импорту, затем по локальным объявлениям; чужой одноимённый класс не угадывается. */
static void py_resolve_all(PyWork *work)
{
    for (guint n = 0; n < work->classes->len; n++)
    {
        PyClass *klass = g_ptr_array_index(work->classes, n);
        PySource *source = klass->source;
        if (!source->native.python)
            source->native.python = insight_native_python_bindings_new(work->index, source->path, &source->native);
        for (guint b = 0; b < klass->bases->len; b++)
        {
            PyBase *base = g_ptr_array_index(klass->bases, b);
            if (base->object)
                continue;
            const gchar *tail = strrchr(base->name, '.');
            tail = tail ? tail + 1 : base->name;
            gsize position = base->end - strlen(tail);
            const InsightSymbol *found[2] = {NULL, NULL};
            gboolean imported = FALSE;
            gsize count = insight_native_python_import_query(work->index, source->path, klass->symbol->scope,
                &source->native, position, tail, NULL, NULL, found, 2, &imported);
            if (imported)
                base->target = count == 1 ? py_symbol_class(work, found[0]) : NULL;
            else
            {
                gboolean bound = FALSE;
                base->target = py_local_base(work, klass, base->name, &bound);
                base->object = !bound && !strcmp(base->name, "object");
            }
        }
    }
}

/* EN: Append klass below parent, using path to stop cycles and depth/node limits; report marks omitted/unresolved ancestry explicitly.
 * RU: Добавляет klass под parent, используя path для остановки циклов и пределов глубины/узлов; отчёт явно отмечает неполных предков. */
static void py_tree(PyWork *work, PyClass *klass, gint parent, GHashTable *path, guint depth)
{
    if (depth > 32 || work->report->bases->len >= 2000 ||
        (work->cancel && g_cancellable_is_cancelled(work->cancel)))
    {
        work->report->partial = TRUE;
        return;
    }
    InsightClassRow *row = insight_class_row_new(klass->qualified, "", "", parent < 0 ? "Selected class" : "Base class");
    row->parent = parent;
    gint current = work->report->bases->len;
    g_ptr_array_add(work->report->bases, row);
    insight_class_report_locate(work->report, row, klass->source->path, klass->source->text,
        klass->token, klass->token + strlen(klass->symbol->name), klass->symbol->line);
    klass->reachable = TRUE;
    if (g_hash_table_contains(path, klass))
    {
        g_free(row->state);
        row->state = g_strdup("Cycle: branch stopped");
        work->report->partial = TRUE;
        return;
    }
    g_hash_table_add(path, klass);
    for (guint n = 0; n < klass->bases->len; n++)
    {
        PyBase *base = g_ptr_array_index(klass->bases, n);
        if (base->target)
            py_tree(work, base->target, current, path, depth + 1);
        else
        {
            row = insight_class_row_new(base->name, klass->qualified, "", base->object ? "Built-in base" : "Unresolved base");
            row->parent = current;
            g_ptr_array_add(work->report->bases, row);
            if (!base->object)
            {
                insight_class_report_locate(work->report, row, klass->source->path, klass->source->text,
                    base->begin, base->end, klass->symbol->line);
                work->report->partial = TRUE;
            }
        }
    }
    g_hash_table_remove(path, klass);
}
