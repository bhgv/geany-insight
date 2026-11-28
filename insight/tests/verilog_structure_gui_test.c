/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise actual HDL structural menus, guarded symbol editing, sizes and asynchronous Overview ranges in the complete editor.
 * RU: Проверяет настоящие структурные меню HDL, защищённые правки символов, размеры и асинхронные диапазоны обзора в полном редакторе. */
#include "geany.h"
#include "document.h"
#include "main.h"
#include "filetypes.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <glib/gstdio.h>
#include <gdk/gdkkeysyms.h>
#include <string.h>
#define SEND(s,m,w,l) scintilla_send_message(s,m,w,l)
static GtkWidget *window;
static GeanyDocument *doc;
static gchar *directory, *source, *sv, *inc;
static guint phase, ticks;
static gboolean pasted;
static const gchar *verilog =
    "module range_demo;\n"
    "  function automatic integer add_one(input integer x);\n"
    "    // endfunction in a comment\n"
    "    begin : body\n"
    "      case (x)\n"
    "        0: add_one=1;\n"
    "        default: add_one=x+1;\n"
    "      endcase\n"
    "    end : body\n"
    "  endfunction : add_one\n"
    "\n"
    "  task pulse;\n"
    "    fork\n"
    "      begin\n"
    "        $display(\"join endtask\");\n"
    "      end\n"
    "    join_none\n"
    "    disable fork;\n"
    "  endtask : pulse\n"
    "endmodule : range_demo\n";
static const gchar *systemverilog =
    "package pkg;\n"
    "  class Worker;\n"
    "    extern function int prototype(input int x);\n"
    "    function int good(input int x);\n"
    "      return x;\n"
    "    endfunction : good\n"
    "  endclass : Worker\n"
    "endpackage : pkg\n";

/* EN: Find borrowed widget name under root, including menu subtrees; NULL when absent.
 * RU: Находит заимствованный элемент name под root с подменю; NULL при отсутствии. */
static GtkWidget *find(GtkWidget *root, const gchar *name)
{
    if (!g_strcmp0(gtk_widget_get_name(root), name))
        return root;
    if (GTK_IS_MENU_ITEM(root))
    {
        GtkWidget *sub = gtk_menu_item_get_submenu(GTK_MENU_ITEM(root));
        GtkWidget *found = sub ? find(sub, name) : NULL;
        if (found)
            return found;
    }
    if (!GTK_IS_CONTAINER(root))
        return NULL;
    GList *children = gtk_container_get_children(GTK_CONTAINER(root));
    GtkWidget *found = NULL;
    for (GList *p = children; p && !found; p = p->next)
        found = find(p->data, name);
    g_list_free(children);
    return found;
}

/* EN: Borrow a required name in root, reporting phase when missing.
 * RU: Заимствует обязательный name в root, сообщая phase при отсутствии. */
static GtkWidget *required(GtkWidget *root, const gchar *name)
{
    GtkWidget *widget = find(root, name);
    if (!widget)
        g_error("Missing %s in HDL GUI phase %u", name, phase);
    return widget;
}

/* EN: Find a live top-level window by name; return borrowed widget or NULL.
 * RU: Находит действующее окно верхнего уровня name; заимствованный элемент либо NULL. */
static GtkWidget *top(const gchar *name)
{
    GList *windows = gtk_window_list_toplevels();
    GtkWidget *found = NULL;
    for (GList *p = windows; p; p = p->next)
        if (!g_strcmp0(gtk_widget_get_name(p->data), name))
            found = p->data;
    g_list_free(windows);
    return found;
}

/* EN: Activate the real main-window menu name.
 * RU: Активирует настоящую команду name главного окна. */
static void action(const gchar *name)
{
    gtk_menu_item_activate(GTK_MENU_ITEM(required(window, name)));
}

/* EN: Place an ordinary caret in doc on zero-based line plus column.
 * RU: Ставит обычный курсор doc на строку line от нуля плюс column. */
static void caret(gint line, gint column)
{
    sci_set_current_position(doc->editor->sci, sci_get_position_from_line(doc->editor->sci, line) + column, FALSE);
}

/* EN: Require current selection to equal text exactly, including whitespace and line endings.
 * RU: Требует точного совпадения выделения с text, включая пробелы и окончания строк. */
static void selected(const gchar *text)
{
    gchar *actual = sci_get_selection_contents(doc->editor->sci);
    g_assert_cmpstr(actual, ==, text);
    g_free(actual);
}

/* EN: Snapshot source and compare with text; no disk writes occur.
 * RU: Сверяет снимок исходника с text; запись на диск не выполняется. */
