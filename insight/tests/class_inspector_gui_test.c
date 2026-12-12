/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise the native C++/Python inspector, real method origins, friend/MRO displays, immutable previews, source guards and cancellation.
 * RU: Проверяет нативный инспектор C++/Python, источники методов, дружбу/MRO, неизменяемые снимки, защиты переходов и отмену. */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "geany.h"
#include "document.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <glib/gstdio.h>
#include <string.h>
#define SEND(s,m,w,l) scintilla_send_message(s,m,w,l)
static GtkWidget *window, *view;
static GeanyDocument *origin;
static gchar *root, *path, *parent_path, *live;
static gboolean python;
static guint phase;
static gint64 until;
static const gchar *cpp_parent =
    "// captured class source\n"
    "class Buddy; int helper(int);\n"
    "struct A {\n"
    "    virtual int run() const { return 1; }\n"
    "    int keep() { return 1; }\n"
    "    int inherited;\n"
    "    int hidden;\n"
    "    static int counter;\n"
    "    static int declaration_only;\n"
    "    friend class Buddy; friend int helper(int);\n"
    "};\n"
    "struct B: virtual A { int run() const override { return 2; } };\n"
    "struct C: virtual A {};\n"
    "struct X { int conflict; };\n"
    "struct Y { int conflict; };\n"
    "struct D: B, C, X, Y { int hidden; int run() const final override { return 3; } };\n";
static const gchar *py_parent = "# captured class source\nclass A:\n    def run(self): return 'A'\n    def keep(self): return 1\nclass B(A):\n    pass\nclass C(A):\n    def run(self): return 'C'\n";

/* EN: Find a descendant or submenu named name under widget; returns a borrowed widget or NULL.
 * RU: Ищет дочерний виджет либо подменю name внутри widget; возвращает заимствованный указатель либо NULL. */
static GtkWidget *named(GtkWidget *widget, const gchar *name)
{
    if (!g_strcmp0(gtk_widget_get_name(widget), name))
        return widget;
    if (GTK_IS_MENU_ITEM(widget))
    {
        GtkWidget *menu = gtk_menu_item_get_submenu(GTK_MENU_ITEM(widget));
        GtkWidget *found = menu ? named(menu, name) : NULL;
        if (found)
            return found;
    }
    if (GTK_IS_CONTAINER(widget))
    {
        GList *children = gtk_container_get_children(GTK_CONTAINER(widget));
        GtkWidget *found = NULL;
        for (GList *p = children; p && !found; p = p->next)
            found = named(p->data, name);
        g_list_free(children);
        return found;
    }
    return NULL;
}

/* EN: Return the visible production inspector window, or NULL while none is open.
 * RU: Возвращает видимое рабочее окно инспектора либо NULL при его отсутствии. */
static GtkWidget *top(void)
{
    GList *windows = gtk_window_list_toplevels();
    GtkWidget *found = NULL;
    for (GList *p = windows; p && !found; p = p->next)
        if (gtk_widget_get_visible(p->data) && !g_strcmp0(gtk_widget_get_name(p->data), "insight-class-inspector-window"))
            found = p->data;
    g_list_free(windows);
    return found;
}

/* EN: Click a sensitive production button name; failures report the current phase/status.
 * RU: Нажимает доступную рабочую кнопку name; ошибка сообщает текущие фазу/статус. */
static void click(const gchar *name)
{
    GtkWidget *button = named(view, name);
    g_assert_nonnull(button);
    if (!gtk_widget_get_sensitive(button))
        g_error("Disabled %s at phase %u: %s", name, phase,
            gtk_label_get_text(GTK_LABEL(named(view, "insight-class-inspector-status"))));
    gtk_button_clicked(GTK_BUTTON(button));
}

/* EN: Wait for a complete published report, retrying only a known project-indexing wait; unexpected errors fail immediately.
 * RU: Ждёт полного опубликованного отчёта, повторяя только известное ожидание индекса; неожиданная ошибка немедленно завершает тест. */
static gboolean ready(void)
{
    if (gtk_widget_get_sensitive(named(view, "insight-class-inspector-open")))
        return TRUE;
    const gchar *message = gtk_label_get_text(GTK_LABEL(named(view, "insight-class-inspector-status")));
    if (g_str_has_prefix(message, "Project indexing is not ready.") || g_str_has_prefix(message, "Class inspection needs a complete stable"))
    {
        click("insight-class-inspector-inspect");
        return FALSE;
    }
    g_error("Class inspector phase %u: %s", phase, message);
    return FALSE;
}

typedef struct { const gchar *name, *owner; GtkTreePath *path; } FindRow;

