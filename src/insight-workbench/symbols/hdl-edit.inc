/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Resolve fresh parser-confirmed HDL definitions for existing guarded symbol copy/cut/duplicate/paste actions.
 * RU: Находит актуальные определения HDL, подтверждённые парсером, для существующих защищённых действий копирования/вырезания/дублирования/вставки. */

/* EN: Resolve doc's smallest complete HDL definition containing the selection, or explicit name/line from an outline.
 * Return TRUE and first/last whole-line byte offsets on success; malformed, stale, complex or oversized sources are refused.
 * RU: Находит наименьшее полное определение HDL в doc вокруг выделения либо явное name/line из списка символов.
 * TRUE и целые строки first/last в байтах при успехе; неверный, устаревший, сложный или большой исходник отклоняется. */
static gboolean hdl_symbol_text_range(GeanyDocument *doc, const gchar *name, gulong line, gint *first, gint *last)
{
    ScintillaObject *sci = doc->editor->sci;
    gint length = sci_get_length(sci);
    if (length < 0 || length > 2 * 1024 * 1024 || !structural_normal(sci))
        return FALSE;
    document_update_tags(doc);
    if (!doc->tm_file || !doc->tm_file->tags_array)
        return FALSE;
    gchar *text = sci_get_contents(sci, length + 1);
    if (strlen(text) != (gsize)length || !g_utf8_validate(text, length, NULL))
    {
        g_free(text);
        return FALSE;
    }
    gchar *mask = insight_source_code_mask(text, length, INSIGHT_CODE_VERILOG, NULL);
    if (!mask)
    {
        g_free(text);
        return FALSE;
    }
    size_t begin = sci_get_selection_start(sci), end = sci_get_selection_end(sci), best = SIZE_MAX;
    gint lines = sci_get_line_count(sci);
    for (guint i = 0; i < doc->tm_file->tags_array->len; i++)
    {
        TMTag *tag = g_ptr_array_index(doc->tm_file->tags_array, i);
        if (!tag || !tag->name || !*tag->name || !tag->line || tag->line > (gulong)lines ||
            (name && (tag->line != line || strcmp(name, tag->name))))
            continue;
        size_t start = sci_get_position_from_line(sci, tag->line - 1), body = 0, finish = 0;
        if ((!name && start > begin) ||
            insight_verilog_definition(mask, length, start, tag->name, NULL, &body, &finish) != 1 ||
            finish <= start || (!name && (end > finish || (begin == end && begin >= finish))))
            continue;
        gint final_line = sci_get_line_from_position(sci, finish - 1);
        size_t complete = final_line + 1 < lines ?
            (size_t)sci_get_position_from_line(sci, final_line + 1) : (size_t)length;
        gboolean clean = TRUE;
        for (size_t at = finish; at < complete; at++)
            if (!g_ascii_isspace(mask[at]))
                clean = FALSE;
        if (!clean || complete - start > 1024 * 1024 || finish - start >= best)
            continue;
        best = finish - start;
        *first = start;
        *last = complete;
    }
    g_free(mask);
    g_free(text);
    return best != SIZE_MAX;
}
