/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Capture parser callable tags into the shared HDL call-index builder without retaining mutable tag pointers.
 * RU: Передаёт вызываемые теги парсера общему построителю HDL-индекса без сохранения изменяемых указателей тегов. */

/* EN: Build HDL call rows in index for path/text from borrowed tags; cancel/error preserve the prior file's index rows.
 * RU: Строит HDL-вызовы в index для path/text из заимствованных tags; cancel/error сохраняют прежние строки файла. */
static gboolean hdl_call_rows(InsightIndex *index, const gchar *path, const gchar *text,
    GPtrArray *tags, GCancellable *cancel, GError **error)
{
    GArray *functions = g_array_new(FALSE, FALSE, sizeof(InsightHdlFunction));
    for (guint n = 0; tags && n < tags->len; n++)
    {
        TMTag *tag = g_ptr_array_index(tags, n);
        if (tag && tag->name && (tag->type & (tm_tag_function_t | tm_tag_method_t)))
        {
            InsightHdlFunction function = {tag->name, tag->scope, tag->arglist, tag->line};
            g_array_append_val(functions, function);
        }
    }
    gboolean ok = insight_hdl_calls_update(index, path, text, (InsightHdlFunction *)functions->data,
        functions->len, cancel, error);
    g_array_unref(functions);
    return ok;
}
