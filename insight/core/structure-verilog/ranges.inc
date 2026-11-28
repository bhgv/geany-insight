/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Balance bounded HDL keyword frames once per query, rejecting prototypes, mismatches and directive-crossing ranges.
 * RU: Балансирует ограниченный стек ключевых слов HDL за проход, отклоняя прототипы, несогласованности и пересечения директив. */
#include "tokens.inc"
typedef struct {
    size_t kind, first, body;
    HdlToken name;
    int pending;
} HdlFrame;
typedef struct {
    size_t declaration, begin, end, first, last, body, best;
    const char *name, *kind;
    int selecting, suites;
} HdlQuery;

/* EN: Consider complete frame through finish in mask for query; retain the smallest valid containing or named range.
 * RU: Рассматривает полный frame до finish в mask для query; сохраняет наименьший допустимый охватывающий или именованный диапазон. */
static void hdl_consider(const char *mask, size_t length, HdlFrame frame, size_t finish, HdlQuery *query)
{
    if (frame.pending || finish <= frame.first)
        return;
    if (query->selecting)
    {
        if (frame.first > query->begin || query->end > finish ||
            (query->begin == query->end && query->begin >= finish) ||
            (query->begin == frame.first && query->end == finish))
            return;
    }
    else
    {
        const HdlKind *kind = &hdl_kinds[frame.kind];
        if ((!query->name && !query->kind && !query->suites && !kind->callable) ||
            ((query->name || query->kind) && !kind->header) ||
            (query->kind && strcmp(query->kind, kind->open)) ||
            frame.first < query->declaration ||
            memchr(mask + query->declaration, '\n', frame.first - query->declaration) ||
            !hdl_prefix(mask, length, query->declaration, frame.first) || !hdl_name(mask, frame.name, query->name))
            return;
    }
    if (finish - frame.first < query->best)
    {
        query->first = frame.first;
        query->last = finish;
        query->body = frame.body;
        query->best = finish - frame.first;
    }
}

/* EN: Scan masked text of length for query; return 1 for a complete match, 0 for absent/malformed/bounded structure.
 * RU: Сканирует маску mask длиной length для query; 1 при полном совпадении, 0 при отсутствии/ошибочной/чрезмерной структуре. */
static int hdl_scan(const char *mask, size_t length, HdlQuery *query)
{
    HdlFrame stack[256];
    size_t depth = 0, at = query->selecting ? 0 : query->declaration;
    size_t line_limit = at;
    while (line_limit < length && mask[line_limit] != '\n')
        line_limit++;
    HdlToken token, previous = {0};
    int prototype = 0;
    while (hdl_next(mask, length, &at, &token))
    {
        if (!query->selecting && token.first >= line_limit && !depth)
            break;
        if (token.barrier)
        {
            depth = 0;
            prototype = 0;
            previous = (HdlToken){0};
            continue;
        }
        char ch = mask[token.first];
        if (!token.word && opener(ch))
        {
            size_t first, last;
            if (insight_select_match(mask, length, token.first, &first, &last) != 1)
                return 0;
            if (hdl_group_directive(mask, token.first, last))
            {
                depth = 0;
                prototype = 0;
            }
            at = last;
            previous = (HdlToken){0};
            continue;
        }
        if (!token.word && closer(ch))
        {
            depth = 0;
            continue;
        }
        if (!token.word && ch == '`' && depth && stack[depth - 1].pending)
            stack[depth - 1].name = (HdlToken){0};
        if (!token.word && ch == ';')
        {
            if (depth && stack[depth - 1].pending)
            {
                if (token.last - stack[depth - 1].first > 16384)
                    return 0;
                stack[depth - 1].body = token.last;
                stack[depth - 1].pending = 0;
            }
            prototype = 0;
        }
        if (hdl_is(mask, token, "extern") || hdl_is(mask, token, "pure") ||
            hdl_is(mask, token, "import") || hdl_is(mask, token, "export") || hdl_is(mask, token, "typedef"))
            prototype = 1;
        size_t close = HDL_KINDS;
        for (size_t k = 0; k < HDL_KINDS; k++)
            if (hdl_is(mask, token, hdl_kinds[k].close))
            {
                close = k;
                break;
            }
        if (hdl_is(mask, token, "join_any") || hdl_is(mask, token, "join_none"))
            close = 5;
        if (close < HDL_KINDS)
        {
            if (!depth || strcmp(hdl_kinds[stack[depth - 1].kind].close, hdl_kinds[close].close))
            {
                depth = 0;
                continue;
            }
            HdlFrame frame = stack[--depth];
            size_t look = at, finish = at;
            HdlToken colon = {0}, label = {0};
            if (hdl_next(mask, length, &look, &colon) && !colon.word && mask[colon.first] == ':')
            {
                if (!hdl_next(mask, length, &look, &label) || !label.word || !frame.name.word)
                {
                    depth = 0;
                    continue;
                }
                size_t a = frame.name.first + frame.name.escaped;
                size_t b = label.first + label.escaped;
                if (frame.name.last - a != label.last - b || memcmp(mask + a, mask + b, label.last - b))
                {
                    depth = 0;
                    continue;
                }
                finish = look;
                at = look;
            }
            hdl_consider(mask, length, frame, finish, query);
            if (!query->selecting && query->best != SIZE_MAX)
                return 1;
            prototype = 0;
            previous = token;
            continue;
        }
        size_t open = HDL_KINDS;
        for (size_t k = 0; k < HDL_KINDS; k++)
            if (hdl_is(mask, token, hdl_kinds[k].open))
            {
                open = k;
                break;
            }
        if (open < HDL_KINDS)
        {
            int skip = prototype && hdl_kinds[open].header;
            skip |= hdl_is(mask, token, "fork") &&
                (hdl_is(mask, previous, "disable") || hdl_is(mask, previous, "wait"));
            skip |= hdl_is(mask, token, "function") && hdl_is(mask, previous, "with");
            skip |= (hdl_is(mask, token, "property") || hdl_is(mask, token, "sequence")) &&
                (hdl_is(mask, previous, "assert") || hdl_is(mask, previous, "assume") ||
                 hdl_is(mask, previous, "cover") || hdl_is(mask, previous, "restrict"));
            size_t look = at;
            HdlToken next;
            skip |= hdl_is(mask, token, "interface") &&
                (hdl_is(mask, previous, "virtual") || (hdl_next(mask, length, &look, &next) && hdl_is(mask, next, "class")));
            if (!skip)
            {
                if (depth == sizeof stack / sizeof stack[0])
                    return 0;
                stack[depth++] = (HdlFrame){open, token.first, token.last, {0}, hdl_kinds[open].header};
                prototype = 0;
                if (!hdl_kinds[open].header && hdl_next(mask, length, &look, &next) && !next.word && mask[next.first] == ':')
                {
                    HdlToken label;
                    if (hdl_next(mask, length, &look, &label) && label.word)
                        stack[depth - 1].name = label;
                }
            }
        }
        else if (depth && token.word && stack[depth - 1].pending &&
            !hdl_is(mask, token, "automatic") && !hdl_is(mask, token, "static"))
        {
            HdlFrame *frame = &stack[depth - 1];
            if (!frame->name.word || hdl_kinds[frame->kind].callable)
                frame->name = token;
        }
        previous = token;
    }
    return query->best != SIZE_MAX;
}

