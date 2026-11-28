/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify real source masks, bounded/cancellable call collection and original UTF-8/line coordinates for HDL and existing languages.
 * RU: Проверяет настоящие маски, ограниченный/отменяемый сбор вызовов и исходные UTF-8/строчные координаты HDL и прежних языков. */
#include "../desktop/call_scan.h"
#include <string.h>

/* EN: Mask source for dialect, collect optionally query-filtered calls, and compare exact source spans/names to expected.
 * RU: Маскирует source для dialect, собирает вызовы по необязательному query и сравнивает точные диапазоны/имена с expected. */
static void check(const gchar *source, InsightCodeDialect dialect, const gchar *query, const gchar *expected)
{
    GError *error = NULL;
    gchar *mask = insight_source_code_mask(source, strlen(source), dialect, &error);
    g_assert_no_error(error);
    gboolean limited = TRUE;
    GArray *sites = insight_call_scan_mask(mask, strlen(source), dialect, 0, strlen(source), query,
        32, NULL, &limited, &error);
    g_assert_no_error(error);
    g_assert_nonnull(sites);
    g_assert_false(limited);
    gchar **names = *expected ? g_strsplit(expected, ",", -1) : g_new0(gchar *, 1);
    g_assert_cmpuint(sites->len, ==, g_strv_length(names));
    for (guint n = 0; n < sites->len; n++)
    {
        InsightOccurrence hit = g_array_index(sites, InsightOccurrence, n);
        gchar *name = g_strndup(source + hit.start, hit.end - hit.start);
        g_assert_cmpstr(name, ==, names[n]);
        const gchar *line = source;
        gulong number = 1;
        for (gsize at = 0; at < hit.start; at++)
        {
            if (source[at] == '\n' || (source[at] == '\r' && source[at + 1] != '\n'))
            {
                line = source + at + 1;
                number++;
            }
        }
        g_assert_cmpuint(hit.line, ==, number);
        g_assert_cmpuint(hit.column, ==, source + hit.start - line);
        if (n)
            g_assert_cmpuint(hit.start, >, g_array_index(sites, InsightOccurrence, n - 1).end);
        g_free(name);
    }
    g_strfreev(names);
    g_array_unref(sites);
    g_free(mask);
}

/* EN: Exercise clipping, exact-capacity completion, cancellation, bounds and nesting errors without changing mask.
 * RU: Проверяет усечение, точное заполнение лимита, отмену, ошибки границ и вложенности без изменения mask. */
static void limits(void)
{
    const gchar *mask = "task t; pulse; pulse(); other(); endtask";
    GError *error = NULL;
    gboolean limited = FALSE;
    GArray *sites = insight_call_scan_mask(mask, strlen(mask), INSIGHT_CODE_VERILOG, 0, strlen(mask),
        "pulse", 1, NULL, &limited, &error);
    g_assert_no_error(error);
    g_assert_nonnull(sites);
    g_assert_true(limited);
    g_assert_cmpuint(sites->len, ==, 1);
    g_array_unref(sites);
    sites = insight_call_scan_mask(mask, strlen(mask), INSIGHT_CODE_VERILOG, 0, strlen(mask),
        "pulse", 2, NULL, &limited, &error);
    g_assert_no_error(error);
    g_assert_false(limited);
    g_assert_cmpuint(sites->len, ==, 2);
    g_array_unref(sites);
    GCancellable *cancel = g_cancellable_new();
    g_cancellable_cancel(cancel);
    sites = insight_call_scan_mask(mask, strlen(mask), INSIGHT_CODE_VERILOG, 0, strlen(mask),
        NULL, 2, cancel, &limited, &error);
    g_assert_null(sites);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    g_clear_error(&error);
    g_object_unref(cancel);
    sites = insight_call_scan_mask(mask, strlen(mask), INSIGHT_CODE_VERILOG, 4, 2,
        NULL, 2, NULL, &limited, &error);
    g_assert_null(sites);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);
    sites = insight_call_scan_mask(mask, strlen(mask), INSIGHT_CODE_VERILOG, 0, strlen(mask),
        NULL, 0, NULL, &limited, &error);
    g_assert_null(sites);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);
    gchar deep[300];
    memset(deep, '(', sizeof deep);
    sites = insight_call_scan_mask(deep, sizeof deep, INSIGHT_CODE_VERILOG, 0, sizeof deep,
        NULL, 2, NULL, &limited, &error);
    g_assert_null(sites);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_clear_error(&error);
}

/* EN: Run masked HDL and generic-language call regressions, then bounded/error checks; return zero only on exact matches.
 * RU: Выполняет проверки маскированных HDL и прежних языков, затем ограничений/ошибок; ноль только при точных совпадениях. */
int main(void)
{
    check("module M;\r\n task t;\r\n // комментарий fake();\r\n string s=\"fake() pulse; endtask\";\r\n"
        " /* fake(); */ pulse; obj.pulse(); $display(\"ignored()\");\r\n endtask\r\nendmodule\r\n",
        INSIGHT_CODE_VERILOG, NULL, "pulse,pulse,$display");
    check("task t;\r pulse;\n pulse();\r\n Pulse();\r $finish; endtask", INSIGHT_CODE_VERILOG, "pulse", "pulse,pulse");
    check("task t; \\odd.name (); pkg::\\odd.name ; endtask", INSIGHT_CODE_VERILOG, "\\odd.name", "odd.name,odd.name");
    check("task t; \u0438\u043c\u044f();\r\n $display(\"текст\"); endtask", INSIGHT_CODE_VERILOG, NULL, "имя,$display");
    check("`define BAD fake(); \\\n ghost;\nmodule M; initial real_call(`FLAG); endmodule", INSIGHT_CODE_VERILOG, NULL, "real_call");
    check("module M; child u(.named(actual())); initial begin assert(check_it()) pass; else fail; end endmodule",
        INSIGHT_CODE_VERILOG, NULL, "actual,check_it,pass,fail");
    check("// fake()\r\nreturn outer(inner(\"ignored()\")); if (x) next();", INSIGHT_CODE_C, NULL, "outer,inner,next");
    check("# fake()\nvalue = outer(inner('ignored()'))\n", INSIGHT_CODE_PYTHON, NULL, "outer,inner");
    check("-- fake()\nreturn outer(inner([[ignored()]]))\n", INSIGHT_CODE_LUA, NULL, "outer,inner");
    limits();
    g_print("Shared call scan: actual masks, HDL bare/scoped/system/escaped/Unicode calls, byte/CRLF coordinates, C/Python/Lua, limits, cancellation and nesting errors passed\n");
    return 0;
}
