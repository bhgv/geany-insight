/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify parser-supplied HDL declarations and atomically store call positions, owners and qualification hints.
 * RU: Проверяет HDL-объявления парсера и атомарно сохраняет позиции вызовов, владельцев и подсказки квалификации. */
typedef struct {
    gchar *id;
    gsize body, end;
} HdlOwner;

/* EN: Return an owned stable identity for path/name/scope/line; no source reads or semantic identity are implied.
 * RU: Возвращает собственный устойчивый ID для path/name/scope/line; чтение исходника и семантическая идентичность не подразумеваются. */
gchar *insight_hdl_function_id(const gchar *path, const gchar *name, const gchar *scope, gulong line)
{
    gchar *raw = g_strdup_printf("%zu:%s:%zu:%s:%zu:%s:%lu", strlen(path), path,
        strlen(name), name, scope ? strlen(scope) : 0, scope ? scope : "", line);
    gchar *digest = g_compute_checksum_for_string(G_CHECKSUM_SHA256, raw, -1);
    gchar *id = g_strconcat("hdl:", digest, NULL);
    g_free(digest);
    g_free(raw);
    return id;
}

/* EN: Normalize scope by replacing :: with dots and removing whitespace; return owned lexical scope text.
 * RU: Нормализует scope, заменяя :: точками и удаляя пробелы; возвращает собственный текст лексической области. */
static gchar *hdl_scope(const gchar *scope)
{
    GString *out = g_string_new(NULL);
    for (const gchar *at = scope ? scope : ""; *at; at++)
    {
        if (at[0] == ':' && at[1] == ':')
        {
            g_string_append_c(out, '.');
            at++;
        }
        else if (!g_ascii_isspace(*at))
            g_string_append_c(out, *at);
    }
    return g_string_free(out, FALSE);
}

/* EN: Extract a bounded qualification hint immediately before first in mask; dots remain unresolved receiver accesses.
 * RU: Извлекает ограниченную квалификацию перед first в mask; точки остаются неразрешёнными обращениями через получателя. */
static gchar *hdl_qualifier(const gchar *mask, gsize first)
{
    gsize at = first;
    if (at && mask[at - 1] == '\\')
        at--;
    while (at && (mask[at - 1] == ' ' || mask[at - 1] == '\t'))
        at--;
    if (at && mask[at - 1] == '.')
        return g_strdup("member");
    if (at < 2 || mask[at - 1] != ':' || mask[at - 2] != ':')
        return g_strdup("");
    GString *scope = g_string_new(NULL);
    while (at >= 2 && mask[at - 1] == ':' && mask[at - 2] == ':' && first - at < 1024)
    {
        at -= 2;
        while (at && (mask[at - 1] == ' ' || mask[at - 1] == '\t'))
            at--;
        gsize end = at;
        while (at && first - at < 1024)
        {
            guchar ch = mask[at - 1];
            if (!(g_ascii_isalnum(ch) || ch == '_' || ch == '$' || ch >= 0x80))
                break;
            at--;
        }
        if (at == end)
            break;
        if (scope->len)
            g_string_prepend_c(scope, '.');
        g_string_prepend_len(scope, mask + at, end - at);
        while (at && (mask[at - 1] == ' ' || mask[at - 1] == '\t'))
            at--;
    }
    gchar *hint = g_strconcat("scope:", scope->str, NULL);
    g_string_free(scope, TRUE);
    return hint;
}

/* EN: Atomically replace path's calls from UTF-8 source/functions/count; cancel/error leave the previous index unchanged.
 * RU: Атомарно заменяет вызовы path из UTF-8 source/functions/count; cancel/error оставляют прежний индекс неизменным. */
