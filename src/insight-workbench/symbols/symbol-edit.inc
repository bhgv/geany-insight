/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Resolve fresh definition ranges and dispatch guarded symbol editing for all supported structural languages.
 * RU: Находит актуальные определения и вызывает защищённое редактирование символов поддерживаемых структурных языков. */
/* EN: Resolve doc's fresh standalone definition into first/last; optional name/line select an outline symbol; FALSE on refusal.
 * RU: Находит актуальное отдельное определение doc в first/last; name/line необязательно задают символ списка; FALSE при отказе. */
static gboolean symbol_text_range(GeanyDocument *doc, const gchar *name, gulong line, gint *first, gint *last)
{
    InsightCodeDialect hdl_dialect;
    if (structural_dialect(doc->file_type, &hdl_dialect) && hdl_dialect==INSIGHT_CODE_VERILOG)
        return hdl_symbol_text_range(doc, name, line, first, last);
    ScintillaObject *sci = doc->editor->sci;
    gint length = sci_get_length(sci);
    InsightCodeDialect dialect;
    if (length>2*1024*1024 || !source_dialect(doc->file_type, &dialect) ||
    sci_get_selection_mode(sci)!=SC_SEL_STREAM || SSM(sci, SCI_GETSELECTIONS, 0, 0)!=1 ||
    SSM(sci, SCI_GETSELECTIONNCARETVIRTUALSPACE, 0, 0) || SSM(sci, SCI_GETSELECTIONNANCHORVIRTUALSPACE, 0, 0)) return FALSE;
    document_update_tags(doc);
    if (!doc->tm_file || !doc->tm_file->tags_array) return FALSE;
    gchar *text = sci_get_contents(sci, length+1);
    if (!text || strlen(text)!=(gsize)length || !g_utf8_validate(text, length, NULL))
    {
        g_free(text);
        return FALSE;
    }
    gchar *mask = insight_source_code_mask(text, length, dialect, NULL);
    if (!mask)
    {
        g_free(text);
        return FALSE;
    }
    size_t begin = sci_get_selection_start(sci), end = sci_get_selection_end(sci), best = SIZE_MAX;
    for (guint i = 0; i<doc->tm_file->tags_array->len; i++)
    {
        TMTag *tag = g_ptr_array_index(doc->tm_file->tags_array, i);
        if (!tag) continue;
        const gchar *nominal = tag->type&tm_tag_class_t?"class":tag->type&tm_tag_struct_t?"struct":tag->type&tm_tag_union_t?"union":tag->type&tm_tag_enum_t?"enum":tag->type&tm_tag_namespace_t?"namespace":tag->type&tm_tag_interface_t?"interface":NULL;
        if ((!function_tag(tag)&&!nominal) || !tag->line || !tag->name || !*tag->name || tag->line>(gulong)sci_get_line_count(sci) ||
     (name && (line!=tag->line || strcmp(name, tag->name)))) continue;
        size_t start = sci_get_position_from_line(sci, tag->line-1), body = 0, finish = 0;
        if (!name && start>begin) continue;
        if ((nominal ? insight_nominal_range(text, mask, length, start, tag->name, nominal, function_style(dialect), &body, &finish) : insight_function_range(text, mask, length, start, function_style(dialect), &body, &finish))!=1 || finish<=start) continue;
        if (!name && (end>finish || (begin==end && begin>=finish))) continue;
        /* Confirm the parser's name before the first body. Reject another
   * declaration/block on that line rather than duplicating neighboring code. */
  gboolean named = nominal!=NULL, unsafe = FALSE;
        gsize size = strlen(tag->name);
        for (size_t at = start; !nominal&&at<body; at++)
        {
            if (mask[at]=='(' || mask[at]=='[')
            {
                size_t a = 0, b = 0;
                if (insight_select_match(mask, length, at, &a, &b)!=1 || b>body)
                {
                    unsafe = TRUE;
                    break;
                }
                at = b-1;
                continue;
            }
            if (mask[at]==';' || mask[at]=='}' ||
      (mask[at]=='{' && !(function_style(dialect)==INSIGHT_FUNCTION_BRACES && at+1==body)))
            {
                unsafe = TRUE;
                break;
            }
            if (at+size<body && !memcmp(mask+at, tag->name, size) &&
      (at==start || !(g_ascii_isalnum(mask[at-1]) || mask[at-1]=='_' || (guchar)mask[at-1]>=128)))
            {
                size_t after = at+size;
                while (after<body && g_ascii_isspace(mask[after])) after++;
                if (after<body && mask[after]=='(') named = TRUE;
            }
        }
        if (unsafe || !named) continue;
        gint final_line = sci_get_line_from_position(sci, finish-1);
        size_t complete = final_line+1<sci_get_line_count(sci) ? (size_t)sci_get_position_from_line(sci, final_line+1) : (size_t)length;
        if (nominal&&function_style(dialect)==INSIGHT_FUNCTION_BRACES)
        {
            size_t at = finish;
            while (at<complete&&(mask[at]==' '||mask[at]=='\t')) at++;
            gboolean terminated = at<complete&&mask[at]==';';
            if (terminated) finish = at+1;
            if (!terminated&&strcmp(nominal, "namespace")&&(!g_strcmp0(doc->file_type->name, "C")||!g_strcmp0(doc->file_type->name, "C++"))) continue;
        }
        for (size_t at = finish; at<complete; at++) if (!g_ascii_isspace(mask[at]))
        {
            unsafe = TRUE;
            break;
        }
        if (unsafe || complete-start>1024*1024 || finish-start>=best) continue;
        best = finish-start;
        *first = start;
        *last = complete;
    }
    g_free(mask);
    g_free(text);
    return best!=SIZE_MAX;
}
/* EN: Run command for doc's current definition or explicit name/line after write/range checks.
 * RU: Выполняет command для текущего определения doc либо явных name/line после проверки записи и диапазона. */