/* EN: Find matching symbol/owner in model at path/iter for data and retain its path; TRUE stops traversal.
 * RU: Ищет совпадающие символ/владельца model в path/iter для data и сохраняет путь; TRUE останавливает обход. */
static gboolean row_match(GtkTreeModel *model, GtkTreePath *path, GtkTreeIter *iter, gpointer data)
{
    FindRow *match = data;
    gchar *name = NULL, *owner = NULL;
    gtk_tree_model_get(model, iter, 0, &name, 1, &owner, -1);
    gboolean found = !g_strcmp0(name, match->name) && (!match->owner || !g_strcmp0(owner, match->owner));
    g_free(name);
    g_free(owner);
    if (found)
        match->path = gtk_tree_path_copy(path);
    return found;
}

/* EN: Activate the production table's page and select exact name/owner row, expanding ancestors as needed.
 * RU: Открывает вкладку рабочей table и выбирает точную строку name/owner, при необходимости раскрывая предков. */
static void choose(const gchar *table, const gchar *name, const gchar *owner)
{
    GtkTreeView *tree = GTK_TREE_VIEW(named(view, table));
    GtkNotebook *tabs = GTK_NOTEBOOK(named(view, "insight-class-inspector-tabs"));
    GtkWidget *page = gtk_widget_get_parent(GTK_WIDGET(tree));
    gtk_notebook_set_current_page(tabs, gtk_notebook_page_num(tabs, page));
    FindRow match = {name, owner, NULL};
    gtk_tree_model_foreach(gtk_tree_view_get_model(tree), row_match, &match);
    if (!match.path)
        g_error("Missing inspector row %s / %s", name, owner ? owner : "any");
    gtk_tree_view_expand_to_path(tree, match.path);
    gtk_tree_view_set_cursor(tree, match.path, NULL, FALSE);
    gtk_tree_path_free(match.path);
}

/* EN: Select a data member by name/owner and check the compiler's displayed lookup state.
 * RU: Выбирает член данных по name/owner и проверяет состояние поиска expected от компилятора. */
static void expect_data_state(const gchar *name, const gchar *owner, const gchar *expected)
{
    const gchar *table = "insight-class-inspector-data";
    choose(table, name, owner);
    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(named(view, table)));
    GtkTreeModel *model;
    GtkTreeIter row;
    g_assert_true(gtk_tree_selection_get_selected(selection, &model, &row));
    gchar *state = NULL;
    gtk_tree_model_get(model, &row, 3, &state, -1);
    g_assert_cmpstr(state, ==, expected);
    g_free(state);
}

/* EN: Follow a static data definition in the translation unit and a declaration in its header.
 * RU: Переходит к определению статического члена в единице трансляции и к объявлению в заголовке. */
static void verify_data_navigation(void)
{
    expect_data_state("inherited", "A", "Inherited lookup candidate");
    expect_data_state("hidden", "A", "Hidden by name");
    expect_data_state("hidden", "D", "Own data member");
    expect_data_state("conflict", "X", "Ambiguous lookup");
    expect_data_state("conflict", "Y", "Ambiguous lookup");
    expect_data_state("counter", "A", "Inherited lookup candidate");
    click("insight-class-inspector-open");
    g_assert_true(document_get_current() == origin);
    ScintillaObject *sci = origin->editor->sci;
    gchar *selection = sci_get_selection_contents(sci);
    g_assert_cmpstr(selection, ==, "counter");
    g_assert_cmpint(sci_get_current_line(sci), ==, 1);
    g_free(selection);

    expect_data_state("declaration_only", "A", "Inherited lookup candidate");
    click("insight-class-inspector-open");
    g_assert_cmpstr(document_get_current()->file_name, ==, parent_path);
    selection = sci_get_selection_contents(document_get_current()->editor->sci);
    g_assert_cmpstr(selection, ==, "declaration_only");
    g_free(selection);
}

/* EN: Assert the current document buffer is unchanged from the live input, including its original Undo state.
 * RU: Проверяет неизменность исходного буфера относительно живого входа, включая исходное состояние Undo. */
static void unchanged(void)
{
    gchar *text = sci_get_contents(origin->editor->sci, -1);
    g_assert_cmpstr(text, ==, live);
    g_free(text);
    g_assert_false(SEND(origin->editor->sci, SCI_CANUNDO, 0, 0));
}

/* EN: Advance real GUI inspection phases; data is unused and successful completion removes this timer.
 * RU: Выполняет фазы настоящего GUI; data не используется, успешное завершение удаляет таймер. */
