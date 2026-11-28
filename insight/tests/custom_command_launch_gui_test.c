/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercise saved launch policies against real files, save hooks, bulk/selection snapshots and completion buffers.
 * RU: Проверяет сохраняемые режимы запуска с реальными файлами, хуками записи, снимками файлов/выделения и буферами вывода. */
#include "geany.h"
#include "document.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <glib/gstdio.h>
#include <string.h>
#define SEND(s,m,w,l) scintilla_send_message(s,m,w,l)
static GtkWidget *window, *tool, *notebook;
static GeanyDocument *first, *second, *generated;
static gchar *directory, *path_a, *path_b, *counter, *mode_file, *report;
static guint phase, ticks, hook_mode;

/* EN: Find a borrowed named widget below root, following menu subtrees; NULL when absent.
 * RU: Находит заимствованный name под root с обходом подменю; NULL при отсутствии. */
static GtkWidget *find(GtkWidget *root, const gchar *name)
{
    if (!g_strcmp0(gtk_widget_get_name(root), name))
        return root;
    if (GTK_IS_MENU_ITEM(root))
    {
        GtkWidget *menu = gtk_menu_item_get_submenu(GTK_MENU_ITEM(root));
        GtkWidget *found = menu ? find(menu, name) : NULL;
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

/* EN: Return the borrowed named command window, or NULL while closed.
 * RU: Возвращает заимствованное окно команд либо NULL при закрытии. */
static GtkWidget *top(void)
{
    GList *all = gtk_window_list_toplevels();
    GtkWidget *found = NULL;
    for (GList *p = all; p; p = p->next)
        if (!g_strcmp0(gtk_widget_get_name(p->data), "insight-custom-commands"))
            found = p->data;
    g_list_free(all);
    return found;
}

/* EN: Require control name in root, reporting the active phase on failure.
 * RU: Требует элемент name в root, сообщая текущий этап при ошибке. */
static GtkWidget *required(GtkWidget *root, const gchar *name)
{
    GtkWidget *found = find(root, name);
    if (!found)
        g_error("Missing %s in launch policy phase %u", name, phase);
    return found;
}

/* EN: Click a real tool button name.
 * RU: Нажимает настоящую кнопку name инструмента. */
static void click(const gchar *name)
{
    gtk_button_clicked(GTK_BUTTON(required(tool, name)));
}

/* EN: Activate doc's real notebook page without relying on private application globals.
 * RU: Активирует настоящую страницу doc без обращения к частным глобальным переменным приложения. */
static void focus(GeanyDocument *doc)
{
    GtkWidget *child = GTK_WIDGET(doc->editor->sci);
    for (GtkWidget *parent = gtk_widget_get_parent(child); parent; parent = gtk_widget_get_parent(child))
    {
        if (GTK_IS_NOTEBOOK(parent))
        {
            notebook = parent;
            gtk_notebook_set_current_page(GTK_NOTEBOOK(parent), gtk_notebook_page_num(GTK_NOTEBOOK(parent), child));
            return;
        }
        child = parent;
    }
    g_error("Source notebook missing");
}

/* EN: Set doc's text and select all, retaining normal Undo and modification signals.
 * RU: Меняет текст doc и выделяет всё, сохраняя обычные Undo и сигналы изменений. */
static void edit(GeanyDocument *doc, const gchar *text)
{
    sci_set_text(doc->editor->sci, text);
    SEND(doc->editor->sci, SCI_SETSEL, 0, sci_get_length(doc->editor->sci));
    g_assert_true(doc->changed);
}

/* EN: Require exact bytes expected at path, freeing the read snapshot.
 * RU: Требует точные байты expected по path и освобождает прочитанный снимок. */
static void disk(const gchar *path, const gchar *expected)
{
    gchar *text = NULL;
    g_assert_true(g_file_get_contents(path, &text, NULL, NULL));
    g_assert_cmpstr(text, ==, expected);
    g_free(text);
}

/* EN: Return actual child invocation count, zero before its first launch.
 * RU: Возвращает фактическое число вызовов дочерней программы, ноль до первого запуска. */
static guint calls(void)
{
    gchar *text = NULL;
    if (!g_file_get_contents(counter, &text, NULL, NULL))
        return 0;
    guint count = g_ascii_strtoull(text, NULL, 10);
    g_free(text);
    return count;
}

/* EN: Change test child behavior to mode without editing the saved command template.
 * RU: Меняет поведение тестовой дочерней программы на mode без правки сохранённого шаблона. */
static void behavior(const gchar *mode)
{
    g_assert_true(g_file_set_contents(mode_file, mode, -1, NULL));
}

/* EN: Select save mode in the real profile UI; persist is explicit in scenarios that exercise reload.
 * RU: Выбирает режим записи mode в настоящем UI профиля; сохранение явно вызывается в сценариях перезагрузки. */
static void save_mode(gint mode)
{
    gtk_combo_box_set_active(GTK_COMBO_BOX(required(tool, "insight-custom-save-mode")), mode);
}

/* EN: Verify one automatic stdout buffer for count, close it unsaved, and restore source focus; source text is never replaced.
 * Keep the first generated output open to verify its exclusion from later save/bulk plans.
 * RU: Проверяет автоматический буфер stdout запуска count, закрывает без записи и возвращает исходник; его текст не заменяется.
 * Первый созданный вывод остаётся открытым для проверки исключения из последующих наборов записи/массовых аргументов. */
static void output(guint count)
{
    GeanyDocument *doc = document_get_current();
    g_assert_true(doc != first && doc != second);
    g_assert_nonnull(strstr(doc->file_name, "Fixture _ build"));
    g_assert_null(doc->real_path);
    gchar *text = sci_get_contents(doc->editor->sci, -1);
    gchar *expected = g_strdup_printf("stdout %u\n", count);
    g_assert_cmpstr(text, ==, expected);
    g_assert_true(doc->changed);
    g_assert_false(SEND(doc->editor->sci, SCI_CANUNDO, 0, 0));
    g_assert_cmpint(gtk_notebook_get_n_pages(GTK_NOTEBOOK(notebook)), ==, generated ? 4 : 3);
    g_free(expected);
    g_free(text);
    if (count == 1)
        generated = doc;
    else
    {
        document_set_text_changed(doc, FALSE);
        g_assert_true(document_close(doc));
    }
    focus(first);
}

/* EN: Mutate during save signals hint/n/values using hook_mode; data is unused, TRUE keeps the emission hook installed.
 * RU: Меняет состояние при сигналах записи hint/n/values по hook_mode; data не используется, TRUE сохраняет хук. */
static gboolean save_hook(GSignalInvocationHint *hint, guint n, const GValue *values, gpointer data)
{
    (void)hint;
    (void)n;
    (void)data;
    GeanyDocument *doc = g_value_get_boxed(&values[1]);
    if (hook_mode == 1 && doc == first)
    {
        g_assert_false(gtk_widget_get_sensitive(required(tool, "insight-custom-command-name")));
        click("insight-custom-command-run");
        gtk_menu_item_activate(GTK_MENU_ITEM(required(window, "insight-saved-command-0")));
        g_assert_cmpuint(calls(), ==, 0);
        edit(first, "saved A\n");
    }
    if (hook_mode == 2 && doc == first)
        focus(second);
    if (hook_mode == 3 && doc == second)
        edit(first, "hook changed A\n");
    if (hook_mode == 4 && doc == first)
    {
        gtk_widget_destroy(tool);
        tool = NULL;
    }
    return TRUE;
}

/* EN: Run with a temporary signal hook chosen by mode; remove it after synchronous preparation returns.
 * RU: Выполняет запуск с временным хуком сигнала signal по mode; удаляет хук после синхронной подготовки. */
static void hooked_run(const gchar *signal, guint mode)
{
    hook_mode = mode;
    guint id = g_signal_lookup(signal, g_type_from_name("GeanyObject"));
    g_assert_cmpuint(id, !=, 0);
    gulong hook = g_signal_add_emission_hook(id, 0, save_hook, NULL, NULL);
    click("insight-custom-command-run");
    g_signal_remove_emission_hook(id, hook);
}

/* EN: Advance real save/launch/completion cases; unused data, bounded ticks prevent silent hangs.
 * RU: Продвигает настоящие сценарии записи/запуска/завершения; data не используется, ticks ограничивает зависание. */
static gboolean step(gpointer data)
{
    (void)data;
    static guint previous = G_MAXUINT;
    if (previous != phase)
    {
        g_printerr("Launch policies GUI phase %u\n", phase);
        previous = phase;
    }
    if (++ticks > 350)
        g_error("Launch policies timeout phase %u", phase);
    if (phase != 13 && phase != 15 && phase != 17 && tool &&
        g_object_get_data(G_OBJECT(tool), "insight-custom-command-busy"))
        return G_SOURCE_CONTINUE;
    if (phase == 0)
    {
        first = document_get_current();
        if (!first)
            return G_SOURCE_CONTINUE;
        window = gtk_widget_get_toplevel(GTK_WIDGET(first->editor->sci));
        if (!find(window, "insight-saved-command-0"))
            return G_SOURCE_CONTINUE;
        gtk_menu_item_activate(GTK_MENU_ITEM(required(window, "insight-custom-commands-menu")));
        tool = top();
        second = document_open_file(path_b, FALSE, NULL, NULL);
        edit(second, "new B\n");
        focus(first);
        edit(first, "new A\n");
        g_assert_cmpint(gtk_combo_box_get_active(GTK_COMBO_BOX(required(tool, "insight-custom-save-mode"))), ==, 2);
        click("insight-custom-command-preview");
        disk(path_a, "old A\n");
        disk(path_b, "old B\n");
        GeanyDocument *untitled = document_new_file(NULL, NULL, "unsaved\n");
        document_set_text_changed(untitled, TRUE);
        focus(first);
        click("insight-custom-command-run");
        g_assert_cmpuint(calls(), ==, 0);
        disk(path_a, "old A\n");
        document_set_text_changed(untitled, FALSE);
        g_assert_true(document_close(untitled));
    }
    else if (phase == 1)
    {
        focus(first);
        second->readonly = TRUE;
        SEND(second->editor->sci, SCI_SETREADONLY, TRUE, 0);
        click("insight-custom-command-run");
        disk(path_a, "old A\n");
        disk(path_b, "old B\n");
        g_assert_cmpuint(calls(), ==, 0);
        second->readonly = FALSE;
        SEND(second->editor->sci, SCI_SETREADONLY, FALSE, 0);
        gtk_entry_set_text(GTK_ENTRY(required(tool, "insight-custom-command-template")), "python3 %q");
        click("insight-custom-command-run");
        disk(path_a, "old A\n");
        click("insight-custom-discard-draft");
        hooked_run("document-before-save", 1);
        disk(path_a, "saved A\n");
        disk(path_b, "new B\n");
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(required(tool, "insight-custom-auto-stdout")), FALSE);
    }
    else if (phase == 2)
    {
        g_assert_cmpuint(calls(), ==, 1);
        output(1);
        disk(report, "selection=736176656420410a\na.v=736176656420410a\nb.inc=6e657720420a\n");
        g_assert_false(first->changed);
        g_assert_false(second->changed);
        g_assert_true(SEND(first->editor->sci, SCI_CANUNDO, 0, 0));
        click("insight-custom-discard-draft");
        edit(second, "later B\n");
        edit(first, "later A\n");
        save_mode(1);
        click("insight-custom-command-edit-1");
        click("insight-custom-command-run");
    }
    else if (phase == 3)
    {
        output(2);
        disk(path_a, "later A\n");
        disk(path_b, "new B\n");
        g_assert_true(second->changed);
        disk(report, "selection=6c6174657220410a\na.v=6c6174657220410a\nb.inc=6e657720420a\n");
        edit(first, "buffer A\n");
        save_mode(0);
        click("insight-custom-command-edit-1");
        click("insight-custom-command-run");
    }
    else if (phase == 4)
    {
        output(3);
        disk(path_a, "later A\n");
        g_assert_true(first->changed);
        behavior("fail");
        click("insight-custom-command-run");
    }
    else if (phase == 5 || phase == 6 || phase == 7)
    {
        g_assert_true(document_get_current() == first);
        g_assert_cmpuint(calls(), ==, phase - 1);
        g_assert_cmpint(gtk_notebook_get_n_pages(GTK_NOTEBOOK(notebook)), ==, 3);
        behavior(phase == 5 ? "binary" : phase == 6 ? "empty" : "slow");
        click("insight-custom-command-run");
        if (phase == 7)
            phase = 12;
    }
    else if (phase == 13)
    {
        if (calls() < 7)
            return G_SOURCE_CONTINUE;
        click("insight-custom-command-output-0");
    }
    else if (phase == 14)
    {
        g_assert_true(document_get_current() == first);
        behavior("hold");
        click("insight-custom-command-run");
    }
    else if (phase == 15)
    {
        if (calls() < 8)
            return G_SOURCE_CONTINUE;
        click("insight-custom-command-stop");
    }
    else if (phase == 16)
        click("insight-custom-command-run");
    else if (phase == 17)
    {
        if (calls() < 9)
            return G_SOURCE_CONTINUE;
        gtk_widget_destroy(tool);
        tool = NULL;
    }
    else if (phase == 18)
    {
        g_assert_cmpuint(calls(), ==, 9);
        g_assert_cmpint(gtk_notebook_get_n_pages(GTK_NOTEBOOK(notebook)), ==, 3);
        gtk_menu_item_activate(GTK_MENU_ITEM(required(window, "insight-custom-commands-menu")));
        tool = top();
        g_assert_cmpint(gtk_combo_box_get_active(GTK_COMBO_BOX(required(tool, "insight-custom-save-mode"))), ==, 0);
        g_assert_true(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(required(tool, "insight-custom-auto-stdout"))));
        g_assert_true(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(required(tool, "insight-custom-beep"))));
        save_mode(2);
        hooked_run("document-before-save", 2);
        g_assert_true(document_get_current() == second);
        g_assert_cmpuint(calls(), ==, 9);
        focus(first);
        edit(first, "again A\n");
        edit(second, "again B\n");
        hooked_run("document-save", 3);
        disk(path_a, "again A\n");
        disk(path_b, "again B\n");
        g_assert_true(first->changed);
        g_assert_cmpuint(calls(), ==, 9);
        hooked_run("document-before-save", 4);
        g_assert_cmpuint(calls(), ==, 9);
        document_set_text_changed(generated, FALSE);
        g_assert_true(document_close(generated));
        generated = NULL;
        document_set_text_changed(first, FALSE);
        document_set_text_changed(second, FALSE);
        g_print("Launch policies GUI: preflight/preview no-writes, save current/all/none, frozen modified files, post-save selection, retained Undo, reentrant refusal, snapshotted automatic stdout, failure/binary/empty/Clear/Stop/close guards, reload and save-hook invalidation passed\n");
        gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
        return G_SOURCE_REMOVE;
    }
    phase++;
    return G_SOURCE_CONTINUE;
}

