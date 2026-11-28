/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise HDL Calls, enclosing tracking, live/disk/indexed call sites, guarded navigation and cache migration in the real editor.
 * RU: Проверяет HDL Calls, слежение, места вызова в буфере/файлах/индексе, защиту переходов и миграцию кэша настоящего редактора. */
#include "geany.h"
#include "document.h"
#include "editor.h"
#include "filetypes.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "../desktop/project_db.h"
#include <glib/gstdio.h>
#include <string.h>
#define SEND(s, m, w, l) scintilla_send_message((s), (m), (w), (l))
#include "hdl-calls/fixtures.inc"
static GtkWidget *window, *view;
static GeanyDocument *source_doc;
static guint phase, ticks;
static const gchar *role;

/* EN: Find widget name recursively below parent, including menu subtrees; NULL if absent.
 * RU: Рекурсивно находит виджет name внутри parent, включая подменю; NULL при отсутствии. */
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

/* EN: Return required production widget name from window; missing widgets fail the test.
 * RU: Возвращает обязательный настоящий виджет name из window; отсутствие завершает тест. */
static GtkWidget *required(const gchar *name)
{
    GtkWidget *widget = named(window, name);
    g_assert_nonnull(widget);
    return widget;
}

/* EN: Read current relation status; returned text belongs to GTK.
 * RU: Читает текущий статус связей; текст принадлежит GTK. */
static const gchar *status(void)
{
    return gtk_label_get_text(GTK_LABEL(required("insight-relation-status")));
}

/* EN: Return visible relation rows, optionally counting only exact symbol name; no selection changes.
 * RU: Возвращает число видимых строк связей, необязательно только с точным name; выделение не меняется. */
static guint rows(const gchar *name)
{
    GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(view));
    guint count = 0;
    GtkTreeIter iter;
    for (gboolean ok = gtk_tree_model_get_iter_first(model, &iter); ok; ok = gtk_tree_model_iter_next(model, &iter))
    {
        gchar *symbol = NULL;
        gtk_tree_model_get(model, &iter, 7, &symbol, -1);
        if (!name || !g_strcmp0(name, symbol))
            count++;
        g_free(symbol);
    }
    return count;
}

/* EN: Start query in mode with current-buffer option buffer, using real controls and Enter.
 * RU: Запускает query в mode с опцией текущего буфера buffer настоящими элементами и Enter. */
static void query(const gchar *name, gint mode, gboolean buffer)
{
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(required("insight-relations-follow")), FALSE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(required("insight-relation-current-buffer")), buffer);
    gtk_combo_box_set_active(GTK_COMBO_BOX(required("insight-relation-mode")), mode);
    GtkWidget *entry = required("insight-relation-query");
    gtk_entry_set_text(GTK_ENTRY(entry), name);
    g_signal_emit_by_name(entry, "activate");
}

/* EN: Move doc's caret to whitespace before needle in its current text and focus the editor.
 * RU: Перемещает курсор doc в пробелы перед needle в текущем тексте и фокусирует редактор. */
static void caret(GeanyDocument *doc, const gchar *needle)
{
    gchar *text = sci_get_contents(doc->editor->sci, -1);
    const gchar *at = strstr(text, needle);
    g_assert_nonnull(at);
    gint line = sci_get_line_from_position(doc->editor->sci, at - text);
    sci_set_current_position(doc->editor->sci, sci_get_position_from_line(doc->editor->sci, line) + 1, FALSE);
    gtk_widget_grab_focus(GTK_WIDGET(doc->editor->sci));
    g_free(text);
}

/* EN: Activate the exact path/symbol result and return whether found; source guards remain in production callbacks.
 * RU: Активирует результат с точными path/symbol и возвращает наличие; защиту исходника выполняют настоящие обработчики. */
static gboolean activate(const gchar *path, const gchar *symbol)
{
    GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(view));
    GtkTreeIter iter;
    for (gboolean ok = gtk_tree_model_get_iter_first(model, &iter); ok; ok = gtk_tree_model_iter_next(model, &iter))
    {
        gchar *file = NULL, *name = NULL;
        gtk_tree_model_get(model, &iter, 1, &file, 7, &name, -1);
        gboolean match = !g_strcmp0(file, path) && !g_strcmp0(name, symbol);
        g_free(file);
        g_free(name);
        if (match)
        {
            GtkTreePath *row = gtk_tree_model_get_path(model, &iter);
            gtk_tree_view_row_activated(GTK_TREE_VIEW(view), row, gtk_tree_view_get_column(GTK_TREE_VIEW(view), 0));
            gtk_tree_path_free(row);
            return TRUE;
        }
    }
    return FALSE;
}

/* EN: Verify every pulse result points exactly at its source bytes with correct line/UTF-8 column and digest.
 * RU: Проверяет точные исходные байты, строку/UTF-8 столбец и дайджест каждого результата pulse. */
