/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify production Python indexing/imports, C3 method origins, shadowing bindings and explicit dynamic/inconsistent refusal states.
 * RU: Проверяет рабочую индексацию/импорты Python, происхождение методов C3, затеняющие привязки и явные динамические/противоречивые состояния. */
#include "../desktop/class_python.h"
#include "../../src/tagmanager/tm_workspace.h"
#include <glib/gstdio.h>
#include <string.h>
static gchar *root, *unit;

/* EN: Find exact name/owner in report rows; owner may be NULL to match any declaring class.
 * RU: Находит точные name/owner в строках отчёта; owner=NULL допускает любой объявляющий класс. */
static InsightClassRow *find(GPtrArray *rows, const gchar *name, const gchar *owner)
{
    for (guint n = 0; n < rows->len; n++)
    {
        InsightClassRow *row = g_ptr_array_index(rows, n);
        if (!strcmp(row->name, name) && (!owner || !strcmp(row->owner, owner)))
            return row;
    }
    for (guint n = 0; n < rows->len; n++)
    {
        InsightClassRow *row = g_ptr_array_index(rows, n);
        g_printerr("Available class row: %s / %s / %s\n", row->name, row->owner, row->state);
    }
    g_error("Missing Python class row: %s / %s", name, owner ? owner : "any");
    return NULL;
}

/* EN: Inspect immutable code/name at unit/root using the production parser; physical file contents remain irrelevant placeholder text.
 * RU: Исследует неизменяемые code/name файла unit/root рабочим парсером; физический файл остаётся независимой заглушкой. */
static InsightClassReport *inspect(const gchar *code, const gchar *name)
{
    GHashTable *inputs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(inputs, unit, (gpointer)code);
    GError *error = NULL;
    InsightClassReport *report = insight_python_class_report(inputs, unit, root, name, 0, NULL, &error);
    if (error)
        g_printerr("Python class inspection: %s\n", error->message);
    g_assert_no_error(error);
    g_assert_nonnull(report);
    g_hash_table_unref(inputs);
    return report;
}

/* EN: Verify diamond MRO selects C before A through B, with explicit imported base identities and later super lookup rows.
 * RU: Проверяет выбор C перед A через B в ромбе MRO с явными импортированными идентичностями и последующими строками поиска super. */
static void imported_diamond(void)
{
    gchar *bases = g_build_filename(root, "bases.py", NULL);
    g_assert_true(g_file_set_contents(bases, "# disk placeholder\n", -1, NULL));
    const gchar *base_code = "class A:\n    def run(self):\n        return 'A'\n    def keep(self):\n        return 1\nclass B(A):\n    pass\nclass C(A):\n    def run(self):\n        return 'C'\n";
    const gchar *child = "from bases import B as Left, C\nraise RuntimeError('project must not execute')\nclass D(Left, C):\n    pass\n";
    GHashTable *inputs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(inputs, unit, (gpointer)child);
    g_hash_table_insert(inputs, bases, (gpointer)base_code);
    GError *error = NULL;
    InsightClassReport *report = insight_python_class_report(inputs, unit, root, "D", 0, NULL, &error);
    g_assert_no_error(error);
    g_assert_nonnull(report);
    g_assert_cmpuint(report->order->len, ==, 5);
    const gchar *expected[] = {"unit.D", "bases.B", "bases.C", "bases.A", "object"};
    for (guint n = 0; n < 5; n++)
        g_assert_cmpstr(((InsightClassRow *)g_ptr_array_index(report->order, n))->name, ==, expected[n]);
    g_assert_cmpstr(find(report->methods, "run", "bases.C")->state, ==, "Inherited method");
    g_assert_cmpstr(find(report->methods, "run", "bases.A")->state, ==, "Shadowed by earlier MRO binding");
    g_assert_nonnull(find(report->chains, "run", "bases.C"));
    g_assert_nonnull(find(report->chains, "run", "bases.A"));
    InsightClassRow *method = find(report->methods, "run", "bases.C");
    g_assert_cmpstr(method->path, ==, bases);
    g_assert_cmpmem(base_code + method->begin, method->end - method->begin, "run", 3);
    g_assert_cmpstr(g_hash_table_lookup(report->sources, unit), ==, child);
    insight_class_report_free(report);
    g_hash_table_unref(inputs);
    g_remove(bases);
    g_free(bases);
}

/* EN: Check binding replacement, noncallable shadows, descriptors, missing parents, decorators, metaclasses and inconsistent C3 declarations.
 * RU: Проверяет перепривязки, невызываемые затенения, дескрипторы, внешних родителей, декораторы, метаклассы и противоречивые объявления C3. */
