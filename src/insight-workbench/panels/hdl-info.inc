/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Present HDL definition sizes using the exact lexical ranges used by symbol edits and function selection.
 * RU: Показывает размеры определений HDL по тем же лексическим диапазонам, что используются для правок символов и выделения функций. */

/* EN: Append parser-name-checked HDL size metrics for info from text/filetype to description; non-HDL or incomplete input adds nothing.
 * RU: Добавляет размеры HDL для info из text/filetype в description с проверкой имени парсера; иной язык/неполный ввод ничего не добавляет. */
static void info_hdl_metrics(SymbolInfo *info, GeanyFiletype *filetype, const gchar *text,
    const gchar *kind, GString *description)
{
    InsightCodeDialect dialect;
    if (!text || !info->line || !structural_dialect(filetype, &dialect) || dialect != INSIGHT_CODE_VERILOG)
        return;
    ScintillaObject *code = SCINTILLA(info->code);
    if (info->line > (gulong)sci_get_line_count(code))
        return;
    gsize length = strlen(text);
    gchar *mask = insight_source_code_mask(text, length, dialect, NULL);
    size_t start = sci_get_position_from_line(code, info->line - 1), body = 0, end = 0;
    if (mask && insight_verilog_definition(mask, length, start, info->name, NULL, &body, &end) == 1 && end > start)
    {
        gulong last = (gulong)sci_get_line_from_position(code, end - 1) + 1;
        const gchar *key = !strcmp(kind, "f") || !strcmp(kind, "t") ?
            "\nFunction size (lines): %lu (range %lu-%lu; lexical body)" :
            "\nDefinition size (lines): %lu (range %lu-%lu; lexical body)";
        gchar *metrics = insight_i18n_printf(key, last - info->line + 1, info->line, last);
        g_string_append(description, metrics);
        g_free(metrics);
    }
    g_free(mask);
}