static void coordinates(void)
{
    GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(view));
    GtkTreeIter iter;
    for (gboolean ok = gtk_tree_model_get_iter_first(model, &iter); ok; ok = gtk_tree_model_iter_next(model, &iter))
    {
        gchar *path = NULL, *digest = NULL;
        gulong line = 0, start = 0, end = 0, column = 0;
        gtk_tree_model_get(model, &iter, 1, &path, 2, &line, 3, &start, 4, &end, 6, &digest, 9, &column, -1);
        gchar *text = NULL;
        g_assert_true(g_file_get_contents(path, &text, NULL, NULL));
        g_assert_cmpuint(end - start, ==, 5);
        g_assert_cmpmem(text + start, 5, "pulse", 5);
        gchar *actual = g_compute_checksum_for_string(G_CHECKSUM_SHA256, text, -1);
        g_assert_cmpstr(digest, ==, actual);
        gulong number = 1;
        gsize first = 0;
        for (gsize n = 0; n < start; n++)
            if (text[n] == '\n')
            {
                number++;
                first = n + 1;
            }
        g_assert_cmpuint(line, ==, number);
        g_assert_cmpuint(column, ==, g_utf8_strlen(text + first, start - first) + 1);
        g_free(actual);
        g_free(text);
        g_free(path);
        g_free(digest);
    }
}

/* EN: Quit through the application after checking clipboard and untouched source/Undo state.
 * RU: Выходит через приложение после проверки буфера обмена и неизменности исходника/Undo. */
static gboolean finish(void)
{
    gchar *text = sci_get_contents(source_doc->editor->sci, -1);
    g_assert_cmpstr(text, ==, verilog);
    g_assert_false(source_doc->changed);
    g_assert_false(SEND(source_doc->editor->sci, SCI_CANUNDO, 0, 0));
    g_free(text);
    text = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
    g_assert_cmpstr(text, ==, "HDL Calls clipboard sentinel");
    g_free(text);
    g_print("HDL Calls GUI %s: real Calls/tracking, live and closed/indexed call sites, exact locations and source guards passed\n", role);
    gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
    return G_SOURCE_REMOVE;
}

/* EN: Advance native HDL scenarios; unused data, ticks bound waits and status/phase diagnose a stalled worker.
 * RU: Продвигает нативные HDL-сценарии; data не используется, ticks ограничивает ожидания, статус/phase объясняют зависание. */
