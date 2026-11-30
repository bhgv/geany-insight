/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises the production Lua and Python Playgrounds with real interpreters.
 * RU: Проверяет рабочие Playground Lua и Python с настоящими интерпретаторами. */

#include "geany.h"
#include "SciLexer.h"

#include <glib/gstdio.h>
#include <string.h>

#include "document.h"
#include "editor.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"

static const gchar lua_disk[] = "error('Read the Lua buffer instead')\n";
static const gchar python_disk[] = "raise RuntimeError('Read the Python buffer instead')\n";
static const gchar lua_source[] =
	"#!/usr/bin/env lua\n"
	"local numbers = require('playground_seed')\n"
	"local squares = {}\n"
	"for index, value in ipairs(numbers) do\n"
	"    squares[index] = value * value\n"
	"end\n"
	"watch(squares)\n"
	"assert(watch(42) == 42)\n"
	"print('Lua squares:', table.concat(squares, ', '))\n"
	"print('Lua tail')\n";
static const gchar python_source[] =
	"\"\"\"Playground notes.\"\"\"\n"
	"from __future__ import annotations\n"
	"from playground_seed import numbers\n"
	"import sys\n"
	"\n"
	"def square(number: Number) -> int:\n"
	"    \"\"\"Square a number.\"\"\"\n"
	"    return number * number\n"
	"\n"
	"squares = [square(number) for number in numbers]\n"
	"squares\n"
	"watch(sum(squares))\n"
	"assert square.__doc__ == 'Square a number.'\n"
	"assert __doc__ == 'Playground notes.'\n"
	"print('Python squares:', squares)\n"
	"print('Python diagnostic', file=sys.stderr)\n"
	"print('Python tail')\n";
static const gchar lua_loop[] =
	"watch(91)\n"
	"print('Lua loop started')\n"
	"while true do end\n";
static const gchar python_loop[] =
	"assert watch(None) is None\n"
	"print('Python loop started')\n"
	"while True:\n"
	"    pass\n";

static gchar *lua_path;
static gchar *python_path;
static GtkWidget *window;
static GtkWidget *page;
static GtkWidget *run_button;
static GtkWidget *cursor_button;
static GtkWidget *stop_button;
static GtkWidget *clear_values;
static GtkToggleButton *inline_values;
static GtkToggleButton *expressions;
static GtkLabel *status;
static GtkTextBuffer *output;
static guint phase;

enum
{
	LUA_OPEN,
	LUA_FULL,
	LUA_PREFIX,
	LUA_STOP,
	LUA_STOPPED,
	LUA_EXAMPLE,
	PYTHON_FULL,
	PYTHON_PREFIX,
	PYTHON_WATCH_ONLY,
	PYTHON_ERROR,
	PYTHON_STOP,
	PYTHON_STOPPED,
	PYTHON_EXAMPLE,
	PYTHON_LIMIT,
};

/* EN: Find a widget or submenu named name under widget. Return NULL if missing.
 * RU: Ищет виджет или подменю с именем name под widget. Возвращает NULL без совпадения. */
static GtkWidget *named(GtkWidget *widget, const gchar *name)
{
	if (g_str_equal(gtk_widget_get_name(widget), name))
		return widget;
	if (GTK_IS_MENU_ITEM(widget))
	{
		GtkWidget *menu = gtk_menu_item_get_submenu(GTK_MENU_ITEM(widget));
		return menu ? named(menu, name) : NULL;
	}
	if (!GTK_IS_CONTAINER(widget))
		return NULL;
	GList *children = gtk_container_get_children(GTK_CONTAINER(widget));
	GtkWidget *answer = NULL;
	for (GList *item = children; item && !answer; item = item->next)
		answer = named(item->data, name);
	g_list_free(children);
	return answer;
}

/* EN: Activate the native menu command named name.
 * RU: Выполняет штатную команду меню с именем name. */
static void command(const gchar *name)
{
	GtkWidget *item = named(window, name);
	g_assert_true(GTK_IS_MENU_ITEM(item));
	gtk_menu_item_activate(GTK_MENU_ITEM(item));
}

