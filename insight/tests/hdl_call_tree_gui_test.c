/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise real indexed HDL trees, recursion, drill-down/history, dashed graphs, live overlays and guarded source jumps.
 * RU: Проверяет настоящие индексные HDL-деревья, рекурсию, переходы/историю, пунктирный граф, живые буферы и защиту переходов. */
#include "geany.h"
#include "document.h"
#include "editor.h"
#include "filetypes.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "../core/relation_graph_layout.h"
#include <glib/gstdio.h>
#include <string.h>
#define SEND(s, m, w, l) scintilla_send_message((s), (m), (w), (l))
static GtkWidget *window, *view;
static GeanyDocument *doc;
static gchar *path_a, *path_b, *path_inc;
static guint phase, ticks;
static const gchar *a =
    "`include \"helpers.inc\"\npackage P;\n"
    "function int leaf; leaf=1; endfunction\n"
    "function int run;\n run=leaf();\n pulse;\nendfunction\n"
    "task pulse;\n run();\nendtask\nendpackage\n"
    "module Top;\ninitial P::run();\nendmodule\n";
static const gchar *b =
    "package Q;\nfunction int client;\n client=P::run();\n obj.leaf();\n missing();\nendfunction\nendpackage\n";

/* EN: Find widget name below parent, including menus; NULL when absent.
 * RU: Находит виджет name внутри parent, включая меню; NULL при отсутствии. */
static GtkWidget *named(GtkWidget *parent, const gchar *name)
{
    if (!g_strcmp0(gtk_widget_get_name(parent), name))
        return parent;
    if (GTK_IS_MENU_ITEM(parent))
    {
        GtkWidget *menu = gtk_menu_item_get_submenu(GTK_MENU_ITEM(parent));
        GtkWidget *found = menu ? named(menu, name) : NULL;
        if (found)
            return found;
    }
    if (GTK_IS_CONTAINER(parent))
    {
        GList *children = gtk_container_get_children(GTK_CONTAINER(parent));
        GtkWidget *found = NULL;
        for (GList *p = children; p && !found; p = p->next)
            found = named(p->data, name);
        g_list_free(children);
        return found;
    }
    return NULL;
}

/* EN: Return required widget name from window; missing controls fail immediately.
 * RU: Возвращает обязательный виджет name из window; отсутствие элемента сразу завершает тест. */
static GtkWidget *required(const gchar *name)
{
    GtkWidget *widget = named(window, name);
    g_assert_nonnull(widget);
    return widget;
}

/* EN: Read the current production relation status, borrowed from GTK.
 * RU: Читает текущий настоящий статус связей, заимствованный у GTK. */
static const gchar *status(void)
{
    return gtk_label_get_text(GTK_LABEL(required("insight-relation-status")));
}

/* EN: Find the direct root child named name and return its owned path, or NULL while a branch is loading.
 * RU: Находит прямого потомка корня name и возвращает собственный путь либо NULL, пока ветка загружается. */
static GtkTreePath *child(const gchar *name)
{
    GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(view));
    GtkTreeIter root, iter;
    if (!gtk_tree_model_get_iter_first(model, &root))
        return NULL;
    for (gboolean ok = gtk_tree_model_iter_children(model, &iter, &root); ok; ok = gtk_tree_model_iter_next(model, &iter))
    {
        gchar *text = NULL;
        gulong line = 0;
        gtk_tree_model_get(model, &iter, 7, &text, 2, &line, -1);
        gboolean match = line && !g_strcmp0(text, name);
        g_free(text);
        if (match)
            return gtk_tree_model_get_path(model, &iter);
    }
    return NULL;
}

/* EN: Return whether named root child exists, releasing its temporary path.
 * RU: Проверяет существование прямого потомка name, освобождая временный путь. */
static gboolean has(const gchar *name)
{
    GtkTreePath *path = child(name);
    if (path)
        gtk_tree_path_free(path);
    return path != NULL;
}

