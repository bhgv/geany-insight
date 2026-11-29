/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise production compiler-bound rename plans across identities, overlays, source spellings and conservative refusals.
 * RU: Проверяет рабочие планы переименования по компилятору: идентичности, буферы, написания и консервативные отказы. */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "../desktop/semantic_rename.h"
#include <glib/gstdio.h>
#include <string.h>
static gchar *root;

/* EN: Create a one-source batch at needle in text using suffix/language and optional readonly; returned batch is owned, disk stays absent.
 * RU: Создаёт собственный пакет одного исходника в needle текста text с suffix/language и readonly; файл на диске не создаётся. */
static InsightRenameBatch *single(const gchar *text, const gchar *needle, const gchar *suffix,
    const gchar *language, gboolean readonly)
{
    gchar *path = g_strconcat(root, "/unit", suffix, NULL);
    const gchar *position = strstr(text, needle);
    g_assert_nonnull(position);
    InsightRenameBatch *batch = insight_rename_batch_new(path, position - text, "renamed_item", root, NULL);
    GError *error = NULL;
    g_assert_true(insight_rename_batch_add(batch, path, text, language, 1, readonly, &error));
    g_assert_no_error(error);
    g_free(path);
    return batch;
}

/* EN: Prepare batch and assert exact count/output substring; releases the batch and fails with useful compiler diagnostics.
 * RU: Готовит batch и проверяет точное число/фрагмент результата; освобождает пакет и выводит полезную диагностику при ошибке. */
static void succeeds(InsightRenameBatch *batch, guint count, const gchar *expected)
{
    GError *error = NULL;
    gboolean valid = insight_rename_prepare(batch, NULL, &error);
    if (!valid)
        g_printerr("Rename unexpectedly refused: %s\n", error ? error->message : "no diagnostic");
    g_assert_no_error(error);
    g_assert_true(valid);
    g_assert_cmpuint(batch->hits, ==, count);
    InsightRenameFile *file = g_ptr_array_index(batch->files, 0);
    g_assert_nonnull(strstr(file->after, expected));
    g_assert_false(g_file_test(file->path, G_FILE_TEST_EXISTS));
    g_assert_true(insight_rename_dependencies_fresh(batch, &error));
    g_assert_no_error(error);
    insight_rename_batch_free(batch);
}

/* EN: Assert batch refuses incomplete/unsupported rename, retaining its original captured source text and disk state.
 * RU: Проверяет отказ batch при неполном/неподдержанном переименовании с сохранением исходного снимка и состояния диска. */
static void refuses(InsightRenameBatch *batch)
{
    InsightRenameFile *file = g_ptr_array_index(batch->files, 0);
    gchar *before = g_strdup(file->before);
    GError *error = NULL;
    g_assert_false(insight_rename_prepare(batch, NULL, &error));
    g_assert_nonnull(error);
    g_assert_cmpstr(file->before, ==, before);
    g_assert_false(g_file_test(file->path, G_FILE_TEST_EXISTS));
    g_clear_error(&error);
    g_free(before);
    insight_rename_batch_free(batch);
}

/* EN: Verify shadowed locals, overloads, members, parameters, comments, UTF-8, CRLF and standalone typed includes.
 * RU: Проверяет затенённые локальные имена, перегрузки, члены, параметры, комментарии, UTF-8, CRLF и типизированные включения. */
static void identities(void)
{
    succeeds(single("int f(){int value=1; {int value=2; value++;} return value;} // value\n",
        "value=1", ".cpp", NULL, FALSE), 2, "int renamed_item=1; {int value=2; value++;} return renamed_item;");
    succeeds(single("int take(int x){return x;} int take(double x){return (int)x;} int f(){return take(1)+take(1.0);}\n",
        "take(int", ".cpp", NULL, FALSE), 2, "return renamed_item(1)+take(1.0)");
    succeeds(single("struct S {int field; S(int field):field(field){} int f(){return field;}}; int g(S s){return s.field;}\n",
        "field;", ".cpp", NULL, FALSE), 4, ":renamed_item(field)");
    succeeds(single("int add(int argument){return argument+1;}\n", "argument", ".c", NULL, FALSE), 2, "renamed_item+1");
    succeeds(single("struct S {int field;}; int f(void){struct S x={.field=2}; return x.field;}\n",
        "field;", ".c", NULL, FALSE), 3, ".renamed_item=2");
    succeeds(single("int f(){int счётчик=1; /* счётчик */ return счётчик;}\r\n", "счётчик=", ".cpp", NULL, FALSE),
        2, "/* счётчик */ return renamed_item;}\r\n");
    succeeds(single("static int included_value=1;\nstatic int f(){return included_value;}\n", "included_value=", ".inc", "c++", FALSE),
        2, "return renamed_item");
}

