/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Adapt shared HDL/C-style call scanning into cancellable bounded occurrence arrays without touching source files.
 * RU: Преобразует общий поиск вызовов HDL/C-подобных языков в отменяемые ограниченные массивы без изменения исходных файлов. */
#include "call_scan.h"
#include "../core/structure_select.h"
#include <string.h>
typedef struct {
    const gchar *mask, *query;
    gsize length, line_at, line_start;
    gulong line;
    guint limit;
    gboolean limited;
    GCancellable *cancel;
    GArray *sites;
} CallScan;

/* EN: Append matching first/last occurrence to scan data, preserving coordinates; return zero for cancellation or one extra match.
 * RU: Добавляет совпавший вызов first/last в data, сохраняя координаты; ноль при отмене либо одном лишнем совпадении. */
static int call_visit(size_t first, size_t last, void *data)
{
    CallScan *scan = data;
    if (scan->cancel && g_cancellable_is_cancelled(scan->cancel))
        return 0;
    if (scan->query && (strlen(scan->query) != last - first || memcmp(scan->mask + first, scan->query, last - first)))
        return 1;
    if (scan->sites->len == scan->limit)
    {
        scan->limited = TRUE;
        return 0;
    }
    while (scan->line_at < first)
    {
        gchar ch = scan->mask[scan->line_at++];
        if (ch == '\n' || (ch == '\r' && (scan->line_at >= scan->length || scan->mask[scan->line_at] != '\n')))
        {
            scan->line++;
            scan->line_start = scan->line_at;
        }
    }
    InsightOccurrence site = {first, last, scan->line, first - scan->line_start};
    g_array_append_val(scan->sites, site);
    return 1;
}

/* EN: Collect calls from mask/length in begin/end for dialect, optionally matching query; limit caps owned result rows.
 * cancel stops work, limited reports clipping, error reports bad input/nesting/cancellation. No parsing or I/O is implicit.
 * RU: Собирает вызовы mask/length в begin/end для dialect, необязательно по query; limit ограничивает собственный результат.
 * cancel останавливает работу, limited сообщает усечение, error — неверный ввод/вложенность/отмену. Без неявного парсинга и I/O. */
GArray *insight_call_scan_mask(const gchar *mask, gsize length, InsightCodeDialect dialect,
    gsize begin, gsize end, const gchar *query, guint limit, GCancellable *cancel, gboolean *limited, GError **error)
{
    if (limited)
        *limited = FALSE;
    if (!mask || begin > end || end > length || length > 2u * 1024u * 1024u || !limit || limit > 50000 ||
        dialect < INSIGHT_CODE_C || dialect > INSIGHT_CODE_VERILOG)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Invalid lexical call scan bounds");
        return NULL;
    }
    CallScan scan = {0};
    scan.mask = mask;
    scan.length = length;
    scan.query = query && query[0] == '\\' ? query + 1 : query;
    scan.limit = limit;
    scan.line = 1;
    scan.cancel = cancel;
    scan.sites = g_array_new(FALSE, FALSE, sizeof(InsightOccurrence));
    int status = 0;
    if (!cancel || !g_cancellable_is_cancelled(cancel))
    {
        if (dialect == INSIGHT_CODE_VERILOG)
            status = insight_verilog_calls(mask, length, begin, end, call_visit, &scan);
        else
        {
            size_t cursor = begin, first = 0, last = 0;
            while ((status = insight_next_call(mask, end, &cursor, &first, &last)) == 1)
                if (!call_visit(first, last, &scan))
                    break;
        }
    }
    if (cancel && g_cancellable_set_error_if_cancelled(cancel, error))
    {
        g_array_unref(scan.sites);
        return NULL;
    }
    if (status < 0)
    {
        g_array_unref(scan.sites);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Lexical call nesting limit exceeded");
        return NULL;
    }
    if (limited)
        *limited = scan.limited;
    return scan.sites;
}
