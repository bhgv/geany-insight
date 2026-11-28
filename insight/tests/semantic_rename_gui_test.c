/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Drive the real native rename command through preview, stale/readonly guards, buffer application, Undo and cancellation.
 * RU: Выполняет настоящую нативную команду: предпросмотр, защиты устаревания/readonly, применение к буферам, Undo и отмену. */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "geany.h"
#include "document.h"
#include "main.h"
#include "filetypes.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <string.h>
#define SEND(s,m,w,l) scintilla_send_message(s,m,w,l)
static GtkWidget *window, *view;
static GeanyDocument *source;
static gchar *root, *a, *b, *header, *bom;
static guint phase;
static gint64 wait_until;
static const gchar *one = "#include \"api.hpp\"\nint compute(int value){return value+1;}\nint caller(){return compute(2);}\nnamespace Other {int compute(){return 9;}}\nint other(){return Other::compute();} // compute stays here\n// unsaved preview input\n";
static const gchar *two = "#include \"api.hpp\"\r\nint user(){return compute(3);}\r\n";
static const gchar *api = "#pragma once\nint compute(int);\n";

/* EN: Find a descendant/menu widget with name under widget; returns a borrowed widget or NULL.
 * RU: Ищет дочерний виджет/меню с name внутри widget; возвращает заимствованный виджет либо NULL. */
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

/* EN: Find the visible production rename window among GTK toplevels; returns a borrowed pointer or NULL.
 * RU: Ищет видимое рабочее окно переименования среди GTK-окон; возвращает заимствованный указатель либо NULL. */
static GtkWidget *rename_window(void)
{
    GList *windows = gtk_window_list_toplevels();
    GtkWidget *found = NULL;
    for (GList *p = windows; p && !found; p = p->next)
        if (gtk_widget_get_visible(p->data) && !g_strcmp0(gtk_widget_get_name(p->data), "insight-rename-window"))
            found = p->data;
    g_list_free(windows);
    return found;
}

/* EN: Assert doc's full editor contents equal expected without modifying selection or Undo state.
 * RU: Проверяет полное совпадение буфера doc с expected без изменения выделения и Undo. */
static void source_is(GeanyDocument *doc, const gchar *expected)
{
    g_assert_nonnull(doc);
    gchar *text = sci_get_contents(doc->editor->sci, -1);
    g_assert_cmpstr(text, ==, expected);
    g_free(text);
}

/* EN: Activate sensitive named button name and report phase if the production UI unexpectedly disabled it.
 * RU: Нажимает доступную именованную кнопку name и сообщает phase при неожиданной недоступности рабочего UI. */
static void click(const gchar *name)
{
    GtkWidget *button = named(view, name);
    g_assert_nonnull(button);
    if (!gtk_widget_get_sensitive(button))
        g_error("Disabled %s at phase %u: %s", name, phase,
            gtk_label_get_text(GTK_LABEL(named(view, "insight-rename-status"))));
    gtk_button_clicked(GTK_BUTTON(button));
}

/* EN: Wait for complete indexing if needed; TRUE means the production plan is applicable, other unexpected failures abort the test.
 * RU: При необходимости ждёт полного индекса; TRUE означает доступный рабочий план, неожиданный отказ завершает тест ошибкой. */
static gboolean ready(void)
{
    if (gtk_widget_get_sensitive(named(view, "insight-rename-apply")))
        return TRUE;
    const gchar *message = gtk_label_get_text(GTK_LABEL(named(view, "insight-rename-status")));
    if (g_str_has_prefix(message, "Project indexing is not ready.") || g_str_has_prefix(message, "Rename requires a complete stable"))
    {
        click("insight-rename-preview");
        return FALSE;
    }
    g_error("Rename preview unavailable at phase %u: %s", phase, message);
    return FALSE;
}

/* EN: Select source a's production occurrence row, proving file/line/column navigation drives both preview panes.
 * RU: Выбирает рабочую строку вхождения файла a, проверяя навигацию по файлу/строке/столбцу в обеих панелях. */