/* EN: Replace the active test buffer with text without saving.
 * RU: Заменяет активный тестовый буфер текстом text без сохранения. */
static void edit(const gchar *text)
{
	GeanyDocument *doc = document_get_current();
	sci_set_text(doc->editor->sci, text);
	document_set_text_changed(doc, TRUE);
}

/* EN: Return whether the Playground output contains text.
 * RU: Проверяет, содержится ли text в выводе Playground. */
static gboolean output_contains(const gchar *text)
{
	GtkTextIter start, end;
	gtk_text_buffer_get_bounds(output, &start, &end);
	gchar *contents = gtk_text_buffer_get_text(output, &start, &end, FALSE);
	gboolean found = strstr(contents, text) != NULL;
	g_free(contents);
	return found;
}

/* EN: Check for text in the active buffer's annotation at zero-based line.
 * An empty text expects no annotation.
 * RU: Проверяет text в аннотации активного буфера на строке line от нуля.
 * Пустой text проверяет отсутствие аннотации. */
static gboolean annotation_contains(gint line, const gchar *text)
{
	ScintillaObject *sci = document_get_current()->editor->sci;
	gint length = scintilla_send_message(sci, SCI_EOLANNOTATIONGETTEXT, line, 0);
	if (!*text)
		return length == 0;
	if (length == 0)
		return FALSE;
	gchar *annotation = g_malloc0(length + 1);
	scintilla_send_message(sci, SCI_EOLANNOTATIONGETTEXT, line, (sptr_t)annotation);
	gboolean found = strstr(annotation, text) != NULL;
	g_free(annotation);
	return found;
}

/* EN: Verify the saved path still holds disk while the active buffer holds buffer.
 * RU: Проверяет, что по path остался disk, а в активном буфере находится buffer. */
static void check_snapshot(const gchar *path, const gchar *disk, const gchar *buffer)
{
	gchar *actual = NULL;
	g_assert_true(g_file_get_contents(path, &actual, NULL, NULL));
	g_assert_cmpstr(actual, ==, disk);
	g_free(actual);
	actual = sci_get_contents(document_get_current()->editor->sci, -1);
	g_assert_cmpstr(actual, ==, buffer);
	g_free(actual);
	g_assert_true(document_get_current()->changed);
}

/* EN: Save the real editor window as JPEG under the path named by variable.
 * RU: Сохраняет настоящее окно редактора в JPEG по пути из variable. */
static void capture(const gchar *variable)
{
	const gchar *path = g_getenv(variable);
	if (!path || !*path)
		return;
	GdkWindow *surface = gtk_widget_get_window(window);
	GdkPixbuf *pixels = gdk_pixbuf_get_from_window(surface, 0, 0,
		gdk_window_get_width(surface), gdk_window_get_height(surface));
	g_assert_nonnull(pixels);
	GError *error = NULL;
	gdk_pixbuf_save(pixels, path, "jpeg", &error, "quality", "91", NULL);
	g_assert_no_error(error);
	g_object_unref(pixels);
}

/* EN: Find the shared native Playground page and controls after activation.
 * RU: Находит общую штатную вкладку Playground и её элементы после открытия. */
static void find_controls(void)
{
	page = named(window, "insight-script-playground");
	g_assert_nonnull(page);
	run_button = named(page, "insight-script-playground-run");
	cursor_button = named(page, "insight-script-playground-cursor-button");
	stop_button = named(page, "insight-script-playground-stop");
	clear_values = named(page, "insight-script-playground-clear-values");
	inline_values = GTK_TOGGLE_BUTTON(named(page, "insight-script-playground-inline-values"));
	expressions = GTK_TOGGLE_BUTTON(named(page, "insight-script-playground-expressions"));
	status = GTK_LABEL(named(page, "insight-script-playground-status"));
	GtkTextView *view = GTK_TEXT_VIEW(named(page, "insight-script-playground-output"));
	output = gtk_text_view_get_buffer(view);
	g_assert_true(gtk_widget_get_sensitive(stop_button));
}

