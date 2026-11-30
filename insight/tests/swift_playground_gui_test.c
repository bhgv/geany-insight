/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises the production Playground with a real Swift toolchain.
 * RU: Проверяет рабочую вкладку Playground с настоящим инструментарием Swift. */

#include "geany.h"

#include <glib/gstdio.h>
#include <string.h>

#include "document.h"
#include "editor.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"

static const gchar disk_source[] =
	"struct Saved {\n"
	"    static func message() -> String { \"Saved source\" }\n"
	"}\n"
	"print(Saved.message())\n";
static const gchar live_source[] =
	"struct Calculator {\n"
	"    static func square(_ value: Int) -> Int {\n"
	"        value * value\n"
	"    }\n"
	"}\n\n"
	"let numbers = [1, 2, 3, 4]\n"
	"numbers.map(Calculator.square)\n"
	"print(\"Squares:\", numbers.map(Calculator.square))\n"
	"let excluded = 42\n"
	"print(\"Swift says hello — Привет!\")\n";

static const gchar sleep_source[] =
	"import Foundation\n"
	"let preview = 42\n"
	"FileHandle.standardOutput.write(Data(\"started\\n\".utf8))\n"
	"Thread.sleep(forTimeInterval: 60)\n";

static gchar *source_path;
static GtkWidget *editor_window;
static GtkWidget *page;
static GtkWidget *run_button;
static GtkWidget *cursor_button;
static GtkWidget *stop_button;
static GtkToggleButton *inline_values;
static GtkLabel *status;
static GtkTextBuffer *output;
static guint phase;

/* EN: Return the named child or submenu of widget, or NULL if name is absent.
 * RU: Возвращает дочерний элемент widget или подменю с именем name либо NULL. */
static GtkWidget *named(GtkWidget *widget, const gchar *name)
{
	if (g_strcmp0(gtk_widget_get_name(widget), name) == 0)
		return widget;
	if (GTK_IS_MENU_ITEM(widget))
	{
		GtkWidget *menu = gtk_menu_item_get_submenu(GTK_MENU_ITEM(widget));
		if (menu)
			return named(menu, name);
	}
	if (!GTK_IS_CONTAINER(widget))
		return NULL;

	GList *children = gtk_container_get_children(GTK_CONTAINER(widget));
	GtkWidget *found = NULL;
	for (GList *item = children; item && !found; item = item->next)
		found = named(item->data, name);
	g_list_free(children);
	return found;
}

/* EN: Replace the current fixture buffer with text and mark it modified.
 * RU: Заменяет текущий тестовый буфер текстом text и отмечает его изменённым. */
static void edit(const gchar *text)
{
	GeanyDocument *doc = document_get_current();
	sci_set_text(doc->editor->sci, text);
	document_set_text_changed(doc, TRUE);
}

/* EN: Return whether the output tab contains text from the active snapshot.
 * RU: Сообщает, содержит ли вкладка вывода text из текущего снимка. */
static gboolean output_contains(const gchar *text)
{
	GtkTextIter start, end;
	gtk_text_buffer_get_bounds(output, &start, &end);
	gchar *contents = gtk_text_buffer_get_text(output, &start, &end, FALSE);
	gboolean found = strstr(contents, text) != NULL;
	g_free(contents);
	return found;
}

/* EN: Optionally save a JPEG of the real editor window after a successful run.
 * RU: При запросе сохраняет JPEG настоящего окна редактора после успешного запуска. */
static void capture(void)
{
	const gchar *path = g_getenv("GEANY_SWIFT_PLAYGROUND_SCREENSHOT");
	if (!path || !*path)
		return;
	GdkWindow *window = gtk_widget_get_window(editor_window);
	GdkPixbuf *pixels = gdk_pixbuf_get_from_window(window, 0, 0,
		gdk_window_get_width(window), gdk_window_get_height(window));
	g_assert_nonnull(pixels);
	GError *error = NULL;
	gdk_pixbuf_save(pixels, path, "jpeg", &error, "quality", "91", NULL);
	g_assert_no_error(error);
	g_object_unref(pixels);
}

/* EN: Start a run through the real Tools menu and record the resulting controls.
 * RU: Запускает скрипт из меню «Инструменты» и сохраняет элементы вкладки. */
static void open_playground(void)
{
	GtkWidget *command = named(editor_window, "insight-tools-run-swift-playground");
	g_assert_nonnull(command);
	gtk_menu_item_activate(GTK_MENU_ITEM(command));
	page = named(editor_window, "insight-swift-playground");
	g_assert_nonnull(page);
	run_button = named(page, "insight-swift-playground-run");
	cursor_button = named(page, "insight-swift-playground-cursor-button");
	stop_button = named(page, "insight-swift-playground-stop");
	inline_values = GTK_TOGGLE_BUTTON(named(page, "insight-swift-playground-inline-values"));
	status = GTK_LABEL(named(page, "insight-swift-playground-status"));
	output = gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(page, "insight-swift-playground-output")));
	g_assert_false(gtk_widget_get_sensitive(run_button));
	g_assert_false(gtk_widget_get_sensitive(cursor_button));
	g_assert_true(gtk_widget_get_sensitive(stop_button));
}

