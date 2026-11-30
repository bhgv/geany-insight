/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises SourceKit-LSP actions and live overlays in a real SwiftPM workspace.
 * RU: Проверяет команды SourceKit-LSP и живые буферы в настоящем проекте SwiftPM. */

#include "geany.h"

#include <glib/gstdio.h>
#include <stdlib.h>
#include <string.h>

#include "document.h"
#include "editor.h"
#include "keybindings.h"
#include "main.h"
#include "sciwrappers.h"
#include "ui_utils.h"

#define SEND(sci, message, wparam, lparam) scintilla_send_message(sci, message, wparam, lparam)

static const gchar manifest[] =
	"// swift-tools-version: 6.0\n"
	"import PackageDescription\n"
	"let package = Package(name: \"SwiftFixture\", targets: [.target(name: \"SwiftFixture\")])\n";
static const gchar model[] =
	"public struct Counter {\n"
	"    public init() {}\n"
	"    /* 🦉 */ public var ticks: Int { 42 }\n"
	"}\n";
static const gchar usage[] =
	"public func measure() -> Int {\n"
	"    return \"🦉\".count + Counter().ticks\n"
	"}\n";
static const gchar unfinished[] =
	"public func measure() -> Int {\n"
	"    return \"🦉\".count + Counter().ti\n"
	"}\n";
static const gchar invalid[] =
	"public func measure() -> Int {\n"
	"    return \"🦉\"\n"
	"}\n";

static gchar *usage_path;
static gchar *model_path;
static GeanyDocument *origin;
static GtkWidget *window;
static GtkTreeView *diagnostics;
static GtkTreeView *locations;
static guint phase;
static gint64 retry_after;

/* EN: Find the widget or submenu name below widget, or return NULL.
 * RU: Находит виджет или подменю name под widget либо возвращает NULL. */
static GtkWidget *named(GtkWidget *widget, const gchar *name)
{
	if (g_str_equal(gtk_widget_get_name(widget), name))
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
	GtkWidget *answer = NULL;
	for (GList *item = children; item && !answer; item = item->next)
		answer = named(item->data, name);
	g_list_free(children);
	return answer;
}

/* EN: Activate the Swift command named name in the native Tools menu.
 * RU: Активирует команду Swift name в штатном меню «Инструменты». */
static void command(const gchar *name)
{
	GtkWidget *item = named(window, name);
	g_assert_true(GTK_IS_MENU_ITEM(item));
	gtk_menu_item_activate(GTK_MENU_ITEM(item));
}

/* EN: Set the caret in doc after anchor within text. offset adjusts from
 * the beginning of anchor by bytes.
 * RU: Ставит курсор doc у anchor в text. offset задаёт смещение в байтах
 * от начала anchor. */
static void caret(GeanyDocument *doc, const gchar *text, const gchar *anchor, gint offset)
{
	const gchar *start = strstr(text, anchor);
	g_assert_nonnull(start);
	sci_set_current_position(doc->editor->sci, start - text + offset, FALSE);
	gtk_widget_grab_focus(GTK_WIDGET(doc->editor->sci));
}

/* EN: Return once per retry interval while waiting for SwiftPM indexing.
 * RU: Возвращает true раз за интервал повтора при ожидании индекса SwiftPM. */
static gboolean retry(void)
{
	gint64 now = g_get_monotonic_time();
	if (now < retry_after)
		return FALSE;
	retry_after = now + G_TIME_SPAN_SECOND;
	return TRUE;
}

/* EN: Find a visible native completion popup served by SourceKit-LSP.
 * RU: Ищет видимый штатный список дополнения SourceKit-LSP. */
static gboolean sourcekit_popup(void)
{
	GList *windows = gtk_window_list_toplevels();
	gboolean found = FALSE;
	for (GList *item = windows; item && !found; item = item->next)
	{
		GtkWidget *popup = item->data;
		if (!gtk_widget_get_visible(popup) ||
			!g_str_equal(gtk_widget_get_name(popup), "insight-completion-popup"))
			continue;
		GtkWidget *footer = named(popup, "insight-completion-details");
		found = footer && g_str_has_prefix(gtk_label_get_text(GTK_LABEL(footer)), "SourceKit-LSP");
	}
	g_list_free(windows);
	return found;
}

/* EN: Send Return to origin to accept the native completion row.
 * RU: Передаёт Return в origin для принятия строки штатного дополнения. */