/* EN: Submit text in mode through actual Relation controls, with tracking disabled.
 * RU: Отправляет text в mode через настоящие элементы связей с выключенным слежением. */
static void query(const gchar *text, gint mode)
{
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(required("insight-relations-follow")), FALSE);
    gtk_combo_box_set_active(GTK_COMBO_BOX(required("insight-relation-mode")), mode);
    GtkWidget *entry = required("insight-relation-query");
    gtk_entry_set_text(GTK_ENTRY(entry), text);
    g_signal_emit_by_name(entry, "activate");
}

/* EN: Select or activate the real source row name; absence fails the test.
 * RU: Выбирает либо активирует настоящую строку исходника name; отсутствие завершает тест. */
static void select_child(const gchar *name, gboolean activate)
{
    GtkTreePath *path = child(name);
    g_assert_nonnull(path);
    gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), path);
    if (activate)
        gtk_tree_view_row_activated(GTK_TREE_VIEW(view), path, gtk_tree_view_get_column(GTK_TREE_VIEW(view), 0));
    gtk_tree_path_free(path);
}

/* EN: Render the actual visible graph widget and verify both red and gap pixels on its first lexical connector.
 * RU: Рисует настоящий видимый виджет графа и проверяет красные и пустые пиксели на первой лексической связи. */
static void dashed(void)
{
    GtkWidget *canvas = required("insight-relation-tree-graph");
    g_assert_true(gtk_widget_get_mapped(canvas));
    gint width = gtk_widget_get_allocated_width(canvas), height = gtk_widget_get_allocated_height(canvas);
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    cairo_t *cr = cairo_create(surface);
    gtk_widget_draw(canvas, cr);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    InsightGraphRect root = insight_graph_rect(-1, FALSE), node = insight_graph_tree_rect(0, 0, FALSE);
    gint y = node.y + 24, start = (root.x + root.width + node.x) / 2 + 5;
    guint red = 0, gap = 0;
    for (gint x = start; x < node.x - 5; x++)
    {
        guint32 pixel = *(guint32 *)(cairo_image_surface_get_data(surface) + y * cairo_image_surface_get_stride(surface) + x * 4);
        if (((pixel >> 16) & 255) > 180 && ((pixel >> 8) & 255) < 160)
            red++;
        else
            gap++;
    }
    g_assert_cmpuint(red, >, 0);
    g_assert_cmpuint(gap, >, 0);
    cairo_surface_destroy(surface);
}

/* EN: Drive production HDL tree scenarios; unused data, ticks bound asynchronous waits and diagnose status/phase on failure.
 * RU: Выполняет настоящие сценарии HDL-дерева; data не используется, ticks ограничивает ожидания и выводит статус/phase при сбое. */