/* EN: Return false while doc is waiting for tags. Verify the method scope and
 * line once the editor publishes its tag snapshot.
 * RU: Возвращает false, пока doc ждёт теги. Проверяет область и строку метода
 * после публикации снимка тегов редактором. */
static gboolean verify_tags(const GeanyDocument *doc)
{
	if (!doc->tm_file || !doc->tm_file->tags_array->len)
		return FALSE;
	const GPtrArray *tags = doc->tm_file->tags_array;
	for (guint i = 0; i < tags->len; i++)
	{
		const TMTag *tag = g_ptr_array_index(tags, i);
		if (g_strcmp0(tag->name, "message") == 0)
		{
			g_assert_cmpstr(tag->scope, ==, "Saved");
			g_assert_cmpuint(tag->line, ==, 2);
			return TRUE;
		}
	}
	g_error("Missing Swift method tag in the open buffer");
	return FALSE;
}

/* EN: Verify the dirty buffer and disk contents stayed intact, and that output
 * matches the executed range selected by partial.
 * RU: Проверяет сохранность текста буфера и диска и вывод диапазона по partial. */
static void verify_snapshot(gboolean partial)
{
	g_assert_cmpstr(gtk_label_get_text(status), ==, "Swift finished");
	g_assert_true(output_contains("Squares: [1, 4, 9, 16]"));
	g_assert_cmpint(output_contains("Привет!"), ==, !partial);
	GeanyDocument *doc = document_get_current();
	g_assert_true(doc->changed);
	gchar *memory = sci_get_contents(doc->editor->sci, -1);
	g_assert_cmpstr(memory, ==, live_source);
	g_free(memory);
	gchar *disk = NULL;
	g_assert_true(g_file_get_contents(source_path, &disk, NULL, NULL));
	g_assert_cmpstr(disk, ==, disk_source);
	g_free(disk);
}

/* EN: Return the Playground annotation of zero-based line in the current buffer.
 * RU: Возвращает аннотацию Playground строки line от нуля текущего буфера. */
static gchar *annotation(gint line)
{
	ScintillaObject *sci = document_get_current()->editor->sci;
	gint length = scintilla_send_message(sci, SCI_EOLANNOTATIONGETTEXT, line, 0);
	gchar *text = g_malloc0(length + 1);
	if (length)
		scintilla_send_message(sci, SCI_EOLANNOTATIONGETTEXT, line, (sptr_t)text);
	return text;
}

/* EN: Advance the UI checks after each Swift process or output event. data is
 * unused. Successful completion quits the editor and stops this timer.
 * RU: Продвигает проверку после завершения процесса Swift или появления вывода.
 * data не используется. При успехе закрывает редактор и останавливает таймер. */