static void choose_source(void)
{
    GtkTreeView *tree = GTK_TREE_VIEW(named(view, "insight-rename-hits"));
    GtkTreeModel *model = gtk_tree_view_get_model(tree);
    g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 4);
    GtkTreeIter iter;
    for (gboolean more = gtk_tree_model_get_iter_first(model, &iter); more; more = gtk_tree_model_iter_next(model, &iter))
    {
        gchar *path = NULL;
        guint line = 0, column = 0;
        gtk_tree_model_get(model, &iter, 0, &path, 1, &line, 2, &column, -1);
        gboolean found = !strcmp(path, a);
        g_free(path);
        if (found)
        {
            g_assert_cmpuint(line, >, 0);
            g_assert_cmpuint(column, >, 0);
            GtkTreePath *row = gtk_tree_model_get_path(model, &iter);
            gtk_tree_view_set_cursor(tree, row, NULL, FALSE);
            gtk_tree_path_free(row);
            return;
        }
    }
    g_error("Missing source occurrence");
}

/* EN: Drive asynchronous GUI phases; data is unused and G_SOURCE_REMOVE means every production assertion passed.
 * RU: Выполняет фазы асинхронного GUI; data не используется, G_SOURCE_REMOVE означает успех всех рабочих проверок. */
static gboolean step(gpointer data)
{
    (void)data;
    if (view && g_object_get_data(G_OBJECT(view), "insight-rename-busy"))
        return G_SOURCE_CONTINUE;
    switch (phase)
    {
        case 0:
            source = document_get_current();
            if (!DOC_VALID(source) || g_strcmp0(source->file_name, a))
                break;
            window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
            sci_set_text(source->editor->sci, one);
            SEND(source->editor->sci, SCI_EMPTYUNDOBUFFER, 0, 0);
            SEND(source->editor->sci, SCI_GOTOPOS, strstr(one, "compute(int value)") - one, 0);
            gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), "rename clipboard marker", -1);
            gtk_menu_item_activate(GTK_MENU_ITEM(named(window, "insight-rename-menu")));
            view = rename_window();
            g_assert_nonnull(view);
            gtk_entry_set_text(GTK_ENTRY(named(view, "insight-rename-name")), "calculate_next");
            click("insight-rename-preview");
            phase++;
            break;
        case 1:
            if (!ready())
                break;
            choose_source();
            source_is(source, one);
            g_assert_false(SEND(source->editor->sci, SCI_CANUNDO, 0, 0));
            g_assert_null(document_find_by_filename(b));
            g_assert_null(document_find_by_filename(header));
            for (guint side = 0; side < 2; side++)
            {
                ScintillaObject *code = SCINTILLA(named(view, side ? "insight-rename-after" : "insight-rename-before"));
                g_assert_true(SEND(code, SCI_GETREADONLY, 0, 0));
                g_assert_cmpint(SEND(code, SCI_GETMARGINWIDTHN, 1, 0), >, 0);
                gchar *text = sci_get_contents(code, -1);
                g_assert_nonnull(strstr(text, side ? "int calculate_next(int value)" : "int compute(int value)"));
                g_assert_nonnull(strstr(text, "Other::compute()"));
                g_assert_nonnull(strstr(text, "// compute stays here"));
                g_assert_cmpint(SEND(code, SCI_GETSTYLEAT, strstr(text, "int compute()") - text, 0), !=,
                    SEND(code, SCI_GETSTYLEAT, strstr(text, "// compute") - text, 0));
                g_free(text);
            }
            g_assert_true(g_file_set_contents(b, "int changed_after_preview;\n", -1, NULL));
            click("insight-rename-apply");
            source_is(source, one);
            g_assert_null(document_find_by_filename(header));
            g_assert_true(g_file_set_contents(b, bom, -1, NULL));
            click("insight-rename-preview");
            phase++;
            break;
        case 2:
            if (!ready())
                break;
            SEND(source->editor->sci, SCI_SETREADONLY, TRUE, 0);
            click("insight-rename-apply");
            source_is(source, one);
            g_assert_null(document_find_by_filename(header));
            SEND(source->editor->sci, SCI_SETREADONLY, FALSE, 0);
            click("insight-rename-preview");
            phase++;
            break;
        case 3:
            if (!ready())
                break;
            click("insight-rename-apply");
            {
                gchar *renamed = sci_get_contents(source->editor->sci, -1);
                g_assert_nonnull(strstr(renamed, "int calculate_next(int value)"));
                g_assert_nonnull(strstr(renamed, "Other::compute()"));
                g_free(renamed);
                GeanyDocument *docs[] = {source, document_find_by_filename(b), document_find_by_filename(header)};
                const gchar *expected[] = {one, two, api};
                for (guint n = 0; n < G_N_ELEMENTS(docs); n++)
                {
                    g_assert_true(DOC_VALID(docs[n]));
                    gchar *text = sci_get_contents(docs[n]->editor->sci, -1);
                    g_assert_nonnull(strstr(text, "calculate_next"));
                    g_free(text);
                    SEND(docs[n]->editor->sci, SCI_UNDO, 0, 0);
                    source_is(docs[n], expected[n]);
                    g_assert_false(SEND(docs[n]->editor->sci, SCI_CANUNDO, 0, 0));
                    document_set_text_changed(docs[n], FALSE);
                }
                gchar *disk = NULL;
                g_assert_true(g_file_get_contents(b, &disk, NULL, NULL));
                g_assert_cmpstr(disk, ==, bom);
                g_free(disk);
                gchar *clipboard = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
                g_assert_cmpstr(clipboard, ==, "rename clipboard marker");
                g_free(clipboard);
            }
            gtk_entry_set_text(GTK_ENTRY(named(view, "insight-rename-name")), "class");
            g_assert_false(gtk_widget_get_sensitive(named(view, "insight-rename-apply")));
            click("insight-rename-preview");
            phase++;
            break;
        case 4:
            g_assert_false(gtk_widget_get_sensitive(named(view, "insight-rename-apply")));
            gtk_entry_set_text(GTK_ENTRY(named(view, "insight-rename-name")), "calculate_final");
            click("insight-rename-preview");
            click("insight-rename-stop");
            phase++;
            break;
        case 5:
            g_assert_false(gtk_widget_get_sensitive(named(view, "insight-rename-apply")));
            source_is(source, one);
            click("insight-rename-preview");
            gtk_widget_destroy(view);
            view = NULL;
            wait_until = g_get_monotonic_time() + G_TIME_SPAN_SECOND;
            phase++;
            break;
        case 6:
            if (g_get_monotonic_time() < wait_until)
                break;
            g_print("Native rename: production menu, complete compiler-bound project preview, unsaved/closed sources, colored numbered read-only panes, unchanged clipboard/Undo, stale/read-only guards, buffer-only apply, one Undo per file, BOM/CRLF disk preservation, identifier rejection, cancellation and close-during-worker passed\n");
            gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
            return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

