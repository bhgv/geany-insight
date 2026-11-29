/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Recover exact Python class headers and ordered literal bases from freshly indexed source snapshots.
 * RU: Восстанавливает точные заголовки классов Python и упорядоченные буквальные базы из заново индексированных снимков. */

/* EN: Return an owned module-qualified class name for scope/name at path under root; outside roots fall back to the file basename.
 * RU: Возвращает собственное имя класса scope/name с модулем для path внутри root; вне корня используется имя файла. */
static gchar *py_qualified(const gchar *root, const gchar *path, const gchar *scope, const gchar *name)
{
    gchar *relative = NULL;
    if (root)
    {
        GFile *base = g_file_new_for_path(root);
        GFile *file = g_file_new_for_path(path);
        relative = g_file_get_relative_path(base, file);
        g_object_unref(base);
        g_object_unref(file);
    }
    if (!relative)
        relative = g_path_get_basename(path);
    gchar *dot = strrchr(relative, '.');
    if (dot)
        *dot = 0;
    for (gchar *p = relative; *p; p++)
        if (*p == '/' || *p == '\\')
            *p = '.';
    if (g_str_has_suffix(relative, ".__init__"))
        relative[strlen(relative) - strlen(".__init__")] = 0;
    gchar *result = g_strjoin(".", relative, *scope ? scope : NULL, *scope ? name : NULL, NULL);
    if (!*scope)
    {
        g_free(result);
        result = g_strconcat(relative, ".", name, NULL);
    }
    g_free(relative);
    return result;
}

/* EN: Record klass's ordered header bases; dynamic/metaclass/subscript expressions mark MRO unknown instead of inventing parent identities.
 * RU: Записывает упорядоченные базы заголовка klass; динамические/метаклассовые/индексные выражения отмечают неизвестный MRO без выдуманных родителей. */
static void py_header(PyClass *klass)
{
    PySource *source = klass->source;
    gsize at = py_space(source, klass->begin, FALSE);
    if (at + 6 > source->native.length || memcmp(source->mask + at, "class", 5) ||
        (source->mask[at + 5] != ' ' && source->mask[at + 5] != '\t'))
    {
        klass->mro_unknown = TRUE;
        return;
    }
    at = py_space(source, at + 5, FALSE);
    klass->token = at;
    gsize length = strlen(klass->symbol->name);
    if (at + length > source->native.length || memcmp(source->mask + at, klass->symbol->name, length))
    {
        klass->mro_unknown = TRUE;
        return;
    }
    at = py_space(source, at + length, FALSE);
    if (at < source->native.length && source->mask[at] == ':')
    {
        PyBase *base = g_new0(PyBase, 1);
        base->name = g_strdup("object");
        base->object = TRUE;
        g_ptr_array_add(klass->bases, base);
        return;
    }
    gsize open = 0, end = 0;
    if (at >= source->native.length || source->mask[at] != '(' ||
        insight_select_match(source->mask, source->native.length, at, &open, &end) != 1 || open != at)
    {
        klass->mro_unknown = TRUE;
        return;
    }
    at++;
    while (at < end - 1 && klass->bases->len < 64)
    {
        at = py_space(source, at, TRUE);
        if (at == end - 1)
            break;
        PyBase *base = g_new0(PyBase, 1);
        base->begin = at;
        gboolean expect = TRUE;
        GString *name = g_string_new(NULL);
        while (at < end - 1)
        {
            at = py_space(source, at, TRUE);
            gsize first = at;
            if (expect && py_ident(source->mask[at]) && !g_ascii_isdigit(source->mask[at]))
            {
                while (at < end - 1 && py_ident(source->mask[at]))
                    at++;
                g_string_append_len(name, source->mask + first, at - first);
                base->end = at;
                expect = FALSE;
            }
            else if (!expect && source->mask[at] == '.')
            {
                g_string_append_c(name, '.');
                at++;
                expect = TRUE;
            }
            else
                break;
        }
        at = py_space(source, at, TRUE);
        if (!name->len || expect || (at < end - 1 && source->mask[at] != ','))
        {
            klass->mro_unknown = TRUE;
            g_string_free(name, TRUE);
            py_base_free(base);
            break;
        }
        base->name = g_string_free(name, FALSE);
        g_ptr_array_add(klass->bases, base);
        if (at < end - 1 && source->mask[at] == ',')
            at++;
    }
    if (at < end - 1)
        klass->mro_unknown = TRUE;
    if (!klass->bases->len && !klass->mro_unknown)
    {
        PyBase *base = g_new0(PyBase, 1);
        base->name = g_strdup("object");
        base->object = TRUE;
        g_ptr_array_add(klass->bases, base);
    }
}

/* EN: Return the physical indentation width before position in source, expanding tabs by Python's eight-column rule.
 * RU: Возвращает физическую ширину отступа до position в source, раскрывая табуляции по восемь столбцов Python. */
static guint py_indent(PySource *source, gsize position)
{
    guint width = 0;
    while (position && source->text[position - 1] != '\n')
        position--;
    while (position < source->native.length)
    {
        if (source->text[position] == ' ')
            width++;
        else if (source->text[position] == '\t')
            width = (width / 8 + 1) * 8;
        else
            break;
        position++;
    }
    return width;
}

