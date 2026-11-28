/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Classify HDL call tokens, excluding language keywords, declaration headers and named port/argument connections.
 * RU: Классифицирует токены вызовов HDL, исключая ключевые слова, заголовки объявлений и именованные подключения портов/аргументов. */

/* EN: Return whether token is a reserved non-call word in mask, leaving object receivers this/super usable in chains.
 * RU: Проверяет, является ли token в mask зарезервированным невызовом; this/super остаются допустимыми получателями цепочек. */
static int hdl_call_keyword(const char *mask, HdlToken token)
{
    static const char *words[] = {"if", "else", "for", "foreach", "forever", "repeat", "while", "do", "wait",
        "return", "break", "continue", "disable", "assign", "deassign", "force", "release", "initial", "final",
        "always", "always_comb", "always_ff", "always_latch", "assert", "assume", "cover", "restrict", "expect",
        "posedge", "negedge", "edge", "iff", "or", "and", "not", "xor", "xnor", "nand", "nor", "buf",
        "bufif0", "bufif1", "notif0", "notif1", "pmos", "nmos", "cmos", "tran", "rtran", "pullup", "pulldown",
        "rpmos", "rnmos", "rcmos", "tranif0", "tranif1", "rtranif0", "rtranif1",
        "new", "null", "unique", "unique0", "priority", "default", "automatic", "static", "virtual",
        "local", "protected", "extern", "pure", "import", "export", "typedef", "input", "output", "inout", "ref",
        "const", "var", "wire", "tri", "reg", "logic", "bit", "byte", "shortint", "int", "longint", "integer",
        "time", "shortreal", "real", "realtime", "string", "event", "chandle", "void", "signed", "unsigned",
        "struct", "union", "enum", "genvar", "parameter", "localparam", "specparam", "modport", "rand", "randc",
        "constraint", "soft", "solve", "before", "inside", "dist", "with", "throughout", "within", "intersect",
        "first_match", "strong", "weak", "accept_on", "reject_on", "sync_accept_on", "sync_reject_on",
        "s_always", "s_eventually", "s_nexttime", "s_until", "s_until_with", "eventually", "nexttime", "until", "until_with"};
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++)
        if (hdl_is(mask, token, words[i]))
            return 1;
    for (size_t i = 0; i < HDL_KINDS; i++)
        if (hdl_is(mask, token, hdl_kinds[i].open) || hdl_is(mask, token, hdl_kinds[i].close))
            return 1;
    return hdl_is(mask, token, "join_any") || hdl_is(mask, token, "join_none");
}

/* EN: Validate token as an identifier/system task in mask; escaped names keep punctuation and omit the leading escape in results.
 * RU: Проверяет token как идентификатор/системную задачу в mask; экранированные имена сохраняют пунктуацию без начального escape в результате. */
static int hdl_call_identifier(const char *mask, HdlToken token)
{
    if (!token.word || token.last - token.first > 1024)
        return 0;
    if (token.escaped)
        return token.last > token.first + 1;
    uint32_t code;
    size_t width = insight_identifier_decode(mask, token.last, token.first, &code);
    return width && (code == '$' || (insight_identifier_flags(code) & 1));
}

/* EN: Test the single non-word token against punctuation ch in mask.
 * RU: Сравнивает одиночный несловесный token с пунктуацией ch в mask. */
static int hdl_call_punct(const char *mask, HdlToken token, char ch)
{
    return !token.word && !token.barrier && token.last == token.first + 1 && mask[token.first] == ch;
}

/* EN: Identify control constructs whose next parenthesis closes into a statement body.
 * RU: Определяет управляющие конструкции, после ближайших круглых скобок которых начинается оператор. */
static int hdl_call_control(const char *mask, HdlToken token)
{
    return hdl_is(mask, token, "if") || hdl_is(mask, token, "for") || hdl_is(mask, token, "foreach") ||
        hdl_is(mask, token, "while") || hdl_is(mask, token, "repeat") || hdl_is(mask, token, "wait") ||
        hdl_is(mask, token, "case") || hdl_is(mask, token, "casex") || hdl_is(mask, token, "casez") ||
        hdl_is(mask, token, "assert") || hdl_is(mask, token, "assume") || hdl_is(mask, token, "cover") ||
        hdl_is(mask, token, "expect");
}

/* EN: Identify a declaration header keyword token in mask; assertion property/sequence uses do not start headers.
 * RU: Определяет ключевое слово заголовка token в mask; property/sequence после assertion не начинают заголовок. */
static int hdl_call_header(const char *mask, HdlToken token, HdlToken previous)
{
    if ((hdl_is(mask, token, "property") || hdl_is(mask, token, "sequence")) &&
        (hdl_is(mask, previous, "assert") || hdl_is(mask, previous, "assume") ||
         hdl_is(mask, previous, "cover") || hdl_is(mask, previous, "restrict")))
        return 0;
    for (size_t i = 0; i < HDL_KINDS; i++)
        if (hdl_kinds[i].header && hdl_is(mask, token, hdl_kinds[i].open))
            return 1;
    return 0;
}

/* EN: Recognize any HDL closing keyword in mask/token, allowing a following procedural statement.
 * RU: Распознаёт любое завершающее слово HDL в mask/token, разрешая следующий процедурный оператор. */
static int hdl_call_end(const char *mask, HdlToken token)
{
    for (size_t i = 0; i < HDL_KINDS; i++)
        if (hdl_is(mask, token, hdl_kinds[i].close))
            return 1;
    return hdl_is(mask, token, "join_any") || hdl_is(mask, token, "join_none");
}

/* EN: Finish a numeric delay token from at in mask/end, including fractions/exponents/base/time suffixes; no whitespace is consumed.
 * RU: Завершает числовую задержку от at в mask/end, включая дробь/экспоненту/основание/единицы времени; пробелы не поглощает. */
static size_t hdl_call_delay_end(const char *mask, size_t end, size_t at)
{
    while (at < end)
    {
        unsigned char ch = (unsigned char)mask[at];
        int letter = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        int exponent_sign = (ch == '+' || ch == '-') && at && (mask[at - 1] == 'e' || mask[at - 1] == 'E');
        if (!letter && !(ch >= '0' && ch <= '9') && ch != '_' && ch != '.' && ch != '\'' && !exponent_sign)
            break;
        at++;
    }
    return at;
}