static gboolean tick(gpointer data)
{
    (void)data;
    if (++ticks > 400)
        g_error("HDL Calls %s timeout phase %u: %s", role, phase, window ? status() : "no window");
    if (!source_doc)
        source_doc = document_get_current();
    if (!source_doc)
        return G_SOURCE_CONTINUE;
    window = gtk_widget_get_toplevel(GTK_WIDGET(source_doc->editor->sci));
    if (!view)
        view = named(window, "insight-relations");
    if (!view)
        return G_SOURCE_CONTINUE;
    if (!phase)
    {
        if (g_object_get_data(G_OBJECT(window), "insight-db-scanning") ||
            !g_object_get_data(G_OBJECT(window), "insight-db-saved"))
            return G_SOURCE_CONTINUE;
        guint parsed = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(window), "insight-db-parsed")) - 1;
        guint reused = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(window), "insight-db-reused")) - 1;
        g_assert_cmpuint(parsed, ==, !strcmp(role, "warm") ? 0 : 3);
        g_assert_cmpuint(reused, ==, !strcmp(role, "warm") ? 3 : 0);
        gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), "HDL Calls clipboard sentinel", -1);
        g_assert_cmpstr(source_doc->file_name, ==, v);
        g_assert_null(document_find_by_filename(inc));
        query("pulse", 7, FALSE);
    }
    else if (phase == 1)
    {
        if (!strstr(status(), "files scanned") || rows(NULL) != 6)
            return G_SOURCE_CONTINUE;
        coordinates();
        if (strcmp(role, "create"))
        {
            g_assert_true(activate(inc, "pulse"));
            GeanyDocument *doc = document_get_current();
            g_assert_cmpstr(doc->file_name, ==, inc);
            g_assert_true(doc->file_type == filetypes_lookup_by_name("SystemVerilog"));
            /* EN: Keep the include closed for the next project's session and indexed-search prerequisite.
             * RU: Оставляем include закрытым для следующего сеанса проекта и проверки индексного поиска. */
            g_assert_true(document_close(doc));
            return finish();
        }
        caret(source_doc, "compute = helper");
        query("compute", 6, FALSE);
        g_assert_cmpuint(rows(NULL), ==, 6);
        g_assert_cmpuint(rows("pulse"), ==, 3);
        g_assert_cmpuint(rows("helper"), ==, 1);
        g_assert_cmpuint(rows("$display"), ==, 1);
        g_assert_cmpuint(rows("odd.name"), ==, 1);
        g_assert_true(activate(v, "helper"));
        gchar *selected = sci_get_selection_contents(source_doc->editor->sci);
        g_assert_cmpstr(selected, ==, "helper");
        g_free(selected);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(required("insight-relation-enclosing")), TRUE);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(required("insight-relations-follow")), TRUE);
        caret(source_doc, "// empty task");
    }
    else if (phase == 2)
    {
        if (strcmp(gtk_entry_get_text(GTK_ENTRY(required("insight-relation-query"))), "pulse") || rows(NULL))
            return G_SOURCE_CONTINUE;
        g_assert_nonnull(strstr(status(), "0 lexical call sites"));
        GeanyDocument *doc = document_open_file(sv, FALSE, NULL, NULL);
        g_assert_nonnull(doc);
        caret(doc, "choose=first_callee");
    }
    else if (phase == 3)
    {
        if (rows("first_callee") != 1 || rows(NULL) != 2)
            return G_SOURCE_CONTINUE;
        caret(document_get_current(), "choose=second_callee");
    }
    else if (phase == 4)
    {
        if (rows("second_callee") != 1 || rows(NULL) != 1)
            return G_SOURCE_CONTINUE;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(required("insight-relations-follow")), FALSE);
        caret(document_get_current(), "choose=first_callee");
    }
    else if (phase == 5)
    {
        g_assert_cmpuint(rows("second_callee"), ==, 1);
        document_open_file(v, FALSE, NULL, NULL);
        query("$display", 7, TRUE);
    }
    else if (phase == 6)
    {
        if (!strstr(status(), "files scanned") || rows("$display") != 1)
            return G_SOURCE_CONTINUE;
        query("\\odd.name", 7, TRUE);
    }
    else if (phase == 7)
    {
        if (!strstr(status(), "files scanned") || rows("odd.name") != 1)
            return G_SOURCE_CONTINUE;
        query("pulse", 7, TRUE);
    }
    else if (phase == 8)
    {
        if (!strstr(status(), "files scanned") || rows(NULL) != 4)
            return G_SOURCE_CONTINUE;
        const gchar *extra = "initial pulse;\n";
        SEND(source_doc->editor->sci, SCI_APPENDTEXT, strlen(extra), (sptr_t)extra);
        query("pulse", 7, FALSE);
    }
    else if (phase == 9)
    {
        if (!strstr(status(), "files scanned") || rows(NULL) != 7)
            return G_SOURCE_CONTINUE;
        SEND(source_doc->editor->sci, SCI_UNDO, 0, 0);
        query("compute", 6, FALSE);
        const gchar *suffix = "// changed after search\n";
        SEND(source_doc->editor->sci, SCI_APPENDTEXT, strlen(suffix), (sptr_t)suffix);
        sci_set_current_position(source_doc->editor->sci, sci_get_length(source_doc->editor->sci), FALSE);
        gint position = sci_get_current_position(source_doc->editor->sci);
        g_assert_true(activate(v, "helper"));
        g_assert_cmpint(sci_get_current_position(source_doc->editor->sci), ==, position);
        SEND(source_doc->editor->sci, SCI_UNDO, 0, 0);
        SEND(source_doc->editor->sci, SCI_EMPTYUNDOBUFFER, 0, 0);
        document_set_text_changed(source_doc, FALSE);
        return finish();
    }
    phase++;
    return G_SOURCE_CONTINUE;
}

/* EN: Run cold/warm/migrated editor processes from argv and inspect the actual saved index between runs; return application status.
 * RU: Запускает редактор из argv с холодным/повторным/старым кэшем и проверяет настоящую базу между запусками; возвращает код приложения. */
int main(int argc, char **argv)
{
    if (!g_getenv("GEANY_RUN_GUI_TESTS") || !g_getenv("DISPLAY"))
        return 77;
    role = g_getenv("INSIGHT_HDL_CALL_TEST_ROLE");
    if (!role)
    {
        directory = g_dir_make_tmp("hdl-calls-native-XXXXXX", NULL);
        fixture_paths();
        fixture_seed();
        const gchar *roles[] = {"create", "warm", "migrate"};
        for (guint n = 0; n < G_N_ELEMENTS(roles); n++)
        {
            gchar **env = g_get_environ();
            env = g_environ_setenv(env, "INSIGHT_HDL_CALL_TEST_ROLE", roles[n], TRUE);
            env = g_environ_setenv(env, "INSIGHT_HDL_CALL_TEST_DIRECTORY", directory, TRUE);
            gchar *args[] = {argv[0], "--new-instance", "--no-session", "--config", profile, project, v, NULL};
            gint result = 0;
            GError *error = NULL;
            g_assert_true(g_spawn_sync(NULL, args, env, 0, NULL, NULL, NULL, NULL, &result, &error));
            g_assert_no_error(error);
            g_assert_true(g_spawn_check_wait_status(result, &error));
            g_assert_no_error(error);
            g_strfreev(env);
            fixture_database(n == 1);
        }
        g_print("HDL call database: stored bare task sites, source digests, include language, zero-parse warm restore and HDL cache migration passed\n");
        return 0;
    }
    directory = g_strdup(g_getenv("INSIGHT_HDL_CALL_TEST_DIRECTORY"));
    fixture_paths();
    g_timeout_add(100, tick, NULL);
    g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
    return main_lib(argc, argv);
}