static gboolean tick(gpointer data)
{
    (void)data;
    if (++ticks > 400)
        g_error("HDL tree timeout phase %u: %s", phase, window ? status() : "no window");
    if (!doc)
        doc = document_get_current();
    if (!doc)
        return G_SOURCE_CONTINUE;
    window = gtk_widget_get_toplevel(GTK_WIDGET(doc->editor->sci));
    if (!view)
        view = named(window, "insight-relations-tree");
    if (!view)
        return G_SOURCE_CONTINUE;
    if (!phase)
    {
        if (g_object_get_data(G_OBJECT(window), "insight-db-scanning") ||
            !g_object_get_data(G_OBJECT(window), "insight-db-saved"))
            return G_SOURCE_CONTINUE;
        gtk_window_resize(GTK_WINDOW(window), 1400, 1000);
        sci_set_current_position(doc->editor->sci, sci_get_position_from_line(doc->editor->sci, 4) + 1, FALSE);
        gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), "HDL tree sentinel", -1);
        query("run", 14);
    }
    else if (phase == 1)
    {
        if (!has("leaf") || !has("pulse"))
            return G_SOURCE_CONTINUE;
        g_assert_nonnull(strstr(status(), "2 indexed"));
        GtkTreePath *path = child("pulse");
        gtk_tree_view_expand_row(GTK_TREE_VIEW(view), path, FALSE);
        gtk_tree_path_free(path);
    }
    else if (phase == 2)
    {
        GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(view));
        GtkTreePath *path = child("pulse");
        GtkTreeIter parent, iter;
        g_assert_true(gtk_tree_model_get_iter(model, &parent, path));
        gtk_tree_path_free(path);
        if (!gtk_tree_model_iter_children(model, &iter, &parent))
            return G_SOURCE_CONTINUE;
        gint state = 0;
        gtk_tree_model_get(model, &iter, 11, &state, -1);
        if (state != 4)
            return G_SOURCE_CONTINUE;
        g_assert_false(gtk_tree_model_iter_has_child(model, &iter));
        select_child("pulse", TRUE);
        gchar *text = sci_get_selection_contents(doc->editor->sci);
        g_assert_cmpstr(text, ==, "pulse");
        g_free(text);
        gtk_button_clicked(GTK_BUTTON(required("insight-relation-callees")));
    }
    else if (phase == 3)
    {
        if (strcmp(gtk_entry_get_text(GTK_ENTRY(required("insight-relation-query"))), "pulse") || !has("run"))
            return G_SOURCE_CONTINUE;
        g_assert_cmpint(gtk_combo_box_get_active(GTK_COMBO_BOX(required("insight-relation-mode"))), ==, 14);
        gtk_button_clicked(GTK_BUTTON(required("insight-relation-back")));
    }
    else if (phase == 4)
    {
        if (!has("leaf") || !has("pulse"))
            return G_SOURCE_CONTINUE;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(required("insight-relation-graph-toggle")), TRUE);
        gtk_combo_box_set_active(GTK_COMBO_BOX(required("insight-relation-tree-graph-direction")), 0);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(required("insight-relation-tree-graph-zoom")), 100);
    }
    else if (phase == 5)
    {
        dashed();
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(required("insight-relation-graph-toggle")), FALSE);
        query("run", 15);
    }
    else if (phase == 6)
    {
        if (!has("pulse") || !has("client") || !has("incCaller") || !has("Caller body unknown"))
            return G_SOURCE_CONTINUE;
        g_assert_null(document_find_by_filename(path_inc));
        select_child("incCaller", TRUE);
        GeanyDocument *included = document_get_current();
        g_assert_cmpstr(included->file_name, ==, path_inc);
        g_assert_true(included->file_type == filetypes_lookup_by_name("SystemVerilog"));
        g_assert_true(document_close(included));
        const gchar *extra = "function int extraCaller; extraCaller=P::run(); endfunction\n";
        SEND(doc->editor->sci, SCI_APPENDTEXT, strlen(extra), (sptr_t)extra);
        query("run", 15);
    }
    else if (phase == 7)
    {
        if (!has("extraCaller"))
            return G_SOURCE_CONTINUE;
        SEND(doc->editor->sci, SCI_UNDO, 0, 0);
        sci_set_current_position(doc->editor->sci, sci_get_length(doc->editor->sci), FALSE);
        gint caret = sci_get_current_position(doc->editor->sci);
        select_child("pulse", TRUE);
        g_assert_cmpint(sci_get_current_position(doc->editor->sci), ==, caret);
        gchar **parts = g_strsplit(b, "client", -1);
        gchar *changed = g_strjoinv("freshClient", parts);
        g_assert_true(g_file_set_contents(path_b, changed, -1, NULL));
        g_free(changed);
        g_strfreev(parts);
        query("run", 15);
    }
    else if (phase == 8)
    {
        if (!has("freshClient"))
            return G_SOURCE_CONTINUE;
        g_assert_nonnull(strstr(status(), "1 parsed"));
        query("client", 14);
    }
    else if (phase == 9)
    {
        if (!strstr(status(), "HDL lexical tree:"))
            return G_SOURCE_CONTINUE;
        query("freshClient", 14);
    }
    else
    {
        if (!has("run") || !has("leaf") || !has("missing"))
            return G_SOURCE_CONTINUE;
        GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(view));
        GtkTreeIter iter;
        GtkTreePath *path = child("leaf");
        g_assert_true(gtk_tree_model_get_iter(model, &iter, path));
        gchar *kind = NULL;
        gtk_tree_model_get(model, &iter, 14, &kind, -1);
        g_assert_cmpstr(kind, ==, "@hdlampiguous");
        g_assert_false(gtk_tree_model_iter_has_child(model, &iter));
        g_free(kind);
        gtk_tree_path_free(path);
        gchar *text = sci_get_contents(doc->editor->sci, -1);
        g_assert_cmpstr(text, ==, a);
        g_free(text);
        SEND(doc->editor->sci, SCI_EMPTYUNDOBUFFER, 0, 0);
        document_set_text_changed(doc, FALSE);
        text = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
        g_assert_cmpstr(text, ==, "HDL tree sentinel");
        g_free(text);
        g_assert_false(SEND(doc->editor->sci, SCI_CANUNDO, 0, 0));
        g_print("HDL tree GUI: indexed branches/inc, recursive stop, exact jumps, drill-down/history, rendered dashed edges, live new functions, stale refusal, disk fallback and ambiguous receiver leaves passed\n");
        gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
        return G_SOURCE_REMOVE;
    }
    phase++;
    return G_SOURCE_CONTINUE;
}