static void contents(const gchar *text)
{
    gchar *actual = sci_get_contents(doc->editor->sci, -1);
    g_assert_cmpstr(actual, ==, text);
    g_free(actual);
}

/* EN: Return an owned complete-line slice first..last from text (zero-based, last inclusive).
 * RU: Возвращает собственный срез полных строк first..last из text (от нуля, last включительно). */
static gchar *lines(const gchar *text, guint first, guint last)
{
    const gchar *a = text, *z = text;
    for (guint i = 0; i < first; i++)
        a = strchr(a, '\n') + 1;
    z = a;
    for (guint i = first; i <= last; i++)
        z = strchr(z, '\n') + 1;
    return g_strndup(a, z - a);
}

/* EN: Assert actual clipboard equals text after a copy/cut; caller owns no clipboard data.
 * RU: Проверяет фактический буфер обмена против text после копирования/вырезания; данные буфера не принадлежат вызывающему. */
static void clipboard(const gchar *text)
{
    gchar *actual = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
    g_assert_cmpstr(actual, ==, text);
    g_free(actual);
}

/* EN: Read rendered Overview alpha on line; zero while pane/ranges are not yet ready.
 * RU: Читает нарисованную альфу обзора на line; ноль, пока панель/диапазоны не готовы. */
static guint alpha(gint line)
{
    GtkWidget *parent = gtk_widget_get_parent(GTK_WIDGET(doc->editor->sci));
    if (!GTK_IS_PANED(parent))
        return 0;
    GtkWidget *host = gtk_paned_get_child2(GTK_PANED(parent));
    GtkWidget *shade = host ? find(host, "insight-overview-markers") : NULL;
    if (!shade)
        return 0;
    ScintillaObject *map = SCINTILLA(gtk_bin_get_child(GTK_BIN(host)));
    gint row = SEND(map, SCI_DOCLINEFROMVISIBLE, SEND(map, SCI_GETFIRSTVISIBLELINE, 0, 0), 0);
    gint height = SEND(map, SCI_TEXTHEIGHT, 0, 0), y = (line - row) * height + height / 2;
    gint width = gtk_widget_get_allocated_width(shade), total = gtk_widget_get_allocated_height(shade);
    if (y < 0 || y >= total || width <= 10)
        return 0;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, total);
    cairo_t *cr = cairo_create(surface);
    gtk_widget_draw(shade, cr);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    guint32 pixel = *(guint32 *)(cairo_image_surface_get_data(surface) + y * cairo_image_surface_get_stride(surface) + 40);
    cairo_surface_destroy(surface);
    return pixel >> 24;
}

/* EN: Query real Symbol Info for name and require a function/definition size of count lines, then close it.
 * RU: Запрашивает настоящий Symbol Info для name и требует размер функции/определения count строк, затем закрывает окно. */
static void info_size(const gchar *name, guint count, gboolean function)
{
    action("insight-symbol-info-command");
    GtkWidget *info = top("insight-symbol-info-window");
    g_assert_nonnull(info);
    GtkWidget *query = required(info, "insight-symbol-info-query");
    gtk_entry_set_text(GTK_ENTRY(query), name);
    g_signal_emit_by_name(query, "activate");
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(required(info, "insight-symbol-info-details")));
    GtkTextIter a, z;
    gtk_text_buffer_get_bounds(buffer, &a, &z);
    gchar *text = gtk_text_buffer_get_text(buffer, &a, &z, FALSE);
    gchar *expected = g_strdup_printf("%s size (lines): %u", function ? "Function" : "Definition", count);
    g_assert_nonnull(strstr(text, expected));
    g_free(text);
    g_free(expected);
    gtk_widget_destroy(info);
}

/* EN: Invalidate the real Paste Symbol preview before Apply; unused data, REMOVE after response.
 * RU: Делает настоящий предпросмотр Paste Symbol устаревшим перед Apply; data не используется, REMOVE после ответа. */
static gboolean invalidate_paste(gpointer data)
{
    (void)data;
    GtkWidget *dialog = top("insight-paste-symbol-dialog");
    if (!dialog)
        return G_SOURCE_CONTINUE;
    const gchar *suffix = "// manual change\n";
    SEND(doc->editor->sci, SCI_APPENDTEXT, strlen(suffix), (sptr_t)suffix);
    pasted = TRUE;
    gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_APPLY);
    return G_SOURCE_REMOVE;
}

/* EN: Reset fixture source text and its undo/savepoint state for an independent refusal case.
 * RU: Сбрасывает текст исходника проверки и его Undo/точку сохранения для независимого отказного сценария. */