/* EN: Set the caret in the named zero-based line of doc and run through that line.
 * RU: Ставит курсор doc на указанную строку line от нуля и запускает код по эту строку. */
static void run_prefix(GeanyDocument *doc, gint line)
{
	gint position = sci_get_position_from_line(doc->editor->sci, line);
	sci_set_current_position(doc->editor->sci, position + 1, FALSE);
	gtk_button_clicked(GTK_BUTTON(cursor_button));
	g_assert_false(gtk_widget_get_sensitive(cursor_button));
}

/* EN: Drive Lua and Python and verify both use the same panel. data is unused.
 * Returns false when all checks finish and the test requests application shutdown.
 * RU: Проверяет Lua и Python в одной панели. data не используется.
 * Возвращает false при успехе и запрашивает закрытие редактора. */
static gboolean step(gpointer data)
{
	(void)data;
	GeanyDocument *doc = document_get_current();
	if (phase != LUA_OPEN && phase != LUA_STOP && phase != PYTHON_STOP &&
		!gtk_widget_get_sensitive(run_button))
		return G_SOURCE_CONTINUE;
	switch (phase)
	{
		case LUA_OPEN:
			if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, lua_path))
				return G_SOURCE_CONTINUE;
			window = gtk_widget_get_toplevel(GTK_WIDGET(doc->editor->sci));
			gtk_window_resize(GTK_WINDOW(window), 1190, 690);
			edit(lua_source);
			command("insight-tools-run-lua-playground");
			find_controls();
			g_assert_false(gtk_widget_get_visible(GTK_WIDGET(expressions)));
			break;
		case LUA_FULL:
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			g_assert_true(output_contains("Lua squares:\t1, 4, 9, 16"));
			g_assert_true(output_contains("Lua tail"));
			g_assert_true(annotation_contains(6, "[4] = 16"));
			g_assert_true(annotation_contains(7, "42"));
			check_snapshot(lua_path, lua_disk, lua_source);
			run_prefix(doc, 8);
			break;
		case LUA_PREFIX:
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			g_assert_true(output_contains("Lua squares:"));
			g_assert_false(output_contains("Lua tail"));
			g_assert_true(annotation_contains(6, "[4] = 16"));
			capture("GEANY_LUA_PLAYGROUND_SCREENSHOT");
			gtk_button_clicked(GTK_BUTTON(clear_values));
			g_assert_true(annotation_contains(6, ""));
			edit(lua_loop);
			gtk_button_clicked(GTK_BUTTON(run_button));
			break;
		case LUA_STOP:
			if (!output_contains("Lua loop started") || !annotation_contains(0, "91"))
				return G_SOURCE_CONTINUE;
			edit("-- Edited while running.\n");
			g_assert_true(annotation_contains(0, ""));
			gtk_button_clicked(GTK_BUTTON(stop_button));
			break;
		case LUA_STOPPED:
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground stopped");
			g_assert_true(output_contains("Lua loop started"));
			g_assert_true(annotation_contains(0, ""));
			document_set_text_changed(doc, FALSE);
			command("insight-tools-new-lua-playground");
			g_assert_null(document_get_current()->file_name);
			gtk_button_clicked(GTK_BUTTON(run_button));
			break;
		case LUA_EXAMPLE:
			g_assert_true(output_contains("Squares:\t1, 4, 9, 16"));
			document_set_text_changed(doc, FALSE);
			doc = document_open_file(python_path, FALSE, NULL, NULL);
			g_assert_true(DOC_VALID(doc));
			edit(python_source);
			command("insight-tools-run-python-playground");
			g_assert_true(page == named(window, "insight-script-playground"));
			g_assert_true(gtk_widget_get_visible(GTK_WIDGET(expressions)));
			break;
		case PYTHON_FULL:
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			g_assert_true(output_contains("Python squares: [1, 4, 9, 16]"));
			g_assert_true(output_contains("Python diagnostic"));
			g_assert_true(output_contains("Python tail"));
			g_assert_true(annotation_contains(10, "[1, 4, 9, 16]"));
			g_assert_true(annotation_contains(11, "30"));
			g_assert_true(annotation_contains(0, ""));
			g_assert_true(annotation_contains(6, ""));
			check_snapshot(python_path, python_disk, python_source);
			run_prefix(doc, 14);
			break;
		case PYTHON_PREFIX:
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground finished");
			g_assert_true(output_contains("Python squares:"));
			g_assert_false(output_contains("Python diagnostic"));
			g_assert_false(output_contains("Python tail"));
			g_assert_true(annotation_contains(10, "[1, 4, 9, 16]"));
			g_assert_true(annotation_contains(11, "30"));
			capture("GEANY_PYTHON_PLAYGROUND_SCREENSHOT");
			gtk_toggle_button_set_active(expressions, FALSE);
			gtk_button_clicked(GTK_BUTTON(run_button));
			break;
		case PYTHON_WATCH_ONLY:
			g_assert_true(output_contains("Python tail"));
			g_assert_true(annotation_contains(10, ""));
			g_assert_true(annotation_contains(11, "30"));
			edit("watch(9)\nraise ValueError('edited snapshot')\n");
			gtk_button_clicked(GTK_BUTTON(run_button));
			break;
		case PYTHON_ERROR:
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Script exited with status 1");
			g_assert_true(output_contains("line 2"));
			g_assert_true(output_contains("raise ValueError('edited snapshot')"));
			g_assert_true(annotation_contains(0, "9"));
			gtk_toggle_button_set_active(inline_values, FALSE);
			edit(python_loop);
			gtk_button_clicked(GTK_BUTTON(run_button));
			break;
		case PYTHON_STOP:
			if (!output_contains("Python loop started"))
				return G_SOURCE_CONTINUE;
			g_assert_true(annotation_contains(0, ""));
			gtk_button_clicked(GTK_BUTTON(stop_button));
			break;
		case PYTHON_STOPPED:
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground stopped");
			document_set_text_changed(doc, FALSE);
			gtk_toggle_button_set_active(inline_values, TRUE);
			gtk_toggle_button_set_active(expressions, TRUE);
			command("insight-tools-new-python-playground");
			g_assert_null(document_get_current()->file_name);
			gtk_button_clicked(GTK_BUTTON(run_button));
			break;
		case PYTHON_EXAMPLE:
			g_assert_true(output_contains("Squares: [1, 4, 9, 16]"));
			g_assert_true(annotation_contains(3, "[1, 4, 9, 16]"));
			edit("print('x' * (270 * 1024))\n");
			gtk_button_clicked(GTK_BUTTON(run_button));
			break;
		case PYTHON_LIMIT:
			g_assert_cmpstr(gtk_label_get_text(status), ==, "Playground stopped at the output limit");
			g_assert_cmpint(gtk_text_buffer_get_char_count(output), ==, 256 * 1024);
			document_set_text_changed(doc, FALSE);
			g_print("Both script Playgrounds passed dirty snapshots, local modules, cursor limits, live values and Stop\n");
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
			return G_SOURCE_REMOVE;
	}
	phase++;
	return G_SOURCE_CONTINUE;
}