static void accept_completion(void)
{
	GtkWidget *editor = GTK_WIDGET(origin->editor->sci);
	GdkEvent *event = gdk_event_new(GDK_KEY_PRESS);
	event->key.window = g_object_ref(gtk_widget_get_window(editor));
	event->key.send_event = TRUE;
	event->key.keyval = GDK_KEY_Return;
	gboolean handled = FALSE;
	g_signal_emit_by_name(editor, "key-press-event", &event->key, &handled);
	g_assert_true(handled);
	gdk_event_free(event);
}

/* EN: Capture widget's native window as JPEG if the environment variable names a path.
 * RU: Снимает настоящее окно widget в JPEG, если переменная variable задаёт путь. */
static void capture_widget(GtkWidget *widget, const gchar *variable)
{
	const gchar *path = g_getenv(variable);
	if (!path || !*path)
		return;
	GdkWindow *surface = gtk_widget_get_window(widget);
	GdkPixbuf *pixels = gdk_pixbuf_get_from_window(surface, 0, 0,
		gdk_window_get_width(surface), gdk_window_get_height(surface));
	g_assert_nonnull(pixels);
	GError *error = NULL;
	gdk_pixbuf_save(pixels, path, "jpeg", &error, "quality", "91", NULL);
	g_assert_no_error(error);
	g_object_unref(pixels);
}

/* EN: Advance the native SwiftPM checks. data is unused; completion exits Geany.
 * RU: Продвигает нативные проверки SwiftPM. data не используется, успех закрывает Geany. */
static gboolean step(gpointer data)
{
	(void)data;
	GeanyDocument *doc = document_get_current();
	switch (phase)
	{
		case 0:
			if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, usage_path))
				break;
			origin = doc;
			window = gtk_widget_get_toplevel(GTK_WIDGET(origin->editor->sci));
			gtk_window_resize(GTK_WINDOW(window), 1130, 640);
			command("insight-swift-start");
			diagnostics = GTK_TREE_VIEW(named(window, "insight-swift-diagnostics"));
			locations = GTK_TREE_VIEW(named(window, "insight-swift-locations"));
			g_assert_nonnull(diagnostics);
			g_assert_nonnull(locations);
			phase++;
			break;
		case 1:
		{
			GtkWidget *status = named(window, "insight-swift-language-status");
			if (!g_str_equal(gtk_label_get_text(GTK_LABEL(status)), "SourceKit-LSP ready"))
				break;
			sci_set_text(origin->editor->sci, invalid);
			phase++;
			break;
		}
		case 2:
		{
			GtkTreeModel *diagnostic_model = gtk_tree_view_get_model(diagnostics);
			GtkTreeIter row;
			if (!gtk_tree_model_get_iter_first(diagnostic_model, &row))
				break;
			gchar *message = NULL;
			gtk_tree_model_get(diagnostic_model, &row, 3, &message, -1);
			gboolean type_error = message && strstr(message, "return type 'Int'");
			g_free(message);
			if (!type_error)
				break;
			gint position = strstr(invalid, "\"🦉\"") - invalid;
			g_assert_cmpint(SEND(origin->editor->sci, SCI_INDICATORVALUEAT, 30, position), >, 0);
			phase++;
			break;
		}
		case 3:
		{
			GtkWidget *page = named(window, "insight-swift-language");
			GtkNotebook *messages = GTK_NOTEBOOK(gtk_widget_get_parent(page));
			g_assert_cmpint(gtk_notebook_get_current_page(messages), ==, gtk_notebook_page_num(messages, page));
			capture_widget(window, "GEANY_SWIFT_LANGUAGE_SCREENSHOT");
			sci_set_text(origin->editor->sci, usage);
			g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(diagnostics), NULL), ==, 0);
			caret(origin, usage, "ticks", 2);
			command("insight-goto-definition-command");
			retry();
			phase++;
			break;
		}
		case 4:
			if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, model_path))
			{
				if (retry())
					command("insight-swift-definition");
				break;
			}
			g_assert_cmpint(sci_get_current_position(doc->editor->sci), ==, strstr(model, "ticks") - model);
			gtk_notebook_set_current_page(GTK_NOTEBOOK(ui_lookup_widget(window, "notebook1")),
				document_get_notebook_page(origin));
			caret(origin, usage, "ticks", 2);
			command("insight-swift-hover");
			phase++;
			break;
		case 5:
			if (!SEND(origin->editor->sci, SCI_CALLTIPACTIVE, 0, 0))
				break;
			SEND(origin->editor->sci, SCI_CALLTIPCANCEL, 0, 0);
			command("insight-swift-references");
			retry();
			phase++;
			break;
		case 6:
			if (gtk_tree_model_iter_n_children(gtk_tree_view_get_model(locations), NULL) < 2)
			{
				if (retry())
					command("insight-swift-references");
				break;
			}
			sci_set_text(origin->editor->sci, unfinished);
			caret(origin, unfinished, ".ti", 3);
			keybindings_send_command(GEANY_KEY_GROUP_EDITOR, GEANY_KEYS_EDITOR_AUTOCOMPLETE);
			retry();
			phase++;
			break;
		case 7:
		{
			if (!sourcekit_popup())
			{
				if (retry())
					keybindings_send_command(GEANY_KEY_GROUP_EDITOR, GEANY_KEYS_EDITOR_AUTOCOMPLETE);
				break;
			}
			accept_completion();
			gchar *text = sci_get_contents(origin->editor->sci, -1);
			g_assert_cmpstr(text, ==, usage);
			g_free(text);
			keybindings_send_command(GEANY_KEY_GROUP_EDITOR, GEANY_KEYS_EDITOR_UNDO);
			text = sci_get_contents(origin->editor->sci, -1);
			g_assert_cmpstr(text, ==, unfinished);
			g_free(text);
			GtkWidget *stop = named(window, "insight-swift-language-stop-button");
			gtk_button_clicked(GTK_BUTTON(stop));
			g_assert_false(gtk_widget_get_sensitive(stop));
			document_set_text_changed(origin, FALSE);
			g_print("SourceKit-LSP passed live diagnostics, cross-file definitions and references, hover, UTF-16 completion and Undo\n");
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
			return G_SOURCE_REMOVE;
		}
	}
	return G_SOURCE_CONTINUE;
}