/* EN: Seed real source files and a legacy-compatible profile plus a deterministic child, then run the complete editor.
 * RU: Создаёт реальные исходники, совместимый профиль и управляемую дочернюю программу, затем запускает полный редактор. */
int main(void)
{
    if (!g_getenv("GEANY_RUN_GUI_TESTS") || !g_getenv("DISPLAY"))
        return 77;
    directory = g_dir_make_tmp("launch-policies-XXXXXX", NULL);
    path_a = g_build_filename(directory, "a.v", NULL);
    path_b = g_build_filename(directory, "b.inc", NULL);
    counter = g_build_filename(directory, "calls", NULL);
    mode_file = g_build_filename(directory, "mode", NULL);
    report = g_build_filename(directory, "report", NULL);
    g_assert_true(g_file_set_contents(path_a, "old A\n", -1, NULL));
    g_assert_true(g_file_set_contents(path_b, "old B\n", -1, NULL));
    behavior("ok");
    gchar *script = g_build_filename(directory, "child.py", NULL);
    const gchar *python = "import pathlib,sys,time\np=pathlib.Path('calls')\nn=int(p.read_text())+1 if p.exists() else 1\np.write_text(str(n))\nmode=pathlib.Path('mode').read_text()\npathlib.Path('report').write_text('selection='+pathlib.Path(sys.argv[1]).read_bytes().hex()+'\\n'+''.join(pathlib.Path(f).name+'='+pathlib.Path(f).read_bytes().hex()+'\\n' for f in sys.argv[2:]))\nsys.stderr.write('stderr %d\\n'%n)\nsys.stdout.buffer.write(b'\\xff' if mode=='binary' else b'' if mode=='empty' else ('stdout %d\\n'%n).encode())\nsys.stdout.flush()\ntime.sleep(30 if mode=='hold' else 0.8 if mode=='slow' else 0.1)\nsys.exit(3 if mode=='fail' else 0)\n";
    g_assert_true(g_file_set_contents(script, python, -1, NULL));
    gchar *profile = g_build_filename(directory, "profile", NULL);
    gchar *folder = g_build_filename(profile, "insight", NULL);
    g_assert_cmpint(g_mkdir_with_parents(folder, 0700), ==, 0);
    gchar *config = g_build_filename(profile, "geany.conf", NULL);
    g_assert_true(g_file_set_contents(config, "[geany]\nconfirm_exit=false\n", -1, NULL));
    GKeyFile *key = g_key_file_new();
    g_key_file_set_integer(key, "commands", "count", 1);
    gchar *quoted = g_shell_quote(script);
    gchar *command = g_strdup_printf("python3 %s %%s %%f%%m", quoted);
    g_key_file_set_string(key, "command-0", "name", "Fixture / build");
    g_key_file_set_string(key, "command-0", "command", command);
    g_key_file_set_string(key, "command-0", "directory", directory);
    g_key_file_set_integer(key, "command-0", "save-mode", 2);
    g_key_file_set_boolean(key, "command-0", "open-stdout", TRUE);
    g_key_file_set_boolean(key, "command-0", "beep", TRUE);
    gchar *text = g_key_file_to_data(key, NULL, NULL);
    gchar *settings = g_build_filename(folder, "custom-commands.conf", NULL);
    g_assert_true(g_file_set_contents(settings, text, -1, NULL));
    gchar *argv[] = {"launch-policy-native", "--new-instance", "--no-session", "--config", profile, path_a, NULL};
    g_timeout_add(200, step, NULL);
    g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
    return main_lib(6, argv);
}