static void symbol_text_edit(GeanyDocument *doc, const gchar *name, gulong line, guint command)
{
    if (!doc || !doc->is_valid) return;
    ScintillaObject *sci = doc->editor->sci;
    if (command && (doc->readonly || SSM(sci, SCI_GETREADONLY, 0, 0)))
    {
        ui_set_statusbar(TRUE, "Symbol editing requires a writable document");
        return;
    }
    gint first = 0, last = 0;
    if (!symbol_text_range(doc, name, line, &first, &last))
    {
        ui_set_statusbar(TRUE, "Symbol operation requires a complete standalone function or supported nominal definition (up to 1 MiB)");
        return;
    }
    insight_symbol_edit_range(doc->id, first, last, command);
}
/* EN: Apply symbol action to the current document without writing files.
 * RU: Применяет действие action к символу текущего документа без записи файлов. */
void insight_workbench_symbol_edit(guint action)
{
    symbol_text_edit(document_get_current(), NULL, 0, action);
}
/* EN: Dispatch menu item's symbol edit action data for the current source; item is unused.
 * RU: Выполняет действие редактирования data из меню для текущего исходника; item не используется. */
static void symbol_text_command(GtkMenuItem *item, gpointer data)
{
    (void)item;
    symbol_text_edit(document_get_current(), NULL, 0, GPOINTER_TO_UINT(data));
}
/* EN: Resolve the selected row in the live local outline view and apply command after fresh parser verification.
 * RU: Находит выбранную строку действующего локального списка view и применяет command после свежей проверки парсером. */
static void symbol_text_from_outline(GtkTreeView *view, guint command)
{
    GeanyDocument *doc = document_get_current();
    if (GTK_WIDGET(view)!=wb.local_view || !gtk_widget_get_sensitive(GTK_WIDGET(view)) || !doc || doc->id!=wb.local_doc_id) return;
    GtkTreeModel *model;
    GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(view), &model, &iter)) return;
    gchar *name = NULL;
    gulong line = 0;
    gtk_tree_model_get(model, &iter, SYMBOL_NAME, &name, SYMBOL_LINE, &line, -1);
    if (line && name) symbol_text_edit(doc, name, line, command);
    g_free(name);
}
