/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise real Clang class lookup, overload hiding, virtual overrides, diamond paths, granting friends and guarded source locations.
 * RU: Проверяет настоящий поиск классов Clang, скрытие перегрузок, виртуальные override, ромбы, выдаваемую дружбу и защищённые позиции исходников. */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "../desktop/class_report.h"
#include "../desktop/clang_backend.h"
#include <glib/gstdio.h>
#include <string.h>
static const gchar *code =
    "namespace N { class Buddy; int helper(int);\n"
    "struct A {virtual int run() const {return 1;} int over(int){return 1;} static int shared(){return 1;}\n"
    "private: int secret(){return 7;} friend class Buddy; friend int helper(int);};\n"
    "struct B: public virtual A {int run() const override {return 2;} int over(double){return 2;}};\n"
    "struct C: public virtual A {};\n"
    "struct D: B,C {int run() const final override {return 3;} using A::over;};\n"
    "struct L:A {}; struct R:A {}; struct Diamond:L,R {};\n"
    "template<class T> struct Box {int size(){return sizeof(T);}}; struct Special:Box<int> {};\n"
    "}\n";

/* EN: Find the report row with exact name/owner in rows, or NULL without changing report order.
 * RU: Находит строку с точными name/owner в rows либо NULL без изменения порядка отчёта. */
static InsightClassRow *find(GPtrArray *rows, const gchar *name, const gchar *owner)
{
    for (guint n = 0; n < rows->len; n++)
    {
        InsightClassRow *row = g_ptr_array_index(rows, n);
        if (!strcmp(row->name, name) && (!owner || !strcmp(row->owner, owner)))
            return row;
    }
    return NULL;
}

/* EN: Inspect query in source at path/root/overlays and assert successful owned report construction with useful diagnostics.
 * RU: Исследует query в source файла path/root/overlays и проверяет успешный собственный отчёт с полезной диагностикой ошибок. */
static InsightClassReport *inspect(const gchar *path, const gchar *source, const gchar *root, GHashTable *overlays, const gchar *query)
{
    GError *error = NULL;
    InsightClassReport *report = insight_clang_class_report(path, source, root, NULL, overlays, query, 0, NULL, &error);
    if (error)
        g_printerr("Class inspection: %s\n", error->message);
    g_assert_no_error(error);
    g_assert_nonnull(report);
    return report;
}

/* EN: Validate compiler-defined origins and chains at path/root, preserving source text and explicit access/friend ownership.
 * RU: Проверяет определённые компилятором источники и цепочки path/root с сохранением текста и явного владения доступом/дружбой. */
static void hierarchy(const gchar *path, const gchar *root)
{
    InsightClassReport *report = inspect(path, code, root, NULL, "::N::D");
    g_assert_cmpstr(report->name, ==, "N::D");
    g_assert_cmpuint(report->bases->len, ==, 5);
    g_assert_cmpstr(find(report->methods, "run", "N::D")->state, ==, "Own method");
    g_assert_cmpstr(find(report->methods, "run", "N::B")->state, ==, "Overridden declaration");
    g_assert_cmpstr(find(report->methods, "run", "N::A")->state, ==, "Overridden declaration");
    g_assert_nonnull(strstr(find(report->methods, "run", "N::D")->detail, "final"));
    g_assert_nonnull(find(report->chains, "N::B::run", "N::D::run"));
    g_assert_nonnull(find(report->chains, "N::A::run", "N::B::run"));
    g_assert_cmpstr(find(report->methods, "over", "N::A")->state, ==, "Inherited lookup candidate");
    g_assert_cmpstr(find(report->methods, "over", "N::B")->state, ==, "Hidden by name");
    g_assert_nonnull(strstr(find(report->methods, "secret", "N::A")->detail, "private"));
    g_assert_nonnull(find(report->friends, "N::Buddy", "N::A"));
    g_assert_nonnull(find(report->friends, "N::helper", "N::A"));
    g_assert_null(find(report->friends, "N::Buddy", "N::D"));
    g_assert_cmpstr(g_hash_table_lookup(report->sources, path), ==, code);
    insight_class_report_free(report);
    report = inspect(path, code, root, NULL, "N::B");
    g_assert_cmpstr(find(report->methods, "over", "N::A")->state, ==, "Hidden by name");
    insight_class_report_free(report);
    report = inspect(path, code, root, NULL, "N::Diamond");
    g_assert_cmpstr(find(report->methods, "run", "N::A")->state, ==, "Ambiguous lookup");
    g_assert_cmpstr(find(report->methods, "shared", "N::A")->state, ==, "Inherited lookup candidate");
    insight_class_report_free(report);
    report = inspect(path, code, root, NULL, "N::Special");
    gboolean concrete = FALSE;
    for (guint n = 0; n < report->bases->len; n++)
        concrete |= strstr(((InsightClassRow *)g_ptr_array_index(report->bases, n))->name, "Box<int>") != NULL;
    g_assert_true(concrete);
    insight_class_report_free(report);
}