gboolean insight_hdl_calls_update(InsightIndex *index, const gchar *path, const gchar *source,
    const InsightHdlFunction *functions, gsize count, GCancellable *cancel, GError **error)
{
    gsize length = source ? strlen(source) : 0;
    if (!index || !path || !*path || !source || length > 2u * 1024u * 1024u ||
        count > 4096 || (count && !functions) || !g_utf8_validate(source, length, NULL))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Invalid HDL call snapshot");
        return FALSE;
    }
    gchar *mask = insight_source_code_mask(source, length, INSIGHT_CODE_VERILOG, error);
    gboolean limited = FALSE;
    GArray *sites = mask ? insight_call_scan_mask(mask, length, INSIGHT_CODE_VERILOG, 0, length,
        NULL, 32000, cancel, &limited, error) : NULL;
    if (!sites || limited)
    {
        if (sites)
            g_array_unref(sites);
        g_free(mask);
        if (limited)
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "HDL call snapshot limit reached");
        return FALSE;
    }
    GArray *lines = g_array_new(FALSE, FALSE, sizeof(gsize));
    gsize zero = 0;
    g_array_append_val(lines, zero);
    for (gsize at = 0; at < length; at++)
        if (source[at] == '\n' || (source[at] == '\r' && (at + 1 == length || source[at + 1] != '\n')))
        {
            gsize next = at + 1;
            g_array_append_val(lines, next);
        }
    GArray *owners = g_array_new(FALSE, FALSE, sizeof(HdlOwner));
    GArray *rows = g_array_new(FALSE, FALSE, sizeof(InsightSymbol));
    GPtrArray *owned = g_ptr_array_new_with_free_func(g_free);
    GHashTable *identities = g_hash_table_new(g_str_hash, g_str_equal);
    for (gsize n = 0; n < count; n++)
    {
        const InsightHdlFunction *f = functions + n;
        if (!f->name || !f->line || f->line > lines->len)
            continue;
        HdlOwner owner = {NULL, 0, 0};
        gsize start = g_array_index(lines, gsize, f->line - 1);
        if (insight_verilog_definition(mask, length, start, f->name, NULL, &owner.body, &owner.end) != 1)
            continue;
        owner.id = insight_hdl_function_id(path, f->name, f->scope, f->line);
        if (g_hash_table_contains(identities, owner.id))
        {
            g_free(owner.id);
            continue;
        }
        g_hash_table_add(identities, owner.id);
        g_ptr_array_add(owned, owner.id);
        g_array_append_val(owners, owner);
        InsightSymbol row = {owner.id, path, f->scope, "@hdlfunc", f->line,
            f->name, f->signature ? f->signature : "", ""};
        g_array_append_val(rows, row);
    }
    g_hash_table_unref(identities);
    for (guint n = 0; n < sites->len; n++)
    {
        InsightOccurrence hit = g_array_index(sites, InsightOccurrence, n);
        const HdlOwner *best = NULL;
        for (guint k = 0; k < owners->len; k++)
        {
            const HdlOwner *owner = &g_array_index(owners, HdlOwner, k);
            if (owner->body <= hit.start && hit.end <= owner->end && (!best || owner->end - owner->body < best->end - best->body))
                best = owner;
        }
        gchar *name = g_strndup(source + hit.start, hit.end - hit.start);
        gchar *positions = g_strdup_printf("%zu:%zu:%lu", hit.start, hit.end,
            (gulong)g_utf8_strlen(source + hit.start - hit.column, hit.column) + 1);
        gsize end = hit.start;
        while (end < length && source[end] != '\r' && source[end] != '\n' && end - hit.start < 480)
            end++;
        while (end < length && ((guchar)source[end] & 0xc0) == 0x80)
            end++;
        gsize begin = hit.start - MIN(hit.column, 320);
        while (((guchar)source[begin] & 0xc0) == 0x80)
            begin++;
        gchar *snippet = g_strstrip(g_strndup(source + begin, end - begin));
        gchar *hint = hdl_qualifier(mask, hit.start);
        g_ptr_array_add(owned, name);
        g_ptr_array_add(owned, positions);
        g_ptr_array_add(owned, snippet);
        g_ptr_array_add(owned, hint);
        InsightSymbol row = {name, path, best ? best->id : "", "@call", hit.line, positions, snippet, hint};
        g_array_append_val(rows, row);
    }
    gchar *digest = g_compute_checksum_for_string(G_CHECKSUM_SHA256, source, -1);
    InsightSymbol coverage = {"@file", path, "", "@file", 1, "", "hdlgraph2", digest};
    g_array_append_val(rows, coverage);
    gboolean ok = (!cancel || !g_cancellable_set_error_if_cancelled(cancel, error)) &&
        insight_index_update(index, path, (InsightSymbol *)rows->data, rows->len);
    g_free(digest);
    g_ptr_array_unref(owned);
    g_array_unref(rows);
    g_array_unref(owners);
    g_array_unref(lines);
    g_array_unref(sites);
    g_free(mask);
    return ok;
}