static gboolean step(gpointer data)
{
    (void)data;
    if (view && g_object_get_data(G_OBJECT(view), "insight-class-inspector-busy"))
        return G_SOURCE_CONTINUE;
    switch (phase)
    {
        case 0:
            origin = document_get_current();
            if (!DOC_VALID(origin) || g_strcmp0(origin->file_name, path))
                break;
            window = gtk_widget_get_toplevel(GTK_WIDGET(origin->editor->sci));
            sci_set_text(origin->editor->sci, live);
            SEND(origin->editor->sci, SCI_EMPTYUNDOBUFFER, 0, 0);
            gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), "class inspector clipboard", -1);
            gtk_menu_item_activate(GTK_MENU_ITEM(named(window, "insight-class-inspector-menu")));
            view = top();
            g_assert_nonnull(view);
            gtk_entry_set_text(GTK_ENTRY(named(view, "insight-class-inspector-query")), "D");
            click("insight-class-inspector-inspect");
            phase++;
            break;
        case 1:
            if (!ready())
                break;
            unchanged();
            g_assert_null(document_find_by_filename(parent_path));
            choose("insight-class-inspector-methods", "run", python ? "bases.C" : "D");
            {
                ScintillaObject *preview = SCINTILLA(named(view, "insight-class-inspector-source"));
                g_assert_true(SEND(preview, SCI_GETREADONLY, 0, 0));
                g_assert_cmpint(SEND(preview, SCI_GETMARGINWIDTHN, 1, 0), >, 0);
                gchar *text = sci_get_contents(preview, -1);
                g_assert_cmpstr(text, ==, python ? py_parent : cpp_parent);
                g_assert_cmpint(SEND(preview, SCI_GETSTYLEAT, 0, 0), !=,
                    SEND(preview, SCI_GETSTYLEAT, strstr(text, python ? "class A" : "struct A") - text, 0));
                g_free(text);
                GtkTreeModel *mro = gtk_tree_view_get_model(GTK_TREE_VIEW(named(view, "insight-class-inspector-mro")));
                g_assert_cmpint(gtk_tree_model_iter_n_children(mro, NULL), ==, python ? 5 : 0);
                GtkTreeModel *friends = gtk_tree_view_get_model(GTK_TREE_VIEW(named(view, "insight-class-inspector-friends")));
                g_assert_cmpint(gtk_tree_model_iter_n_children(friends, NULL), ==, python ? 0 : 2);
            }
            {
                GtkNotebook *tabs = GTK_NOTEBOOK(named(view, "insight-class-inspector-tabs"));
                GtkTreeView *mro = GTK_TREE_VIEW(named(view, "insight-class-inspector-mro"));
                gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(mro));
                gtk_notebook_set_current_page(tabs, 4);
                g_assert_false(gtk_widget_get_sensitive(named(view, "insight-class-inspector-open")));
                gtk_notebook_set_current_page(tabs, 1);
                g_assert_true(gtk_widget_get_sensitive(named(view, "insight-class-inspector-open")));
                if (!python)
                {
                    GtkToggleButton *friends = GTK_TOGGLE_BUTTON(named(view, "insight-class-inspector-show-friends"));
                    gtk_toggle_button_set_active(friends, FALSE);
                    gtk_toggle_button_set_active(friends, TRUE);
                    g_assert_true(gtk_widget_get_sensitive(named(view, "insight-class-inspector-open")));
                }
            }
            g_assert_true(g_file_set_contents(parent_path, python ? "# changed\n" : "// changed\n", -1, NULL));
            click("insight-class-inspector-open");
            g_assert_true(document_get_current() == origin);
            g_assert_null(document_find_by_filename(parent_path));
            g_assert_true(g_file_set_contents(parent_path, python ? py_parent : cpp_parent, -1, NULL));
            click("insight-class-inspector-inspect");
            phase++;
            break;
        case 2:
            if (!ready())
                break;
            gtk_entry_set_text(GTK_ENTRY(named(view, "insight-class-inspector-filter")), "keep");
            {
                GtkTreeModel *methods = gtk_tree_view_get_model(GTK_TREE_VIEW(named(view, "insight-class-inspector-methods")));
                g_assert_cmpint(gtk_tree_model_iter_n_children(methods, NULL), ==, 1);
            }
            gtk_entry_set_text(GTK_ENTRY(named(view, "insight-class-inspector-filter")), "");
            choose("insight-class-inspector-methods", "run", python ? "bases.C" : "D");
            click("insight-class-inspector-open");
            if (document_get_current() == origin)
            {
                const gchar *message = gtk_label_get_text(GTK_LABEL(named(view, "insight-class-inspector-status")));
                if (g_str_has_prefix(message, "Project indexing is not ready."))
                    break;
                g_error("Source navigation rejected: %s", message);
            }
            g_assert_cmpstr(document_get_current()->file_name, ==, parent_path);
            {
                ScintillaObject *sci = document_get_current()->editor->sci;
                gchar *selected = sci_get_selection_contents(sci);
                g_assert_cmpstr(selected, ==, "run");
                g_free(selected);
                g_assert_false(SEND(sci, SCI_CANUNDO, 0, 0));
            }
            unchanged();
            if (python)
                g_assert_null(named(view, "insight-class-inspector-data"));
            else
                verify_data_navigation();
            choose("insight-class-inspector-bases", python ? "bases.B" : "B", NULL);
            click("insight-class-inspector-drill");
            phase++;
            break;
        case 3:
            if (!ready())
                break;
            g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(named(view, "insight-class-inspector-query"))), ==, python ? "bases.B" : "B");
            choose("insight-class-inspector-methods", "run", python ? "bases.A" : "B");
            gtk_entry_set_text(GTK_ENTRY(named(view, "insight-class-inspector-query")), "D");
            g_assert_false(gtk_widget_get_sensitive(named(view, "insight-class-inspector-open")));
            click("insight-class-inspector-inspect");
            click("insight-class-inspector-stop");
            phase++;
            break;
        case 4:
            g_assert_false(gtk_widget_get_sensitive(named(view, "insight-class-inspector-open")));
            unchanged();
            click("insight-class-inspector-inspect");
            gtk_widget_destroy(view);
            view = NULL;
            until = g_get_monotonic_time() + G_TIME_SPAN_SECOND;
            phase++;
            break;
        case 5:
            if (g_get_monotonic_time() < until)
                break;
            {
                gchar *clipboard = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
                g_assert_cmpstr(clipboard, ==, "class inspector clipboard");
                g_free(clipboard);
                document_set_text_changed(origin, FALSE);
                g_print("Native %s class inspector: real project/menu, unsaved/closed snapshots, method origins, friend/MRO/chain categories, colored numbered read-only preview, filtering, stale navigation guard, exact source jump, ancestor drill-down, unchanged source/Undo/clipboard, cancellation and close-during-worker passed\n", python ? "Python" : "C++");
                gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
            }
            return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