/* EN: Find a complete HDL declaration starting on declaration's line in mask/length; optional name/kind restrict the match.
 * suites permits statement blocks; otherwise neither name nor kind restricts to functions/tasks. Return 1/0/-1, set body/last only on success.
 * RU: Ищет полное определение HDL на строке declaration в mask/length; name/kind необязательно ограничивают совпадение.
 * suites допускает блоки операторов; иначе без name и kind допускаются лишь функции/задачи. 1/0/-1; body/last заполняются только при успехе. */
static int hdl_definition(const char *mask, size_t length, size_t declaration,
    const char *name, const char *kind, int suites, size_t *body, size_t *last)
{
    if (!mask || !body || !last || declaration >= length || length > 2u * 1024u * 1024u)
        return -1;
    HdlQuery query = {0};
    query.declaration = declaration;
    query.suites = suites;
    query.name = name;
    query.kind = kind;
    query.best = SIZE_MAX;
    if (!hdl_scan(mask, length, &query))
        return 0;
    *body = query.body;
    *last = query.last;
    return 1;
}

/* EN: Resolve named/kind HDL definition from declaration in mask/length; neither name nor kind permits functions/tasks only.
 * Write body/last on success and return 1/0/-1 without changing source.
 * RU: Ищет определение HDL name/kind с declaration в mask/length; без name и kind допускает лишь функции/задачи.
 * Записывает body/last при успехе и возвращает 1/0/-1 без изменения исходника. */
int insight_verilog_definition(const char *mask, size_t length, size_t declaration,
    const char *name, const char *kind, size_t *body, size_t *last)
{
    return hdl_definition(mask, length, declaration, name, kind, 0, body, last);
}

/* EN: Find the smallest strictly enclosing HDL or bracket pair around begin/end in mask/length; return 1/0/-1.
 * Outputs first/last retain byte offsets; malformed or directive-crossing frames never become candidates.
 * RU: Ищет наименьшую строго охватывающую пару HDL или скобок вокруг begin/end в mask/length; 1/0/-1.
 * first/last сохраняют байтовые смещения; неверные или пересекающие директивы блоки не становятся кандидатами. */
static int hdl_select(const char *mask, size_t length, size_t begin, size_t end, size_t *first, size_t *last)
{
    if (!mask || !first || !last || begin > end || end > length || length > 2u * 1024u * 1024u)
        return -1;
    HdlQuery query = {0};
    query.selecting = 1;
    query.begin = begin;
    query.end = end;
    query.best = SIZE_MAX;
    size_t a, z;
    if (insight_select_block(mask, length, begin, end, &a, &z) == 1)
    {
        query.first = a;
        query.last = z;
        query.best = z - a;
    }
    hdl_scan(mask, length, &query);
    if (query.best == SIZE_MAX)
        return 0;
    *first = query.first;
    *last = query.last;
    return 1;
}