static void binding_states(void)
{
    InsightClassReport *report = inspect("class A:\n    def run(self): return 1\nclass B(A):\n    run = 0\nclass D(B):\n    pass\n", "D");
    g_assert_cmpstr(find(report->methods, "run", "unit.B")->state, ==, "Class binding (callable unknown)");
    g_assert_cmpstr(find(report->methods, "run", "unit.A")->state, ==, "Shadowed by earlier MRO binding");
    insight_class_report_free(report);
    report = inspect("class A:\n    def run(self): return 1\n    def run(self): return 2\n    @property\n    def value(self): return 3\n", "A");
    g_assert_cmpstr(find(report->methods, "value", "unit.A")->state, ==, "Descriptor binding");
    guint replaced = 0, own = 0;
    for (guint n = 0; n < report->methods->len; n++)
    {
        InsightClassRow *row = g_ptr_array_index(report->methods, n);
        replaced += !strcmp(row->name, "run") && !strcmp(row->state, "Replaced in class body");
        own += !strcmp(row->name, "run") && !strcmp(row->state, "Own method");
    }
    g_assert_cmpuint(replaced, ==, 1);
    g_assert_cmpuint(own, ==, 1);
    insight_class_report_free(report);
    const gchar *unknown[] = {
        "class A(Missing):\n    def run(self): return 1\n",
        "class A(factory()):\n    def run(self): return 1\n",
        "class A(metaclass=Meta):\n    def run(self): return 1\n",
        "@decorator\nclass A:\n    def run(self): return 1\n"
    };
    for (guint n = 0; n < G_N_ELEMENTS(unknown); n++)
    {
        report = inspect(unknown[n], "A");
        g_assert_true(report->partial);
        g_assert_cmpuint(report->order->len, ==, 0);
        g_assert_nonnull(strstr(report->notice, "unavailable"));
        insight_class_report_free(report);
    }
    report = inspect("class X: pass\nclass Y: pass\nclass A(X,Y): pass\nclass B(Y,X): pass\nclass D(A,B): pass\n", "D");
    g_assert_cmpuint(report->order->len, ==, 0);
    g_assert_nonnull(strstr(report->notice, "Inconsistent"));
    insight_class_report_free(report);
    report = inspect("class A: pass\nclass D(A,A): pass\n", "D");
    g_assert_nonnull(strstr(report->notice, "Duplicate"));
    insight_class_report_free(report);
    report = inspect("class Outer:\n    class Base:\n        def run(self): return 1\n    class Child(Base):\n        pass\n", "Outer.Child");
    g_assert_cmpuint(report->order->len, ==, 3);
    g_assert_cmpstr(find(report->methods, "run", "unit.Outer.Base")->state, ==, "Inherited method");
    insight_class_report_free(report);
    report = inspect("if enabled:\n    class A:\n        def run(self): return 1\nclass D(A):\n    pass\n", "D");
    g_assert_cmpuint(report->order->len, ==, 0);
    g_assert_true(report->partial);
    insight_class_report_free(report);
    report = inspect("class A:\n    def run(self): return 1\nclass B(A):\n    __slots__ = ('run',)\nclass D(B):\n    pass\n", "D");
    g_assert_cmpstr(find(report->methods, "run", "unit.A")->state, ==, "Uncertain lookup");
    g_assert_cmpstr(find(report->chains, "run", "unit.A")->state, ==, "Uncertain lookup");
    g_assert_true(report->partial);
    insight_class_report_free(report);
}

/* EN: Initialize the application's Tag Manager and run immutable Python class checks; source sentinel and cancelled requests remain untouched.
 * RU: Инициализирует Tag Manager приложения и проверяет неизменяемые классы Python; контрольный файл и отменённые запросы остаются нетронутыми. */
int main(void)
{
    tm_get_workspace();
    root = g_dir_make_tmp("class-python-XXXXXX", NULL);
    unit = g_build_filename(root, "unit.py", NULL);
    g_assert_true(g_file_set_contents(unit, "# disk sentinel\n", -1, NULL));
    imported_diamond();
    binding_states();
    gchar *disk = NULL;
    g_assert_true(g_file_get_contents(unit, &disk, NULL, NULL));
    g_assert_cmpstr(disk, ==, "# disk sentinel\n");
    g_free(disk);
    GCancellable *cancel = g_cancellable_new();
    g_cancellable_cancel(cancel);
    GHashTable *inputs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(inputs, unit, "class A: pass\n");
    GError *error = NULL;
    g_assert_null(insight_python_class_report(inputs, unit, root, "A", 0, cancel, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    g_clear_error(&error);
    g_hash_table_unref(inputs);
    g_object_unref(cancel);
    tm_workspace_free();
    g_remove(unit);
    g_rmdir(root);
    g_free(unit);
    g_free(root);
    g_print("Python classes: captured import aliases, diamond C3, actual static method owner, super lookup order, rebinding/noncallable shadows, descriptors, missing/dynamic/metaclass/decorated bases, inconsistent/duplicate MRO, immutable disk and cancellation passed\n");
    return 0;
}
