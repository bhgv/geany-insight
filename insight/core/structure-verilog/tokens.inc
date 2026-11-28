/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Tokenize masked HDL without interpreting strings, escaped names or preprocessor lines as block keywords.
 * RU: Разбирает маску HDL, не принимая строки, экранированные имена и строки препроцессора за ключевые слова блоков. */
typedef struct {
    size_t first, last;
    int word, escaped, barrier;
} HdlToken;
typedef struct {
    const char *open, *close;
    int header, callable;
} HdlKind;
static const HdlKind hdl_kinds[] = {
    {"begin", "end", 0, 0}, {"case", "endcase", 0, 0},
    {"casex", "endcase", 0, 0}, {"casez", "endcase", 0, 0},
    {"randcase", "endcase", 0, 0}, {"fork", "join", 0, 0},
    {"generate", "endgenerate", 0, 0}, {"function", "endfunction", 1, 1},
    {"task", "endtask", 1, 1}, {"module", "endmodule", 1, 0},
    {"macromodule", "endmodule", 1, 0}, {"interface", "endinterface", 1, 0},
    {"package", "endpackage", 1, 0}, {"class", "endclass", 1, 0},
    {"program", "endprogram", 1, 0}, {"primitive", "endprimitive", 1, 0},
    {"checker", "endchecker", 1, 0}, {"clocking", "endclocking", 1, 0},
    {"covergroup", "endgroup", 1, 0}, {"property", "endproperty", 1, 0},
    {"sequence", "endsequence", 1, 0}, {"randsequence", "endsequence", 0, 0},
    {"specify", "endspecify", 0, 0}, {"table", "endtable", 0, 0}
};
#define HDL_KINDS (sizeof hdl_kinds / sizeof hdl_kinds[0])

/* EN: Return whether token in mask equals word, excluding escaped identifiers.
 * RU: Проверяет равенство token в mask слову word, исключая экранированные идентификаторы. */
static int hdl_is(const char *mask, HdlToken token, const char *word)
{
    return token.word && !token.escaped && token.last - token.first == strlen(word) &&
        !memcmp(mask + token.first, word, token.last - token.first);
}

/* EN: Consume one token from mask/length at cursor; preserve offsets, return zero at EOF and mark directive lines as barriers and ordinary macro names as opaque tokens.
 * RU: Читает один токен mask/length с cursor; сохраняет смещения, возвращает ноль на EOF и помечает строки директив барьерами, обычные имена макросов — непрозрачными токенами. */
static int hdl_next(const char *mask, size_t length, size_t *cursor, HdlToken *token)
{
    size_t at = *cursor;
    while (at < length && (horizontal(mask[at]) || mask[at] == '\n'))
        at++;
    if (at == length)
        return 0;
    *token = (HdlToken){at, at + 1, 0, 0, 0};
    if (mask[at] == '`')
    {
        size_t start = ++at;
        while (at < length && (word_char((unsigned char)mask[at]) || mask[at] == '$'))
            at++;
        static const char *directives[] = {"define", "undef", "undefineall", "include", "ifdef", "ifndef", "elsif",
            "else", "endif", "timescale", "default_nettype", "resetall", "celldefine", "endcelldefine",
            "line", "begin_keywords", "end_keywords", "unconnected_drive", "nounconnected_drive", "pragma"};
        for (size_t i = 0; i < sizeof directives / sizeof directives[0]; i++)
            if (at - start == strlen(directives[i]) && !memcmp(mask + start, directives[i], at - start))
                token->barrier = 1;
        if (token->barrier)
        {
            for (;;)
            {
                while (at < length && mask[at] != '\n')
                    at++;
                size_t end = at;
                if (end && mask[end - 1] == '\r')
                    end--;
                int continued = end && mask[end - 1] == '\\';
                if (at < length)
                    at++;
                if (!continued || at == length)
                    break;
            }
        }
    }
    else if (mask[at] == '\\')
    {
        token->word = token->escaped = 1;
        do
        {
            at++;
        } while (at < length && !horizontal(mask[at]) && mask[at] != '\n');
    }
    else if (word_char((unsigned char)mask[at]) || mask[at] == '$')
    {
        token->word = 1;
        do
        {
            at++;
        } while (at < length && (word_char((unsigned char)mask[at]) || mask[at] == '$'));
    }
    else
        at++;
    token->last = *cursor = at;
    return 1;
}

/* EN: Detect a real directive within a bracket group's first/last offsets in mask; ordinary macro references remain opaque.
 * RU: Ищет настоящую директиву внутри скобочной группы first/last в mask; обычные ссылки на макросы остаются непрозрачными. */
static int hdl_group_directive(const char *mask, size_t first, size_t last)
{
    HdlToken token;
    size_t at = first;
    while (hdl_next(mask, last, &at, &token))
        if (token.barrier)
            return 1;
    return 0;
}

/* EN: Compare optional name with the exact identifier token in mask; normalize its leading HDL escape.
 * RU: Сравнивает необязательное name с точным идентификатором token в mask; нормализует начальный escape HDL. */
static int hdl_name(const char *mask, HdlToken token, const char *name)
{
    if (!name)
        return 1;
    size_t first = token.first + (token.escaped ? 1 : 0);
    if (*name == '\\')
        name++;
    return token.word && token.last > first && strlen(name) == token.last - first &&
        !memcmp(mask + first, name, token.last - first);
}

/* EN: Permit only whitespace, attributes and definition qualifiers between declaration and keyword in mask/length.
 * RU: Разрешает между declaration и keyword в mask/length лишь пробелы, атрибуты и квалификаторы определения. */
static int hdl_prefix(const char *mask, size_t length, size_t declaration, size_t keyword)
{
    size_t at = declaration;
    HdlToken token;
    while (at < keyword && hdl_next(mask, length, &at, &token))
    {
        if (token.first >= keyword)
            return 1;
        if (token.barrier || memchr(mask + token.first, '\n', token.last - token.first))
            return 0;
        if (mask[token.first] == '(' && token.first + 1 < keyword && mask[token.first + 1] == '*')
        {
            size_t first, last;
            if (insight_select_match(mask, length, token.first, &first, &last) != 1 || last > keyword)
                return 0;
            at = last;
            continue;
        }
        if (!hdl_is(mask, token, "virtual") && !hdl_is(mask, token, "static") &&
            !hdl_is(mask, token, "automatic") && !hdl_is(mask, token, "interface") && !hdl_is(mask, token, "local") && !hdl_is(mask, token, "protected"))
            return 0;
    }
    return 1;
}
