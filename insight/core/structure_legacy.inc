/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Resolve existing brace, indentation and Lua function/suite ranges, dispatching HDL to its dedicated scanner.
 * RU: Находит прежние диапазоны со скобками, отступами и Lua, передавая HDL отдельному сканеру. */
/* EN: Resolve a declaration range in text/mask with style into body/last; suite also permits non-function blocks.
 * Return 1/0/-1 without editing input.
 * RU: Находит диапазон declaration в text/mask по style в body/last; suite допускает и нефункциональные блоки.
 * Возвращает 1/0/-1 без изменения входа. */
static int function_range_impl(const char *text, const char *mask, size_t length, size_t declaration, InsightFunctionStyle style, size_t *body, size_t *last, int suite)
{
    if (!text || !mask || !body || !last || declaration>=length || style<INSIGHT_FUNCTION_BRACES || style>INSIGHT_FUNCTION_VERILOG) return -1;
    if (style==INSIGHT_FUNCTION_VERILOG) return hdl_definition(mask, length, declaration, NULL, NULL, suite, body, last);
    if (style==INSIGHT_FUNCTION_BRACES)
    {
        size_t end = 0;
        if (insight_function_extent(mask, length, declaration, &end)!=1) return 0;
        for (size_t i = declaration; i<end; i++) if (mask[i]=='{')
        {
            size_t a, z;
            if (insight_select_match(mask, length, i, &a, &z)==1 && z==end)
            {
                *body = i+1;
                *last = end;
                return 1;
            }
        }
        return 0;
    }
    size_t start = declaration;
    while (start<length && horizontal(mask[start])) start++;
    if (style==INSIGHT_FUNCTION_PYTHON)
    {
        size_t word = start;
        while (word<length && word_char((unsigned char)mask[word])) word++;
        if (word_is(mask, start, word, "async"))
        {
            start = word;
            while (start<length && horizontal(mask[start])) start++;
            word = start;
            while (word<length && word_char((unsigned char)mask[word])) word++;
        }
        if (!word_is(mask, start, word, "def"))
        {
            static const char *headers[] =
            {
                "class", "if", "elif", "else", "for", "while", "try", "except", "finally", "with", "match", "case"
            };
            int accepted = 0;
            if (suite) for (size_t i = 0; i<sizeof headers/sizeof headers[0]; i++) if (word_is(mask, start, word, headers[i])) accepted = 1;
            if (!accepted) return 0;
        }
        size_t colon = word;
        for (; colon<length; colon++)
        {
            if (mask[colon]=='(' || mask[colon]=='[' || mask[colon]=='{')
            {
                size_t a, z;
                if (insight_select_match(mask, length, colon, &a, &z)!=1) return 0;
                colon = z-1;
            }
            else if (mask[colon]==':') break;
            else if (mask[colon]=='\n' || mask[colon]==';') return 0;
        }
        if (colon==length) return 0;
        size_t line_end = colon+1;
        while (line_end<length && mask[line_end]!='\n') line_end++;
        size_t code = colon+1;
        while (code<line_end && horizontal(mask[code])) code++;
        if (code<line_end)
        {
            *body = colon+1;
            *last = line_end;
            return 1;
        }
        size_t indent = indentation(text, declaration, length), finish = 0, first_body = line_end<length ? line_end+1 : length;
        size_t pos = first_body, depth = 0;
        char brackets[4096];
        int continuation = 0, has_body = 0;
        while (pos<length)
        {
            size_t end = pos;
            while (end<length && mask[end]!='\n') end++;
            size_t token = pos;
            while (token<end && horizontal(mask[token])) token++;
            size_t width = indentation(text, pos, end);
            if (token<end)
            {
                if (!depth && !continuation && width<=indent) break;
                if (!depth && !continuation && width>indent) has_body = 1;
                for (size_t i = token; i<end; i++)
                {
                    if (opener(mask[i]))
                    {
                        if (depth==sizeof brackets) return 0;
                        brackets[depth++] = mask[i];
                    }
                    else if (closer(mask[i]))
                    {
                        if (!depth || !matches(brackets[depth-1], mask[i])) return 0;
                        depth--;
                    }
                }
                size_t tail = end;
                while (tail>pos && horizontal(mask[tail-1])) tail--;
                continuation = tail>pos && mask[tail-1]=='\\';
                finish = end;
            }
            else
            {
                /* Masked docstrings can be the entire body; their physical indentation
     * establishes a suite without treating dedented string contents as code. */
    size_t raw = pos;
                while (raw<end && horizontal(text[raw])) raw++;
                if (raw<end && (text[raw]=='\'' || text[raw]=='"') && width>indent)
                {
                    has_body = 1;
                    finish = end;
                }
                if (has_body && raw<end && text[raw]!='#' && token==end) finish = end;
            }
            pos = end<length ? end+1 : length;
        }
        if (!has_body || depth || continuation) return 0;
        *body = first_body;
        *last = finish;
        return 1;
    }
    if (suite)
    {
        size_t word = start;
        while (word<length && word_char((unsigned char)mask[word])) word++;
        if (word_is(mask, start, word, "local"))
        {
            start = word;
            while (start<length && horizontal(mask[start])) start++;
            word = start;
            while (word<length && word_char((unsigned char)mask[word])) word++;
            if (!word_is(mask, start, word, "function")) return 0;
        }
        else if (!word_is(mask, start, word, "function") && !word_is(mask, start, word, "if") && !word_is(mask, start, word, "for") && !word_is(mask, start, word, "while") && !word_is(mask, start, word, "do") && !word_is(mask, start, word, "repeat")) return 0;
    }
    /* Lua block keywords nest independently of expression parentheses. */
 char stack[4096];
    size_t depth = 0;
    int started = 0;
    size_t first_body = 0;
    for (size_t i = start; i<length; )
    {
        if (!word_char((unsigned char)mask[i]))
        {
            i++;
            continue;
        }
        size_t begin = i++;
        while (i<length && word_char((unsigned char)mask[i])) i++;
        if (word_is(mask, begin, i, "function"))
        {
            if (depth==sizeof stack) return 0;
            stack[depth++] = 'f';
            if (!started)
            {
                started = 1;
                size_t paren = i;
                while (paren<length && mask[paren]!='(' && mask[paren]!='\n') paren++;
                size_t a, z;
                if (paren==length || mask[paren]!='(' || insight_select_match(mask, length, paren, &a, &z)!=1) return 0;
                first_body = z;
                i = z;
            }
        }
        else if ((started || suite) && (word_is(mask, begin, i, "if") || word_is(mask, begin, i, "for") || word_is(mask, begin, i, "while") || word_is(mask, begin, i, "repeat")))
        {
            if (depth==sizeof stack) return 0;
            if (!started)
            {
                started = 1;
                first_body = i;
            }
            stack[depth++] = word_is(mask, begin, i, "repeat") ? 'r' : (word_is(mask, begin, i, "if") ? 'i' : 'w');
        }
        else if ((started || suite) && word_is(mask, begin, i, "do"))
        {
            if (!started)
            {
                started = 1;
                first_body = i;
            }
            if (depth && stack[depth-1]=='w') stack[depth-1] = 'd';
            else
            {
                if (depth==sizeof stack) return 0;
                stack[depth++] = 'd';
            }
        }
        else if (started && (word_is(mask, begin, i, "end") || word_is(mask, begin, i, "until")))
        {
            int repeat = word_is(mask, begin, i, "until");
            if (!depth || (stack[depth-1]=='r')!=repeat) return 0;
            if (!--depth)
            {
                if (repeat) while (i<length && mask[i]!='\n') i++;
                *body = first_body;
                *last = i;
                return 1;
            }
        }
    }
    return 0;
}