static void baseline(const gchar *text)
{
    SEND(doc->editor->sci, SCI_SETUNDOCOLLECTION, FALSE, 0);
    sci_set_text(doc->editor->sci, text);
    SEND(doc->editor->sci, SCI_EMPTYUNDOBUFFER, 0, 0);
    SEND(doc->editor->sci, SCI_SETUNDOCOLLECTION, TRUE, 0);
    document_set_text_changed(doc, FALSE);
}

/* EN: Advance actual HDL GUI scenarios; unused data, ticks bound initialization and asynchronous range waits.
 * RU: Продвигает настоящие GUI-сценарии HDL; data не используется, ticks ограничивает инициализацию и ожидание диапазонов. */
static gboolean step(gpointer data)
{
    (void)data;
    static guint previous = G_MAXUINT;
    if (previous != phase)
    {
        g_printerr("HDL structure GUI phase %u\n", phase);
        previous = phase;
    }
    if (++ticks > 300)
        g_error("HDL GUI timeout phase %u", phase);
    if (!doc)
        doc = document_get_current();
    if (!doc)
        return G_SOURCE_CONTINUE;
    window = gtk_widget_get_toplevel(GTK_WIDGET(doc->editor->sci));
    if (!find(window, "insight-select-function"))
        return G_SOURCE_CONTINUE;
    ScintillaObject *sci = doc->editor->sci;
    if (phase == 0)
    {
        gtk_window_resize(GTK_WINDOW(window), 1200, 900);
        caret(6, 12);
    }
    else if (phase == 1)
    {
        if (!alpha(6))
            return G_SOURCE_CONTINUE;
        g_assert_cmpuint(alpha(14), ==, 0);
        action("insight-select-function");
        gchar *body = lines(verilog, 1, 9);
        body[strlen(body) - 1] = 0;
        selected(body);
        g_free(body);
        caret(6, 12);
        action("insight-select-enclosing-block");
        gchar *part = g_strndup(strstr(verilog, "case (x)"), strstr(verilog, "endcase") - strstr(verilog, "case (x)") + 7);
        selected(part);
        g_free(part);
        action("insight-select-enclosing-block");
        action("insight-select-enclosing-block");
        action("insight-select-enclosing-block");
        gchar *all = g_strndup(verilog, strlen(verilog) - 1);
        selected(all);
        g_free(all);
        action("insight-shrink-structural-selection");
        g_assert_cmpint(sci_get_selection_start(sci), ==, sci_get_position_from_line(sci, 1) + 2);
        caret(6, 12);
        action("insight-copy-symbol");
        part = lines(verilog, 1, 9);
        clipboard(part);
        action("insight-duplicate-symbol");
        selected(part);
        gsize offset = strstr(verilog, "\n\n  task") - verilog + 1;
        gchar *prefix = g_strndup(verilog, offset);
        gchar *duplicated = g_strconcat(prefix, part, verilog + offset, NULL);
        contents(duplicated);
        SEND(sci, SCI_UNDO, 0, 0);
        contents(verilog);
        SEND(sci, SCI_REDO, 0, 0);
        contents(duplicated);
        SEND(sci, SCI_UNDO, 0, 0);
        contents(verilog);
        g_free(duplicated);
        g_free(prefix);
        g_free(part);
        info_size("add_one", 9, TRUE);
        info_size("pulse", 8, TRUE);
        info_size("range_demo", 20, FALSE);
    }
    else if (phase == 2)
    {
        caret(12, 4);
    }
    else if (phase == 3)
    {
        if (!alpha(14))
            return G_SOURCE_CONTINUE;
        g_assert_cmpuint(alpha(6), ==, 0);
        caret(0, 2);
        action("insight-copy-symbol");
        clipboard(verilog);
        action("insight-cut-symbol");
        contents("");
        SEND(sci, SCI_UNDO, 0, 0);
        contents(verilog);
        caret(6, 8);
        doc->readonly = TRUE;
        SEND(sci, SCI_SETREADONLY, TRUE, 0);
        action("insight-copy-symbol");
        action("insight-duplicate-symbol");
        contents(verilog);
        doc->readonly = FALSE;
        SEND(sci, SCI_SETREADONLY, FALSE, 0);
        g_timeout_add(50, invalidate_paste, NULL);
        gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), "task pasted;\nendtask\n", -1);
        action("insight-paste-symbol");
    }
    else if (phase == 4)
    {
        if (!pasted)
            return G_SOURCE_CONTINUE;
        gchar *changed = g_strconcat(verilog, "// manual change\n", NULL);
        contents(changed);
        g_free(changed);
        baseline("module M;\n function int broken();\n begin\n broken=1;\n endfunction\nendmodule\n");
        caret(3, 2);
        gint position = sci_get_current_position(sci);
        action("insight-select-function");
        g_assert_cmpint(sci_get_current_position(sci), ==, position);
        action("insight-duplicate-symbol");
        g_assert_false(SEND(sci, SCI_CANUNDO, 0, 0));
        baseline(verilog);
        doc = document_open_file(sv, FALSE, NULL, NULL);
        g_assert_nonnull(doc);
    }
    else if (phase == 5)
    {
        caret(0, 0);
        g_assert_true(gtk_accel_groups_activate(G_OBJECT(window), GDK_KEY_Page_Down, GDK_CONTROL_MASK | GDK_MOD1_MASK));
        g_assert_cmpint(sci_get_current_line(sci), ==, 3);
        action("insight-select-function");
        gchar *body = lines(systemverilog, 3, 5);
        body[strlen(body) - 1] = 0;
        selected(body);
        g_free(body);
        caret(1, 3);
        action("insight-copy-symbol");
        body = lines(systemverilog, 1, 6);
        clipboard(body);
        action("insight-duplicate-symbol");
        selected(body);
        SEND(sci, SCI_UNDO, 0, 0);
        contents(systemverilog);
        g_free(body);
        info_size("Worker", 6, FALSE);
        caret(0, 1);
        action("insight-copy-symbol");
        clipboard(systemverilog);
        baseline("module M;\n`ifdef FLAG\nfunction int f; f=1; endfunction\n`endif\nendmodule\n");
        caret(0, 1);
        action("insight-duplicate-symbol");
        g_assert_false(SEND(sci, SCI_CANUNDO, 0, 0));
        baseline(systemverilog);
        doc = document_open_file(inc, FALSE, filetypes_lookup_by_name("Verilog"), NULL);
    }
    else if (phase == 6)
    {
        caret(1, 2);
        action("insight-select-function");
        selected("function [7:0] inc_fn;\n inc_fn=`CPU_R_START + 8'hff;\nendfunction : inc_fn");
        gchar *text = NULL;
        g_assert_true(g_file_get_contents(source, &text, NULL, NULL));
        g_assert_cmpstr(text, ==, verilog);
        g_free(text);
        g_print("HDL GUI: Verilog/SystemVerilog/inc, keyword expansion/shrink, function/task navigation, function/module/class/package copy/edit, one Undo/Redo, read-only/incomplete/macro/stale guards, sizes and rendered Overview ranges passed\n");
        gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
        return G_SOURCE_REMOVE;
    }
    phase++;
    return G_SOURCE_CONTINUE;
}