/* EN: Prove klass is an unconditional module or literal enclosing-class declaration; conditional/factory/decorated enclosing contexts remain unknown.
 * RU: Проверяет klass как безусловное объявление модуля либо буквального внешнего класса; условия/factory/декорированные контексты остаются неизвестными. */
static gboolean py_class_context(PyWork *work, PyClass *klass, guint depth)
{
    if (depth > 32 || klass->mro_unknown)
        return FALSE;
    if (!*klass->scope)
        return py_indent(klass->source, klass->begin) == 0;
    PyClass *parent = NULL;
    for (guint n = 0; n < work->classes->len; n++)
    {
        PyClass *candidate = g_ptr_array_index(work->classes, n);
        if (candidate != klass && candidate->source == klass->source && !strcmp(candidate->name, klass->scope) &&
            candidate->begin < klass->begin && klass->end <= candidate->end &&
            (!parent || candidate->end - candidate->begin < parent->end - parent->begin))
            parent = candidate;
    }
    if (!parent || !py_class_context(work, parent, depth + 1))
        return FALSE;
    gsize body = parent->body;
    while (body < parent->end)
    {
        gsize token = body;
        while (token < parent->end && (parent->source->text[token] == ' ' || parent->source->text[token] == '\t'))
            token++;
        if (token < parent->end && parent->source->text[token] != '#' && parent->source->text[token] != '\r' && parent->source->text[token] != '\n')
            return py_indent(klass->source, klass->begin) == py_indent(parent->source, token);
        while (body < parent->end && parent->source->text[body++] != '\n')
        {
        }
    }
    return FALSE;
}

/* EN: Recover complete class declarations into work from its fresh index; bounded class counts or cancellation return FALSE/error.
 * RU: Восстанавливает полные объявления классов в work из свежего индекса; предел классов либо отмена дают FALSE/error. */
static gboolean py_declarations(PyWork *work, GError **error)
{
    for (gsize n = 0; n < insight_index_count(work->index); n++)
    {
        if (work->cancel && g_cancellable_set_error_if_cancelled(work->cancel, error))
            return FALSE;
        const InsightSymbol *tag = insight_index_at(work->index, n);
        if (strcmp(tag->kind, "c"))
            continue;
        if (work->classes->len >= 511)
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Python class inspection exceeds 511 captured class declarations");
            return FALSE;
        }
        PySource *source = g_hash_table_lookup(work->sources, tag->path);
        if (!source)
            continue;
        PyClass *klass = g_new0(PyClass, 1);
        klass->symbol = tag;
        klass->source = source;
        klass->scope = py_scope(tag->scope);
        klass->name = *klass->scope ? g_strconcat(klass->scope, ".", tag->name, NULL) : g_strdup(tag->name);
        klass->qualified = py_qualified(work->root, tag->path, klass->scope, tag->name);
        klass->begin = py_line(source, tag->line);
        klass->bases = g_ptr_array_new_with_free_func(py_base_free);
        klass->members = g_ptr_array_new_with_free_func(g_free);
        klass->bindings = g_hash_table_new(g_str_hash, g_str_equal);
        klass->id = work->classes->len + 1;
        if (insight_nominal_range(source->text, source->mask, source->native.length, klass->begin,
            tag->name, "class", INSIGHT_FUNCTION_PYTHON, &klass->body, &klass->end) != 1)
        {
            klass->end = source->native.length;
            klass->mro_unknown = TRUE;
        }
        gsize previous = klass->begin;
        while (previous && (source->mask[previous - 1] == '\r' || source->mask[previous - 1] == '\n'))
            previous--;
        while (previous && source->mask[previous - 1] != '\n')
            previous--;
        previous = py_space(source, previous, FALSE);
        if (previous < klass->begin && source->mask[previous] == '@')
            klass->mro_unknown = TRUE;
        py_header(klass);
        g_ptr_array_add(work->classes, klass);
    }
    for (guint n = 0; n < work->classes->len; n++)
    {
        PyClass *klass = g_ptr_array_index(work->classes, n);
        klass->mro_unknown |= !py_class_context(work, klass, 0);
    }
    return TRUE;
}

/* EN: Select one class by qualified/name query or enclosing caret in origin; prefer the original file and reject remaining ambiguity/error.
 * RU: Выбирает класс по qualified/name либо курсору в origin; предпочитает исходный файл и отвергает оставшуюся неоднозначность/error. */
static PyClass *py_select(PyWork *work, const gchar *origin, const gchar *query, guint caret, GError **error)
{
    PyClass *chosen = NULL, *local = NULL;
    guint count = 0, local_count = 0;
    gsize smallest = G_MAXSIZE;
    for (guint n = 0; n < work->classes->len; n++)
    {
        PyClass *klass = g_ptr_array_index(work->classes, n);
        gboolean same = !strcmp(klass->symbol->path, origin);
        if (query && *query)
        {
            if (strcmp(query, klass->qualified) && strcmp(query, klass->name) && strcmp(query, klass->symbol->name))
                continue;
            chosen = klass;
            count++;
            if (same)
            {
                local = klass;
                local_count++;
            }
        }
        else if (same && klass->begin <= caret && caret <= klass->end && klass->end - klass->begin < smallest)
        {
            chosen = klass;
            smallest = klass->end - klass->begin;
        }
    }
    if (query && *query)
        chosen = local_count == 1 ? local : count == 1 ? chosen : NULL;
    if (!chosen)
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
            "Enter one unambiguous Python class name, or put the caret inside its class definition");
    return chosen;
}
