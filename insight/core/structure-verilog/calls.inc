/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Stream bounded lexical HDL calls, including bare task enables, through a caller-owned visitor.
 * RU: Передаёт ограниченные лексические вызовы HDL, включая задачи без скобок, обработчику вызывающей стороны. */
#include "call-tokens.inc"
typedef struct {
    char opener;
    int statement;
} HdlCallGroup;

/* EN: Scan mask in byte range begin/end within length, emitting identifier spans to emit/data in source order.
 * Return 0 on completion, 1 on visitor stop, -1 on invalid bounds or exceeded nesting. No semantic resolution/preprocessing occurs.
 * RU: Сканирует mask в байтовом диапазоне begin/end внутри length, передавая диапазоны имён в emit/data по порядку исходника.
 * 0 при завершении, 1 при остановке обработчиком, -1 при неверных границах или превышении вложенности. Без семантики/препроцессора. */
int insight_verilog_calls(const char *mask, size_t length, size_t begin, size_t end,
    InsightCallVisitor emit, void *data)
{
    if (!mask || !emit || begin > end || end > length || length > 2u * 1024u * 1024u)
        return -1;
    size_t at = begin, depth = 0, header_depth = 0, declaration_depth = 0;
    int statement = 1, header = 0, control = 0, delay = 0;
    int declaration = 0, expect_name = 0, label = 0, skip_label = 0;
    if (begin == 0 && end >= 3 && !memcmp(mask, "\357\273\277", 3))
        at = 3;
    HdlCallGroup groups[256];
    HdlToken token, previous = {0}, before = {0};
    while (hdl_next(mask, end, &at, &token))
    {
        if (token.barrier)
        {
            header = declaration = expect_name = control = delay = label = skip_label = 0;
            statement = 1;
            depth = 0;
            previous = before = (HdlToken){0};
            continue;
        }
        size_t look = at;
        HdlToken next = {0}, after = {0};
        hdl_next(mask, end, &look, &next);
        hdl_next(mask, end, &look, &after);
        char ch = mask[token.first];
        int boundary = 0;
        if (hdl_call_punct(mask, token, '(') && token.first + 1 < end && mask[token.first + 1] == '*')
        {
            size_t first, last;
            if (insight_select_match(mask, end, token.first, &first, &last) != 1)
                return 0;
            at = last;
            continue;
        }
        if (hdl_call_header(mask, token, previous) && !header)
        {
            header = 1;
            header_depth = depth;
            statement = 0;
            declaration = expect_name = label = skip_label = 0;
        }
        if (!token.word && opener(ch))
        {
            if (depth == sizeof groups / sizeof groups[0])
                return -1;
            groups[depth++] = (HdlCallGroup){ch, !header && (control || delay || (ch == '[' && statement))};
            control = delay = 0;
            statement = 0;
        }
        else if (!token.word && closer(ch))
        {
            if (!depth || !matches(groups[depth - 1].opener, ch))
            {
                depth = 0;
                statement = 0;
            }
            else
                statement = groups[--depth].statement;
        }
        else if (hdl_call_punct(mask, token, ';'))
        {
            if (header && depth <= header_depth)
                header = 0;
            if (!depth)
            {
                statement = 1;
                declaration = expect_name = control = delay = label = skip_label = 0;
            }
        }
        else if (hdl_call_punct(mask, token, '#') || hdl_call_punct(mask, token, '@'))
        {
            if (!declaration || depth != declaration_depth)
                delay = 1;
        }
        else if (hdl_call_punct(mask, token, ':'))
        {
            if (label)
            {
                skip_label = 1;
                label = 0;
            }
            else if (!hdl_call_punct(mask, next, ':') && !hdl_call_punct(mask, previous, ':'))
                statement = 1;
        }
        else if (hdl_call_punct(mask, token, ','))
        {
            if (declaration && depth == declaration_depth)
                expect_name = 1;
        }
        else if (hdl_call_punct(mask, token, '='))
        {
            statement = 0;
            if (declaration && depth == declaration_depth)
                expect_name = 0;
        }
        else if (token.word)
        {
            int keyword = hdl_call_keyword(mask, token);
            int receiver = hdl_call_punct(mask, next, '.') ||
                (hdl_call_punct(mask, next, ':') && hdl_call_punct(mask, after, ':')) || hdl_call_punct(mask, next, '[');
            int named_connection = hdl_call_punct(mask, previous, '.') &&
                (hdl_call_punct(mask, before, '(') || hdl_call_punct(mask, before, ','));
            int adjacent_type = previous.word && !hdl_is(mask, previous, "return") &&
                !hdl_is(mask, previous, "else") && !hdl_is(mask, previous, "initial") &&
                !hdl_is(mask, previous, "final") && !hdl_is(mask, previous, "always") &&
                !hdl_is(mask, previous, "always_comb") && !hdl_is(mask, previous, "always_ff") &&
                !hdl_is(mask, previous, "always_latch") && !hdl_is(mask, previous, "begin") &&
                !hdl_is(mask, previous, "fork");
            int variable = declaration && depth == declaration_depth && expect_name;
            int call = hdl_call_punct(mask, next, '(');
            int bare = hdl_call_punct(mask, next, ';') && statement;
            if (!header && !skip_label && !keyword && !named_connection && !adjacent_type && !variable &&
                hdl_call_identifier(mask, token) && (call || bare))
            {
                size_t first = token.first + (token.escaped ? 1 : 0);
                if (!emit(first, token.last, data))
                    return 1;
            }
            if (!header && !skip_label && !delay && !keyword && statement && !receiver && hdl_call_identifier(mask, token) &&
                ((next.word && !hdl_call_keyword(mask, next)) || hdl_call_punct(mask, next, '#')))
            {
                declaration = expect_name = 1;
                declaration_depth = depth;
            }
            if (variable)
                expect_name = 0;
            if (skip_label)
            {
                skip_label = 0;
                statement = 1;
                boundary = 1;
            }
            else if (hdl_call_control(mask, token))
            {
                control = 1;
                statement = 0;
            }
            else if (hdl_is(mask, token, "begin") || hdl_is(mask, token, "end") ||
                hdl_is(mask, token, "fork") || hdl_is(mask, token, "join") ||
                hdl_is(mask, token, "join_any") || hdl_is(mask, token, "join_none"))
            {
                statement = !hdl_is(mask, previous, "disable") && !hdl_is(mask, previous, "wait");
                label = hdl_call_punct(mask, next, ':');
                boundary = 1;
            }
            else if (hdl_is(mask, token, "else") || hdl_is(mask, token, "initial") || hdl_is(mask, token, "final") ||
                hdl_is(mask, token, "always") || hdl_is(mask, token, "always_ff") ||
                hdl_is(mask, token, "always_comb") || hdl_is(mask, token, "always_latch") ||
                hdl_is(mask, token, "forever") || hdl_is(mask, token, "do"))
            {
                statement = 1;
                boundary = 1;
            }
            else if (hdl_call_end(mask, token))
            {
                header = 0;
                statement = 1;
                label = hdl_call_punct(mask, next, ':');
                boundary = 1;
            }
            else if (delay && !keyword)
            {
                if (ch >= '0' && ch <= '9')
                    at = hdl_call_delay_end(mask, end, at);
                delay = 0;
                statement = 1;
                boundary = 1;
            }
            else if (!receiver)
                statement = 0;
        }
        before = previous;
        previous = boundary ? (HdlToken){0} : token;
    }
    return 0;
}