/* EN: Seed a real three-file HDL project and isolated profile, then return the native application's test status.
 * RU: Создаёт настоящий HDL-проект из трёх файлов и отдельный профиль, затем возвращает статус теста нативного приложения. */
int main(void)
{
    if (!g_getenv("GEANY_RUN_GUI_TESTS") || !g_getenv("DISPLAY"))
        return 77;
    gchar *directory = g_dir_make_tmp("hdl-tree-native-XXXXXX", NULL);
    gchar *root = g_build_filename(directory, "src", NULL);
    gchar *profile = g_build_filename(directory, "profile", NULL);
    gchar *folder = g_build_filename(profile, "insight", NULL);
    g_assert_cmpint(g_mkdir_with_parents(root, 0700), ==, 0);
    g_assert_cmpint(g_mkdir_with_parents(folder, 0700), ==, 0);
    gchar *settings = g_build_filename(folder, "workbench.conf", NULL);
    g_assert_true(g_file_set_contents(settings, "[workbench]\nversion=1\nfollow=false\nrelation-follow=false\nproject-visible=true\n", -1, NULL));
    gchar *config = g_build_filename(profile, "geany.conf", NULL);
    g_assert_true(g_file_set_contents(config, "[geany]\nconfirm_exit=false\n", -1, NULL));
    path_a = g_build_filename(root, "a.sv", NULL);
    path_b = g_build_filename(root, "b.sv", NULL);
    path_inc = g_build_filename(root, "helpers.inc", NULL);
    g_assert_true(g_file_set_contents(path_a, a, -1, NULL));
    g_assert_true(g_file_set_contents(path_b, b, -1, NULL));
    g_assert_true(g_file_set_contents(path_inc,
        "package R;\ntask incCaller;\n P::run();\nendtask\nendpackage\n", -1, NULL));
    gchar *project = g_build_filename(directory, "calls.geany", NULL);
    gchar *project_text = g_strdup_printf("[project]\nname=HDL tree\nbase_path=%s\n", root);
    g_assert_true(g_file_set_contents(project, project_text, -1, NULL));
    gchar *args[] = {"hdl-call-tree", "--new-instance", "--no-session", "--config", profile, project, path_a, NULL};
    g_timeout_add(100, tick, NULL);
    g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
    return main_lib(7, args);
}