/* EN: Seed HDL fixtures and an isolated profile, then execute real editor integration scenarios under a display.
 * RU: Создаёт HDL-примеры и изолированный профиль, затем выполняет интеграционные сценарии настоящего редактора с дисплеем. */
int main(void)
{
    if (!g_getenv("GEANY_RUN_GUI_TESTS") || !g_getenv("DISPLAY"))
        return 77;
    directory = g_dir_make_tmp("hdl-structure-XXXXXX", NULL);
    gchar *profile = g_build_filename(directory, "profile", NULL);
    gchar *folder = g_build_filename(profile, "insight", NULL);
    g_assert_cmpint(g_mkdir_with_parents(folder, 0700), ==, 0);
    gchar *settings = g_build_filename(folder, "workbench.conf", NULL);
    g_assert_true(g_file_set_contents(settings, "[workbench]\noverview-visibility-policy=1\noverview-visible=true\nversion=1\nfollow=false\nrelation-follow=false\nproject-visible=true\noverview-selection=false\noverview-viewport=false\noverview-bookmarks=false\noverview-changes=false\noverview-function=true\noverview-all-functions=false\noverview-scale=50\n", -1, NULL));
    gchar *config = g_build_filename(profile, "geany.conf", NULL);
    g_assert_true(g_file_set_contents(config, "[geany]\nconfirm_exit=false\n", -1, NULL));
    source = g_build_filename(directory, "ranges.v", NULL);
    sv = g_build_filename(directory, "ranges.sv", NULL);
    inc = g_build_filename(directory, "helpers.inc", NULL);
    g_assert_true(g_file_set_contents(source, verilog, -1, NULL));
    g_assert_true(g_file_set_contents(sv, systemverilog, -1, NULL));
    g_assert_true(g_file_set_contents(inc, "function [7:0] inc_fn;\n inc_fn=`CPU_R_START + 8'hff;\nendfunction : inc_fn\n", -1, NULL));
    gchar *argv[] = {"hdl-structure-native", "--new-instance", "--no-session", "--config", profile, source, NULL};
    g_timeout_add(200, step, NULL);
    g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
    return main_lib(6, argv);
}