/* EN: Verify unsaved header overlays, actual out-of-line definitions, UTF-8/BOM locations and dependency invalidation under root.
 * RU: Проверяет несохранённые заголовки, определения вне класса, UTF-8/BOM-позиции и устаревание зависимостей в root. */
static void source_locations(const gchar *root)
{
    gchar *header = g_build_filename(root, "api.hpp", NULL);
    gchar *path = g_build_filename(root, "source.cpp", NULL);
    const gchar *api = "struct Base {virtual int run() const;};\nstruct Child:Base {int run() const override;};\n";
    const gchar *source = "#include \"api.hpp\"\nint Base::run() const{return 1;}\nint Child::run() const{return 2;}\n";
    gchar *disk = g_strconcat("\357\273\277", api, NULL);
    g_assert_true(g_file_set_contents(header, disk, -1, NULL));
    GHashTable *overlays = g_hash_table_new(g_str_hash, g_str_equal);
    gchar *changed = g_strconcat("// живой заголовок\n", api, NULL);
    g_hash_table_insert(overlays, header, changed);
    InsightClassReport *report = inspect(path, source, root, overlays, "Child");
    InsightClassRow *method = find(report->methods, "run", "Child");
    g_assert_cmpstr(method->path, ==, path);
    g_assert_cmpuint(method->line, ==, 3);
    g_assert_cmpmem(source + method->begin, method->end - method->begin, "run", 3);
    g_assert_cmpstr(g_hash_table_lookup(report->sources, header), ==, changed);
    GError *error = NULL;
    g_assert_true(insight_class_report_fresh(report, &error));
    g_assert_true(g_file_set_contents(header, "// changed on disk\n", -1, NULL));
    g_assert_false(insight_class_report_fresh(report, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG);
    g_clear_error(&error);
    insight_class_report_free(report);
    g_hash_table_unref(overlays);
    g_free(changed);
    g_free(disk);
    g_remove(header);
    g_free(header);
    g_free(path);
}

/* EN: Run real compiler class tests or skip an unavailable backend; every report is immutable and cancelled requests publish no data.
 * RU: Выполняет проверки настоящего компилятора либо пропускает отсутствующий backend; отчёты неизменяемы, отмена не публикует данные. */
int main(void)
{
    if (!insight_clang_available())
        return 77;
    gchar *root = g_dir_make_tmp("class-cpp-XXXXXX", NULL);
    gchar *path = g_build_filename(root, "classes.cpp", NULL);
    hierarchy(path, root);
    source_locations(root);
    GCancellable *cancel = g_cancellable_new();
    g_cancellable_cancel(cancel);
    GError *error = NULL;
    g_assert_null(insight_clang_class_report(path, code, root, NULL, NULL, "N::D", 0, cancel, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    g_clear_error(&error);
    g_object_unref(cancel);
    g_free(path);
    g_rmdir(root);
    g_free(root);
    g_print("Clang classes: virtual/nonvirtual diamonds, concrete template bases, overload hiding/using, exact override chains, private access, granting friends, live headers, definitions, BOM/UTF-8 positions and stale/cancel guards passed\n");
    return 0;
}