#include "swift_refactoring_gui.inc"

/* EN: Fail a stalled end-to-end check and report the active rename status, if any. data is unused.
 * RU: Завершает зависшую проверку и сообщает состояние переименования при наличии. data не используется. */
static gboolean timeout(gpointer data)
{
	(void)data;
	GtkWidget *dialog = find_rename();
	GtkWidget *status = dialog ? named(dialog, "insight-swift-rename-status") : NULL;
	g_error("Swift language test timed out at phase %u (%s)", phase,
		status ? gtk_label_get_text(GTK_LABEL(status)) : "no rename dialog");
	return G_SOURCE_REMOVE;
}

/* EN: Run the native Swift fixture. argc and argv select the refactoring scenario
 * with --refactoring. Return 77 when GUI tests or the local Swift runtime are unavailable.
 * RU: Запускает штатный сценарий Swift. argc и argv выбирают сценарий рефакторинга
 * с --refactoring. Возвращает 77 без режима GUI-проверок либо инструментария Swift. */
int main(int argc, char **argv)
{
	gboolean refactoring = argc > 1 && g_str_equal(argv[1], "--refactoring");
	if (!g_getenv("GEANY_RUN_GUI_TESTS") || (!g_getenv("DISPLAY") && !g_getenv("WAYLAND_DISPLAY")))
		return 77;
	gchar *server = g_find_program_in_path("sourcekit-lsp");
	gchar *python = g_find_program_in_path("python3");
	gboolean available = server && python;
	g_free(server);
	g_free(python);
	if (!available)
		return 77;
	gchar *directory = g_dir_make_tmp("swift-language-native-XXXXXX", NULL);
	g_assert_nonnull(directory);
	gchar *sources = g_build_filename(directory, "Sources", "SwiftFixture", NULL);
	g_assert_cmpint(g_mkdir_with_parents(sources, 0700), ==, 0);
	gchar *package = g_build_filename(directory, "Package.swift", NULL);
	usage_path = g_build_filename(sources, "Measure.swift", NULL);
	model_path = g_build_filename(sources, "Counter.swift", NULL);
	g_assert_true(g_file_set_contents(package, manifest, -1, NULL));
	g_assert_true(g_file_set_contents(usage_path, refactoring ? refactor_usage : usage, -1, NULL));
	g_assert_true(g_file_set_contents(model_path, refactoring ? refactor_model : model, -1, NULL));
	gchar *profile = g_build_filename(directory, "profile", NULL);
	gchar *args[] = {"swift-language-test", "--new-instance", "--no-session", "--config",
		profile, usage_path, NULL};
	g_log_set_always_fatal(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL);
	g_timeout_add(125, refactoring ? refactor_step : step, NULL);
	g_timeout_add_seconds(75, timeout, NULL);
	int result = main_lib(6, args);
	g_free(profile);
	g_free(model_path);
	g_free(usage_path);
	g_free(package);
	g_free(sources);
	g_free(directory);
	return result;
}
