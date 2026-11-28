/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify persisted HDL ownership, scope/name candidate resolution, ambiguous receivers, source locations and atomic cancellation.
 * RU: Проверяет сохраняемых владельцев HDL, кандидатов областей/имён, неоднозначных получателей, позиции и атомарную отмену. */
#include "../desktop/hdl_calls.h"
#include <string.h>
#include <stdlib.h>
static const gchar *a =
    "package P;\n"
    "function int leaf; leaf=1; endfunction\n"
    "function int run;\n"
    " run=leaf();\n"
    " pulse;\n"
    "endfunction\n"
    "task pulse;\n"
    " run();\n"
    "endtask\n"
    "endpackage\n";
static const gchar *b =
    "package Q;\n"
    "function int leaf; leaf=2; endfunction\n"
    "function int client;\n"
    " client=P :: run();\n"
    " obj.leaf();\n"
    " missing();\n"
    "endfunction\n"
    "endpackage\n"
    "module Top;\n"
    "initial P::run();\n"
    "endmodule\n";

/* EN: Query owner/direction from index, require total/count and return owned retained branch rows for inspection.
 * RU: Запрашивает owner/direction из index, проверяет total/count и возвращает собственные строки ветки для проверки. */
static GPtrArray *branch(InsightIndex *index, const gchar *owner, gboolean direction, guint count)
{
    GError *error = NULL;
    gsize total = 0;
    GPtrArray *rows = insight_hdl_calls_branch(index, owner, direction, 200, &total, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(rows);
    g_assert_cmpuint(rows->len, ==, count);
    g_assert_cmpuint(total, ==, count);
    return rows;
}

/* EN: Find a borrowed row with name in rows; absence fails the test.
 * RU: Находит заимствованную строку с name в rows; отсутствие завершает тест. */
static const InsightSymbol *named(GPtrArray *rows, const gchar *name)
{
    for (guint n = 0; n < rows->len; n++)
    {
        const InsightSymbol *row = g_ptr_array_index(rows, n);
        if (!strcmp(row->name, name))
            return row;
    }
    g_error("Missing call %s", name);
    return NULL;
}

/* EN: Exercise real masks/ranges and immutable branch queries, including inherited owner metadata after serialization round trip.
 * RU: Проверяет настоящие маски/диапазоны и неизменяемые ветки, включая владельцев после сериализации/восстановления. */
int main(void)
{
    InsightIndex *index = insight_index_new();
    InsightHdlFunction fa[] = {{"leaf", "P", "()", 2}, {"run", "P", "()", 3}, {"pulse", "P", "", 7}, {"run", "P", "()", 3}};
    InsightHdlFunction fb[] = {{"leaf", "Q", "()", 2}, {"client", "Q", "()", 3}};
    GError *error = NULL;
    g_assert_true(insight_hdl_calls_update(index, "/a.sv", a, fa, G_N_ELEMENTS(fa), NULL, &error));
    g_assert_no_error(error);
    g_assert_true(insight_hdl_calls_update(index, "/b.inc", b, fb, G_N_ELEMENTS(fb), NULL, &error));
    g_assert_no_error(error);
    gchar *run = insight_hdl_function_id("/a.sv", "run", "P", 3);
    gchar *pulse = insight_hdl_function_id("/a.sv", "pulse", "P", 7);
    gchar *leaf = insight_hdl_function_id("/a.sv", "leaf", "P", 2);
    gchar *client = insight_hdl_function_id("/b.inc", "client", "Q", 3);
    GPtrArray *rows = branch(index, run, FALSE, 2);
    g_assert_cmpstr(named(rows, "leaf")->scope, ==, leaf);
    g_assert_cmpstr(named(rows, "pulse")->scope, ==, pulse);
    g_ptr_array_unref(rows);
    rows = branch(index, pulse, FALSE, 1);
    g_assert_cmpstr(named(rows, "run")->scope, ==, run);
    g_ptr_array_unref(rows);
    rows = branch(index, client, FALSE, 3);
    g_assert_cmpstr(named(rows, "run")->scope, ==, run);
    g_assert_cmpstr(named(rows, "leaf")->kind, ==, "@hdlampiguous");
    g_assert_cmpstr(named(rows, "leaf")->scope, ==, "");
    g_assert_cmpstr(named(rows, "missing")->kind, ==, "@hdlunknown");
    g_ptr_array_unref(rows);
    rows = branch(index, run, TRUE, 3);
    guint outside = 0;
    for (guint n = 0; n < rows->len; n++)
    {
        const InsightSymbol *site = g_ptr_array_index(rows, n);
        if (!*site->type)
            outside++;
        gchar **position = g_strsplit(site->signature, ":", 3);
        g_assert_cmpuint(g_strv_length(position), ==, 3);
        gsize start = g_ascii_strtoull(position[0], NULL, 10);
        gsize end = g_ascii_strtoull(position[1], NULL, 10);
        const gchar *source = !strcmp(site->path, "/a.sv") ? a : b;
        g_assert_cmpmem(source + start, end - start, "run", 3);
        g_strfreev(position);
    }
    g_assert_cmpuint(outside, ==, 1);
    g_ptr_array_unref(rows);
    gsize total = 0;
    rows = insight_hdl_calls_branch(index, run, TRUE, 1, &total, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpuint(total, ==, 3);
    g_assert_cmpuint(rows->len, ==, 1);
    g_ptr_array_unref(rows);
    const gchar *prototype = "class C;\nextern function int proto();\nfunction int broken;\n x();\nendclass\n";
    InsightHdlFunction fc[] = {{"proto", "C", "()", 2}, {"broken", "C", "", 3}};
    g_assert_true(insight_hdl_calls_update(index, "/proto.sv", prototype, fc, 2, NULL, &error));
    g_assert_cmpuint(insight_index_query(index, "hdl:", FALSE, NULL, "@hdlfunc", "/proto.sv", 0, NULL, 0), ==, 0);
    gsize before = insight_index_count(index);
    GCancellable *cancel = g_cancellable_new();
    g_cancellable_cancel(cancel);
    g_assert_false(insight_hdl_calls_update(index, "/a.sv", "", NULL, 0, cancel, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    g_clear_error(&error);
    g_assert_cmpuint(insight_index_count(index), ==, before);
    g_assert_null(insight_hdl_calls_branch(index, run, FALSE, 10, &total, cancel, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    g_clear_error(&error);
    g_object_unref(cancel);
    unsigned char *bytes = NULL;
    size_t size = 0;
    g_assert_true(insight_index_serialize(index, "/", &bytes, &size));
    char *root = NULL;
    InsightIndex *restored = insight_index_deserialize(bytes, size, &root);
    g_assert_nonnull(restored);
    rows = branch(restored, run, TRUE, 3);
    g_ptr_array_unref(rows);
    free(bytes);
    free(root);
    insight_index_free(restored);
    insight_index_free(index);
    g_free(run);
    g_free(pulse);
    g_free(leaf);
    g_free(client);
    g_print("HDL call graph: verified owners, scoped/bare/recursive calls, ambiguous receivers, outside bodies, exact positions, limits, atomic cancellation and persisted metadata passed\n");
    return 0;
}