/* EN: Abort stalled native checks with their exact phase; data is unused.
 * RU: Завершает зависшие нативные проверки с точной фазой; data не используется. */
static gboolean timeout(gpointer data)
{
    (void)data;
    g_error("Class inspector timed out at phase %u", phase);
    return G_SOURCE_REMOVE;
}

/* EN: Launch the requested C++/Python fixture from argc/argv; no GUI/backend opt-in returns 77 and test code never runs project modules.
 * RU: Запускает выбранную C++/Python-проверку argc/argv; без GUI/backend возвращает 77, тест не исполняет модули проекта. */
int main(int argc, char **argv)
{
    if (!g_getenv("GEANY_RUN_GUI_TESTS") || !g_getenv("DISPLAY"))
        return 77;
    python = argc > 1 && !strcmp(argv[1], "--python");
#ifndef HAVE_CLANG_CPP
    if (!python)
        return 77;
#endif
    gchar *directory = g_dir_make_tmp("class-inspector-native-XXXXXX", NULL);
    root = g_build_filename(directory, "source", NULL);
    g_assert_cmpint(g_mkdir(root, 0700), ==, 0);
    path = g_build_filename(root, python ? "client.py" : "client.cpp", NULL);
    parent_path = g_build_filename(root, python ? "bases.py" : "classes.hpp", NULL);
    const gchar *source = python ? "from bases import B, C\nclass D(B,C):\n    def own(self): return 4\n" : "#include \"classes.hpp\"\nint A::counter = 7;\nint caller(D &d){return d.run() + d.inherited;}\n";
    live = g_strconcat(source, python ? "# unsaved snapshot\n" : "// unsaved snapshot\n", NULL);
    g_assert_true(g_file_set_contents(path, source, -1, NULL));
    g_assert_true(g_file_set_contents(parent_path, python ? py_parent : cpp_parent, -1, NULL));
    gchar *project = g_build_filename(directory, "fixture.geany", NULL);
    gchar *settings = g_strdup_printf("[project]\nname=Class inspector fixture\nbase_path=%s\n[insight-project-files]\nversion=1\nautomatic=true\nexclude-masks=\nfiles=\ntrees=\nexcluded-files=\nexcluded-trees=\n", root);
    g_assert_true(g_file_set_contents(project, settings, -1, NULL));
    g_free(settings);
    gchar *profile = g_build_filename(directory, "profile", NULL);
    gchar *args[] = {"class-inspector-native", "--new-instance", "--no-session", "--config", profile, project, path, NULL};
    g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
    g_timeout_add(100, step, NULL);
    g_timeout_add_seconds(85, timeout, NULL);
    return main_lib(7, args);
}
