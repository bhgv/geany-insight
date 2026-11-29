/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Identify literal class bindings, method suites and decorators while refusing to treat dynamic class bodies as exact lookup proofs.
 * RU: Находит буквальные привязки класса, тела методов и декораторы, не выдавая динамические тела классов за точные доказательства поиска. */

/* EN: Recognize keyword at in source with a name boundary, returning the following nonblank offset or zero when absent.
 * RU: Узнаёт keyword в позиции at исходника source с границей имени, возвращая следующую непробельную позицию либо ноль. */
static gsize py_keyword(PySource *source, gsize at, const gchar *keyword)
{
    gsize size = strlen(keyword);
    if (at + size > source->native.length || memcmp(source->mask + at, keyword, size) ||
        (at + size < source->native.length && py_ident(source->mask[at + size])))
        return 0;
    return py_space(source, at + size, FALSE);
}

/* EN: Inspect member's preceding decorator lines in source; known descriptors stay explicit, unknown decorators mark callable provenance uncertain.
 * RU: Исследует предшествующие декораторы member в source; известные дескрипторы отмечаются явно, неизвестные делают происхождение вызываемого объекта неопределённым. */
static void py_decorators(PyMember *member, PySource *source)
{
    gsize first = member->start;
    for (guint n = 0; first && n < 32; n++)
    {
        gsize end = first;
        while (end && (source->mask[end - 1] == '\r' || source->mask[end - 1] == '\n'))
            end--;
        first = end;
        while (first && source->mask[first - 1] != '\n')
            first--;
        gsize at = py_space(source, first, FALSE);
        if (at == end)
            continue;
        if (source->mask[at] != '@')
            break;
        gchar *decorator = g_strndup(source->mask + at + 1, end - at - 1);
        g_strstrip(decorator);
        if (!strcmp(decorator, "property") || !strcmp(decorator, "functools.cached_property") ||
            g_str_has_suffix(decorator, ".setter") || g_str_has_suffix(decorator, ".getter") || g_str_has_suffix(decorator, ".deleter"))
            member->descriptor = TRUE;
        else if (strcmp(decorator, "staticmethod") && strcmp(decorator, "classmethod") &&
            strcmp(decorator, "abstractmethod") && strcmp(decorator, "abc.abstractmethod"))
            member->decorated = TRUE;
        g_free(decorator);
    }
}

/* EN: Parse one direct indexed tag binding of klass; methods/nested classes retain complete suites and other complex assignments mark uncertainty.
 * RU: Разбирает одну прямую индексированную привязку tag класса klass; методы/вложенные классы сохраняют тела, сложные присваивания отмечают неопределённость. */
static void py_member(PyClass *klass, const InsightSymbol *tag)
{
    PySource *source = klass->source;
    gsize start = py_line(source, tag->line);
    gsize at = py_space(source, start, FALSE);
    if (at >= klass->end || start < klass->body)
        return;
    gsize function = py_keyword(source, at, "async");
    if (function)
        at = function;
    gsize token = py_keyword(source, at, "def");
    gboolean method = token != 0;
    gboolean nested = FALSE;
    if (!token)
    {
        token = py_keyword(source, at, "class");
        nested = token != 0;
    }
    if (!token)
        token = at;
    gsize size = strlen(tag->name);
    if (token + size > source->native.length || memcmp(source->mask + token, tag->name, size) || py_ident(source->mask[token + size]))
        return;
    gsize after = py_space(source, token + size, FALSE);
    if (!method && !nested && source->mask[after] != '=' && source->mask[after] != ':')
        return;
    PyMember *member = g_new0(PyMember, 1);
    member->symbol = tag;
    member->start = start;
    member->begin = token;
    member->end = token + size;
    member->method = method;
    if (!method && (!strcmp(tag->name, "__slots__") || !strcmp(tag->name, "__classcell__")))
        klass->bindings_unknown = TRUE;
    if (method || nested)
    {
        gsize body = 0;
        if (insight_suite_range(source->text, source->mask, source->native.length, start,
            INSIGHT_FUNCTION_PYTHON, &body, &member->finish) != 1)
        {
            member->finish = start;
            klass->bindings_unknown = TRUE;
        }
    }
    else
    {
        member->finish = start;
        while (member->finish < source->native.length && source->mask[member->finish] != '\n')
            member->finish++;
    }
    if (method)
        py_decorators(member, source);
    g_ptr_array_add(klass->members, member);
    PyMember *previous = g_hash_table_lookup(klass->bindings, tag->name);
    if (!previous || previous->begin < member->begin)
        g_hash_table_replace(klass->bindings, (gpointer)tag->name, member);
}

/* EN: Check all nonmethod/nonnested class-body statements in klass; conditionals, rebinding constructs and unsupported syntax mark uncertain lookup.
 * RU: Проверяет инструкции тела klass вне методов/вложенных классов; условия, перепривязки и неподдержанный синтаксис делают поиск неопределённым. */
static void py_body(PyClass *klass)
{
    PySource *source = klass->source;
    for (gsize at = klass->body; at < klass->end;)
    {
        gsize end = at;
        while (end < source->native.length && source->mask[end] != '\n')
            end++;
        gsize token = py_space(source, at, FALSE);
        gboolean covered = token >= end;
        for (guint m = 0; !covered && m < klass->members->len; m++)
        {
            PyMember *member = g_ptr_array_index(klass->members, m);
            if (at >= member->start && at < member->finish)
            {
                covered = TRUE;
                if (!member->method && member->finish <= end)
                {
                    guint equals = 0;
                    for (gsize n = member->end; n < end; n++)
                        equals += source->mask[n] == '=';
                    if (equals > 1 || memchr(source->mask + member->end, ';', end - member->end))
                        klass->bindings_unknown = TRUE;
                }
            }
        }
        if (!covered)
        {
            if (memchr(source->mask + token, ';', end - token) ||
                (source->mask[token] != '@' && !py_keyword(source, token, "pass") &&
                !(end - token >= 3 && !memcmp(source->mask + token, "...", 3))))
                klass->bindings_unknown = TRUE;
        }
        at = end < source->native.length ? end + 1 : source->native.length;
    }
}

/* EN: Collect freshly parsed direct bindings for all reachable classes in work, excluding instance/nested-function scopes.
 * RU: Собирает свежие прямые привязки всех достижимых классов work, исключая области экземпляров и вложенных функций. */
static void py_members(PyWork *work)
{
    for (guint n = 0; n < work->classes->len; n++)
    {
        PyClass *klass = g_ptr_array_index(work->classes, n);
        if (!klass->reachable)
            continue;
        for (gsize t = 0; t < insight_index_count(work->index); t++)
        {
            const InsightSymbol *tag = insight_index_at(work->index, t);
            if (strcmp(tag->path, klass->symbol->path))
                continue;
            gchar *scope = py_scope(tag->scope);
            if (!strcmp(scope, klass->name))
                py_member(klass, tag);
            g_free(scope);
        }
        py_body(klass);
    }
}