/* EN: Fail if the editor check stalls. data is unused.
 * RU: Завершает зависшую проверку. data не используется. */
static gboolean timeout(gpointer data)
{
	(void)data;
	g_error("Script Playground timed out in phase %u (%s)", phase, status ?
		gtk_label_get_text(status) : "no panel");
	return G_SOURCE_REMOVE;
}

#include "script_playground_interaction.inc"
#include "script_playground_cells.inc"
#include "shell_editor_gui.inc"
#include "java_editor_gui.inc"

/* EN: Run Geany against temporary sources. argc and argv select the test scenario.
 * Return 77 without an opted-in display or the chosen runtime.
 * RU: Запускает Geany с временными исходниками. argc и argv выбирают сценарий проверки.
 * Возвращает 77 без включённой проверки GUI либо выбранной среды. */
int main(int argc, char **argv)
{
	gboolean interactive = argc > 1 && g_str_equal(argv[1], "--interaction");
	gboolean cells = argc > 1 && g_str_equal(argv[1], "--cells");
	gboolean java = argc > 1 && g_str_equal(argv[1], "--java");
	shell_fixture_ash = argc > 1 && g_str_equal(argv[1], "--ash");
	gboolean shell = shell_fixture_ash || (argc > 1 && g_str_equal(argv[1], "--bash"));
	if (!g_getenv("GEANY_RUN_GUI_TESTS") || (!g_getenv("DISPLAY") && !g_getenv("WAYLAND_DISPLAY")))
		return 77;
	gchar *runtime = java ? (java_runtime_available() ? g_strdup("java") : NULL) : g_find_program_in_path("python3");
	if (!runtime && !java)
		runtime = g_find_program_in_path("python");
	if (!runtime)
		return 77;
	g_free(runtime);
	if (shell)
	{
#ifndef G_OS_UNIX
		return 77;
#else
		gchar *interpreter = g_find_program_in_path(shell_fixture_ash ? "ash" : "bash");
		if (shell_fixture_ash && !interpreter)
			interpreter = g_find_program_in_path("busybox");
		if (!interpreter)
			return 77;
		g_free(interpreter);
#endif
	}

	gchar *directory = g_dir_make_tmp("script-playground-native-XXXXXX", NULL);
	g_assert_nonnull(directory);
	gchar *source_directory = java ? g_build_filename(directory, "Source Tree", "demo", NULL) : g_strdup(directory);
	g_assert_cmpint(g_mkdir_with_parents(source_directory, 0700), ==, 0);
	lua_path = g_build_filename(source_directory, java ? "Demo.java" : shell ? "Steps.sh" : "Squares Lua.lua", NULL);
	const gchar *second = java ? "Seed.java" : shell ? (shell_fixture_ash ? "Plain.ash" : "Plain.bash") : "Squares Python.py";
	python_path = g_build_filename(source_directory, second, NULL);
	g_free(source_directory);
	gchar *lua_module = g_build_filename(directory, "playground_seed.lua", NULL);
	gchar *python_module = g_build_filename(directory, "playground_seed.py", NULL);
	gchar *profile = g_build_filename(directory, "profile", NULL);
	const gchar *shell_disk = shell_fixture_ash ? "#!/usr/bin/busybox ash\n" : "#!/usr/bin/env -S bash -e\n";
	const gchar *first_source = java ? "package demo; public class Demo {}\n" : shell ? shell_disk : lua_disk;
	const gchar *second_source = java ? "package demo; class Seed { static int base() { return 21; } }\n" :
		shell ? "# an extension-only shell script\n" : python_disk;
	g_assert_true(g_file_set_contents(lua_path, first_source, -1, NULL));
	g_assert_true(g_file_set_contents(python_path, second_source, -1, NULL));
	g_assert_true(g_file_set_contents(lua_module, "return {1, 2, 3, 4}\n", -1, NULL));
	g_assert_true(g_file_set_contents(python_module, "numbers = [1, 2, 3, 4]\n", -1, NULL));
	gchar *args[] = {"script-playground-test", "--new-instance", "--no-session", "--config", profile, lua_path, NULL};
	g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
	GSourceFunc scenario = java ? java_test_step : shell ? shell_test_step : cells ? cells_step :
		interactive ? interaction_step : step;
	g_timeout_add(125, scenario, NULL);
	g_timeout_add_seconds(36, timeout, NULL);
	int result = main_lib(6, args);
	g_unlink(lua_path);
	g_unlink(python_path);
	g_unlink(lua_module);
	g_unlink(python_module);
	g_free(profile);
	g_free(lua_module);
	g_free(python_module);
	g_free(lua_path);
	g_free(python_path);
	g_free(directory);
	return result;
}