/* EN: Verify unsupported declarations, macro/inactive/unresolved spellings, collisions, missing definitions and readonly inputs refuse.
 * RU: Проверяет отказы для неподдержанных объявлений, макросов/неактивного/неразрешённого кода, коллизий, внешних определений и readonly. */
static void refusal_cases(void)
{
    refuses(single("struct Type {}; Type object;\n", "Type", ".cpp", NULL, FALSE));
    refuses(single("struct S {virtual int method(){return 1;}};\n", "method", ".cpp", NULL, FALSE));
    refuses(single("template<class T> T fn(T x){return x;} int f(){return fn(1);}\n", "fn(T", ".cpp", NULL, FALSE));
    refuses(single("int value=1;\n#define READ value\nint f(){return READ;}\n", "value=", ".cpp", NULL, FALSE));
    refuses(single("int value=1;\n#if 0\nint f(){return value;}\n#endif\n", "value=", ".cpp", NULL, FALSE));
    refuses(single("int value=1; template<class T> int f(T x){return x.value;}\n", "value=", ".cpp", NULL, FALSE));
    refuses(single("int value=1; int renamed_item=2;\n", "value", ".cpp", NULL, FALSE));
    refuses(single("extern int value; int f(){return value;}\n", "value", ".cpp", NULL, FALSE));
    refuses(single("int value=1; int f(){return value;}\n", "value", ".cpp", NULL, TRUE));
    refuses(single("int main(){return 0;}\n", "main", ".cpp", NULL, FALSE));
    InsightRenameBatch *batch = single("int value=1;\n", "value", ".cpp", NULL, FALSE);
    g_free(batch->new_name);
    batch->new_name = g_strdup("class");
    refuses(batch);
    batch = single("int value=1;\n", "value", ".cpp", NULL, FALSE);
    GCancellable *cancel = g_cancellable_new();
    g_cancellable_cancel(cancel);
    GError *error = NULL;
    g_assert_false(insight_rename_prepare(batch, cancel, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    g_clear_error(&error);
    g_object_unref(cancel);
    insight_rename_batch_free(batch);
}

/* EN: Verify declarations, definitions and uses across two TUs/header overlays, with closed BOM/CRLF input and fresh dependency checks.
 * RU: Проверяет объявления, определения и ссылки в двух TU/заголовке с буферами, закрытым BOM/CRLF-входом и зависимостями. */
static void project_sources(void)
{
    gchar *header = g_build_filename(root, "api.h", NULL);
    gchar *a = g_build_filename(root, "a.cpp", NULL);
    gchar *b = g_build_filename(root, "b.cpp", NULL);
    const gchar *api = "#pragma once\nint compute(int);\n";
    const gchar *one = "#include \"api.h\"\nint compute(int x){return x+1;}\n";
    const gchar *two = "#include \"api.h\"\r\nint use(){return compute(2);}\r\n";
    gchar *bom = g_strconcat("\357\273\277", two, NULL);
    gchar *database = g_build_filename(root, "compile_commands.json", NULL);
    gchar *commands = g_strdup_printf("[{\"directory\":\"%s\",\"file\":\"a.cpp\",\"arguments\":[\"clang++\",\"-std=c++17\",\"-c\",\"a.cpp\"]},{\"directory\":\"%s\",\"file\":\"b.cpp\",\"arguments\":[\"clang++\",\"-std=c++17\",\"-c\",\"b.cpp\"]}]", root, root);
    g_assert_true(g_file_set_contents(database, commands, -1, NULL));
    g_free(commands);
    g_assert_true(g_file_set_contents(header, api, -1, NULL));
    g_assert_true(g_file_set_contents(b, bom, -1, NULL));
    GError *error = NULL;
    InsightRenameBatch *batch = insight_rename_batch_new(a, strstr(one, "compute") - one, "calculate_new", root, NULL);
    g_assert_true(insight_rename_batch_add(batch, a, one, NULL, 1, FALSE, &error));
    g_assert_true(insight_rename_batch_add(batch, header, api, NULL, 2, FALSE, &error));
    g_assert_true(insight_rename_batch_add(batch, b, NULL, NULL, 0, FALSE, &error));
    g_assert_no_error(error);
    if (!insight_rename_prepare(batch, NULL, &error))
        g_printerr("Project rename: %s\n", error->message);
    g_assert_no_error(error);
    g_assert_cmpuint(batch->hits, ==, 3);
    g_assert_cmpuint(batch->affected, ==, 3);
    InsightRenameFile *last = g_ptr_array_index(batch->files, 2);
    g_assert_cmpstr(last->before, ==, two);
    g_assert_nonnull(strstr(last->after, "calculate_new(2);}\r\n"));
    gchar *disk = NULL;
    g_assert_true(g_file_get_contents(b, &disk, NULL, NULL));
    g_assert_cmpstr(disk, ==, bom);
    g_free(disk);
    g_assert_true(insight_rename_dependencies_fresh(batch, &error));
    g_assert_true(g_file_set_contents(header, "#pragma once\nint compute(int); // changed\n", -1, NULL));
    g_assert_false(insight_rename_dependencies_fresh(batch, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG);
    g_clear_error(&error);
    insight_rename_batch_free(batch);
    g_assert_true(g_file_set_contents(header, api, -1, NULL));
    batch = insight_rename_batch_new(a, strstr(one, "compute") - one, "calculate_new", root, NULL);
    g_assert_true(insight_rename_batch_add(batch, a, one, NULL, 1, FALSE, &error));
    g_assert_false(insight_rename_prepare(batch, NULL, &error));
    g_assert_nonnull(error);
    g_clear_error(&error);
    insight_rename_batch_free(batch);
    InsightClangResult *normal = insight_clang_parse(a, one, root, NULL, NULL, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(normal);
    g_assert_cmpuint(insight_index_query(normal->relations, "@renamefile", TRUE, NULL, "@renamefile", a, 0, NULL, 0), ==, 0);
    insight_clang_result_free(normal);
    g_remove(database);
    g_free(database);
    g_remove(header);
    g_remove(b);
    g_free(bom);
    g_free(header);
    g_free(a);
    g_free(b);
}

/* EN: Reject a C-parsed .h declaration that belongs to the C++ identity in a TU, including noncanonical redeclarations in a second header.
 * RU: Запрещает C-разбор .h-объявления, принадлежащего C++-идентичности в TU, включая неканонические повторные объявления другого заголовка. */
static void conflicting_header_contexts(void)
{
    gchar *cpp = g_build_filename(root, "conflict.cpp", NULL);
    gchar *first = g_build_filename(root, "first.hpp", NULL);
    gchar *second = g_build_filename(root, "second.h", NULL);
    const gchar *declaration = "int compute(int);\n";
    const gchar *inputs[] = {
        "#include \"second.h\"\nint compute(int x){return x;} int use(){return compute(1);}\n",
        "#include \"first.hpp\"\n#include \"second.h\"\nint compute(int x){return x;} int use(){return compute(1);}\n"
    };
    g_assert_true(g_file_set_contents(first, declaration, -1, NULL));
    g_assert_true(g_file_set_contents(second, declaration, -1, NULL));
    for (guint n = 0; n < G_N_ELEMENTS(inputs); n++)
    {
        GError *error = NULL;
        InsightRenameBatch *batch = insight_rename_batch_new(cpp, strstr(inputs[n], "compute(int x)") - inputs[n],
            "fresh_function", root, NULL);
        g_assert_true(insight_rename_batch_add(batch, cpp, inputs[n], NULL, 1, FALSE, &error));
        if (n)
            g_assert_true(insight_rename_batch_add(batch, first, declaration, NULL, 2, FALSE, &error));
        g_assert_true(insight_rename_batch_add(batch, second, declaration, NULL, 3, FALSE, &error));
        g_assert_false(insight_rename_prepare(batch, NULL, &error));
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED);
        g_assert_nonnull(strstr(error->message, "source-context proofs"));
        g_clear_error(&error);
        g_assert_false(g_file_test(cpp, G_FILE_TEST_EXISTS));
        insight_rename_batch_free(batch);
    }
    g_remove(first);
    g_remove(second);
    g_free(cpp);
    g_free(first);
    g_free(second);
}

/* EN: Run real compiler proof tests when bundled Clang is available; return 77 for an intentionally unavailable backend.
 * RU: Выполняет проверки настоящего компилятора при наличии Clang; возвращает 77 при намеренно отсутствующем backend. */
int main(void)
{
    if (!insight_clang_available())
        return 77;
    root = g_dir_make_tmp("semantic-rename-XXXXXX", NULL);
    g_assert_nonnull(root);
    identities();
    refusal_cases();
    project_sources();
    conflicting_header_contexts();
    g_rmdir(root);
    g_free(root);
    g_print("Semantic rename: exact identities, shadowing, overloads, members, designated fields, parameters, UTF-8/CRLF/BOM, typed .inc, multi-TU overlays, dependency guards and conservative refusals passed\n");
    return 0;
}