/* EN: Abort stalled native checks with the current phase; data is unused.
 * RU: Завершает зависшие нативные проверки с текущей phase; data не используется. */
static gboolean timeout(gpointer data)
{
    (void)data;
    g_error("Native rename timed out at phase %u", phase);
    return G_SOURCE_REMOVE;
}

/* EN: Launch a real indexed project with two C++ sources/header and UTF-8 BOM/CRLF closed input; return 77 without GUI opt-in.
 * RU: Запускает настоящий индексируемый проект с двумя C++-исходниками/заголовком и закрытым BOM/CRLF-входом; без GUI возвращает 77. */
int main(void)
{
    #ifndef HAVE_CLANG_CPP
    return 77;
    #endif
    if (!g_getenv("GEANY_RUN_GUI_TESTS") || !g_getenv("DISPLAY"))
        return 77;
    gchar *dir = g_dir_make_tmp("semantic-rename-native-XXXXXX", NULL);
    root = g_build_filename(dir, "source", NULL);
    g_assert_cmpint(g_mkdir(root, 0700), ==, 0);
    a = g_build_filename(root, "a.cpp", NULL);
    b = g_build_filename(root, "b.cpp", NULL);
    header = g_build_filename(root, "api.hpp", NULL);
    bom = g_strconcat("\357\273\277", two, NULL);
    g_assert_true(g_file_set_contents(a, "#include \"api.hpp\"\nint compute(int value){return value+1;}\n", -1, NULL));
    g_assert_true(g_file_set_contents(b, bom, -1, NULL));
    g_assert_true(g_file_set_contents(header, api, -1, NULL));
    gchar *profile = g_build_filename(dir, "profile", NULL);
    gchar *project = g_build_filename(dir, "fixture.geany", NULL);
    gchar *settings = g_strdup_printf("[project]\nname=Rename fixture\nbase_path=%s\n[insight-project-files]\nversion=1\nautomatic=true\nexclude-masks=\nfiles=\ntrees=\nexcluded-files=\nexcluded-trees=\n", root);
    g_assert_true(g_file_set_contents(project, settings, -1, NULL));
    g_free(settings);
    gchar *args[] = {"semantic-rename-native", "--new-instance", "--no-session", "--config", profile, project, a, NULL};
    g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
    g_timeout_add(100, step, NULL);
    g_timeout_add_seconds(80, timeout, NULL);
    return main_lib(7, args);
}