static gboolean step(gpointer data)
{
	(void)data;
	GeanyDocument *doc = document_get_current();
	switch (phase)
	{
		case 0:
			if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, source_path))
				break;
			g_assert_cmpstr(doc->file_type->name, ==, "Swift");
			if (!verify_tags(doc))
				break;
			editor_window = gtk_widget_get_toplevel(GTK_WIDGET(doc->editor->sci));
			gtk_window_resize(GTK_WINDOW(editor_window), 1060, 600);
			edit(live_source);
			open_playground();
			phase++;
			break;
		case 1:
			if (!gtk_widget_get_sensitive(run_button))
				break;
			verify_snapshot(FALSE);
			gchar *binding = annotation(6);
			g_assert_nonnull(strstr(binding, "numbers = [1, 2, 3, 4]"));
			g_free(binding);
			gchar *expression = annotation(7);
			g_assert_nonnull(strstr(expression, "[1, 4, 9, 16]"));
			g_free(expression);
			gint start = sci_get_position_from_line(doc->editor->sci, 8);
			sci_set_current_position(doc->editor->sci, start + 1, FALSE);
			gtk_button_clicked(GTK_BUTTON(cursor_button));
			g_assert_false(gtk_widget_get_sensitive(cursor_button));
			phase++;
			break;
		case 2:
		{
			if (!gtk_widget_get_sensitive(cursor_button))
				break;
			verify_snapshot(TRUE);
			gchar *retained = annotation(7);
			g_assert_nonnull(strstr(retained, "[1, 4, 9, 16]"));
			g_free(retained);
			gchar *excluded = annotation(9);
			g_assert_cmpstr(excluded, ==, "");
			g_free(excluded);
			GtkNotebook *messages = GTK_NOTEBOOK(gtk_widget_get_parent(page));
			g_assert_cmpint(gtk_notebook_get_current_page(messages), ==, gtk_notebook_page_num(messages, page));
			capture();
			edit("let bad: Int = \"wrong type\"\n");
			gchar *invalidated = annotation(0);
			g_assert_cmpstr(invalidated, ==, "");
			g_free(invalidated);
			gtk_toggle_button_set_active(inline_values, FALSE);
			gtk_button_clicked(GTK_BUTTON(run_button));
			phase++;
			break;
		}
		case 3:
			if (!gtk_widget_get_sensitive(run_button))
				break;
			g_assert_true(g_str_has_prefix(gtk_label_get_text(status), "Swift exited with status "));
			g_assert_true(output_contains("Playground.swift:1:"));
			g_assert_true(output_contains("error:"));
			edit(sleep_source);
			gtk_toggle_button_set_active(inline_values, TRUE);
			gtk_button_clicked(GTK_BUTTON(run_button));
			phase++;
			break;
		case 4:
		{
			if (!output_contains("started\n"))
				break;
			gchar *preview = annotation(1);
			gboolean visible = strstr(preview, "preview = 42") != NULL;
			g_free(preview);
			if (!visible)
				break;
			sci_set_text(doc->editor->sci, "// edited during run\n");
			gtk_button_clicked(GTK_BUTTON(stop_button));
			phase++;
			break;
		}
		case 5:
		{
			if (!gtk_widget_get_sensitive(run_button))
				break;
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Swift stopped");
			g_assert_false(gtk_widget_get_sensitive(stop_button));
			gchar *stale = annotation(0);
			g_assert_cmpstr(stale, ==, "");
			g_free(stale);
			document_set_text_changed(doc, FALSE);
			GtkWidget *command = named(editor_window, "insight-tools-new-swift-playground");
			g_assert_nonnull(command);
			gtk_menu_item_activate(GTK_MENU_ITEM(command));
			doc = document_get_current();
			g_assert_null(doc->file_name);
			g_assert_cmpstr(doc->file_type->name, ==, "Swift");
			gtk_button_clicked(GTK_BUTTON(run_button));
			phase++;
			break;
		}
		case 6:
			if (!gtk_widget_get_sensitive(run_button))
				break;
			g_assert_true(output_contains("[1, 4, 9, 16]"));
			edit(sleep_source);
			document_set_text_changed(doc, FALSE);
			gtk_button_clicked(GTK_BUTTON(run_button));
			phase++;
			break;
		case 7:
			if (!output_contains("started\n"))
				break;
			g_print("Swift Playground passed inline values, Run to Cursor, stale result guards, plain execution and cancellation\n");
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(editor_window, "menu_quit1")));
			return G_SOURCE_REMOVE;
	}
	return G_SOURCE_CONTINUE;
}

/* EN: Abort an unfinished test and report its last phase. data is unused.
 * RU: Завершает зависшую проверку и сообщает последний этап. data не используется. */
static gboolean timed_out(gpointer data)
{
	(void)data;
	g_error("Swift Playground timed out at phase %u", phase);
	return G_SOURCE_REMOVE;
}

/* EN: Start a native editor with a saved Swift script. Skip without an opted-in
 * display or Swift. argc and argv are unused because fixtures use a private profile.
 * RU: Запускает редактор с файлом Swift. Пропускает проверку без дисплея либо Swift.
 * argc и argv не используются, проверка работает с отдельным профилем. */
int main(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	if (!g_getenv("GEANY_RUN_GUI_TESTS") || (!g_getenv("DISPLAY") && !g_getenv("WAYLAND_DISPLAY")))
		return 77;
	gchar *swift = g_find_program_in_path("swift");
	gchar *swiftc = g_find_program_in_path("swiftc");
	gboolean toolchain = swift && swiftc;
	g_free(swiftc);
	g_free(swift);
	if (!toolchain)
		return 77;

	gchar *directory = g_dir_make_tmp("swift-playground-native-XXXXXX", NULL);
	g_assert_nonnull(directory);
	source_path = g_build_filename(directory, "Squares.swift", NULL);
	gchar *profile = g_build_filename(directory, "profile", NULL);
	g_assert_true(g_file_set_contents(source_path, disk_source, -1, NULL));
	gchar *args[] = {"swift-playground-test", "--new-instance", "--no-session", "--config", profile, source_path, NULL};
	g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
	g_timeout_add(100, step, NULL);
	g_timeout_add_seconds(40, timed_out, NULL);
	int result = main_lib(6, args);
	g_unlink(source_path);
	g_free(source_path);
	g_free(profile);
	g_free(directory);
	return result;
}
