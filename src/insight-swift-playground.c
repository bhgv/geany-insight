/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Adds a Swift buffer runner and its output page to the editor workbench.
 * RU: Добавляет в редактор запуск буфера Swift и вкладку вывода. */

#include "geany.h"

#include <string.h>

#include "document.h"
#include "editor.h"
#include "filetypes.h"
#include "geanyobject.h"
#include "insight-help.h"
#include "insight-i18n.h"
#include "insight-swift-playground.h"
#include "msgwindow.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "../insight/desktop/swift_playground.h"

static struct
{
	GtkWidget *page;
	GtkWidget *run_button;
	GtkWidget *cursor_button;
	GtkWidget *stop_button;
	GtkWidget *inline_values;
	GtkWidget *clear_values;
	GtkLabel *source;
	GtkLabel *status;
	GtkTextView *output;
	GtkTextMark *end;
	GtkAdjustment *scroll;
	gulong handlers[2];
	InsightSwiftRun *run;
	guint value_document;
	gboolean stopping;
} playground;

#include "insight-swift/playground-values.inc"

/* EN: Return whether doc is a live editor buffer with the Swift filetype.
 * RU: Проверяет, открыт ли буфер doc с типом файла Swift. */
static gboolean swift_document(const GeanyDocument *doc)
{
	return DOC_VALID(doc) && doc->file_type == filetypes_lookup_by_name("Swift");
}

/* EN: Set the Playground action sensitivity for the active buffer and run.
 * RU: Настраивает доступность действий по текущему буферу и состоянию запуска. */
static void update_buttons(void)
{
	GeanyDocument *doc = document_get_current();
	gtk_widget_set_sensitive(playground.run_button,
		!playground.run && swift_document(doc));
	gtk_widget_set_sensitive(playground.cursor_button,
		!playground.run && swift_document(doc));
	gtk_widget_set_sensitive(playground.stop_button, playground.run && !playground.stopping);
	gtk_widget_set_sensitive(playground.inline_values, !playground.run);
	gtk_widget_set_sensitive(playground.clear_values, swift_document(doc) &&
		g_object_get_data(G_OBJECT(doc->editor->sci), SWIFT_INLINE_KEY) != NULL);
}

/* EN: Refresh the buttons after object reports activation of doc. data is unused.
 * RU: Обновляет кнопки после сигнала object об активации doc. data не используется. */
static void document_activated(GObject *object, GeanyDocument *doc, gpointer data)
{
	(void)object;
	(void)doc;
	(void)data;
	update_buttons();
}

/* EN: Refresh the buttons when object reports a filetype change in doc.
 * old_type and data are unused because the active buffer determines sensitivity.
 * RU: Обновляет кнопки при сигнале object о смене типа файла doc.
 * old_type и data не нужны, доступность определяется активным буфером. */
static void filetype_changed(GObject *object, GeanyDocument *doc, GeanyFiletype *old_type, gpointer data)
{
	(void)old_type;
	document_activated(object, doc, data);
}

/* EN: Append text from the active run and follow it when the view is already
 * at the bottom. data is unused. The text has been decoded to UTF-8.
 * RU: Добавляет text текущего запуска и прокручивает вывод, если вид уже внизу.
 * data не используется. text уже декодирован в UTF-8. */
static void append_output(const gchar *text, gpointer data)
{
	(void)data;
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(playground.output);
	GtkTextIter end;
	gboolean follow = gtk_adjustment_get_value(playground.scroll) +
		gtk_adjustment_get_page_size(playground.scroll) >= gtk_adjustment_get_upper(playground.scroll) - 1;
	gtk_text_buffer_get_end_iter(buffer, &end);
	gtk_text_buffer_insert(buffer, &end, text, -1);
	if (follow)
		gtk_text_view_scroll_to_mark(playground.output, playground.end, 0, FALSE, 0, 0);
}

/* EN: Display result and exit_status for the last run, including error details
 * when available. data is unused. Re-enable running from the current Swift buffer.
 * RU: Показывает result и exit_status последнего запуска, добавляя error при
 * наличии. data не используется. Снова разрешает запуск из текущего буфера Swift. */
static void show_result(InsightSwiftRunResult result, gint exit_status, const gchar *error, gpointer data)
{
	(void)data;
	const gchar *status = "Swift finished";
	switch (result)
	{
		case INSIGHT_SWIFT_EXITED:
			if (exit_status)
			{
				gchar *value = g_strdup_printf("%d", exit_status);
				insight_i18n_text(G_OBJECT(playground.status), "label", "Swift exited with status {value}", value);
				g_free(value);
				status = NULL;
			}
			break;
		case INSIGHT_SWIFT_INTERRUPTED:
			status = "Swift terminated unexpectedly";
			break;
		case INSIGHT_SWIFT_STOPPED:
			status = "Swift stopped";
			break;
		case INSIGHT_SWIFT_OUTPUT_LIMIT:
			status = "Swift stopped at the output limit";
			break;
		case INSIGHT_SWIFT_LAUNCH_ERROR:
		case INSIGHT_SWIFT_IO_ERROR:
			status = result == INSIGHT_SWIFT_LAUNCH_ERROR ? "Could not start Swift" : "Could not read Swift output";
			if (error)
			{
				append_output("\n", NULL);
				gchar *text = g_utf8_make_valid(error, -1);
				append_output(text, NULL);
				g_free(text);
			}
			break;
	}
	if (status)
		insight_i18n_key(G_OBJECT(playground.status), "label", status);
	playground.run = NULL;
	playground.value_document = 0;
	playground.stopping = FALSE;
	update_buttons();
}

/* EN: Cancel the active run from widget, leaving its current output visible.
 * data is unused. Further Stop requests are disabled until completion.
 * RU: Отменяет запуск по widget, сохраняя видимый вывод. data не используется.
 * Повторная остановка недоступна до завершения. */
static void stop_clicked(GtkWidget *widget, gpointer data)
{
	(void)widget;
	(void)data;
	if (playground.run && !playground.stopping)
	{
		playground.stopping = TRUE;
		insight_swift_run_stop(playground.run);
		insight_i18n_key(G_OBJECT(playground.status), "label", "Stopping Swift…");
		update_buttons();
	}
}

/* EN: Release the page represented by widget and stop any process it owns.
 * data is unused. Pending callbacks can no longer touch the destroyed UI.
 * RU: Освобождает панель widget и останавливает принадлежащий ей процесс.
 * data не используется. Отложенные обработчики больше не трогают интерфейс. */
static void page_destroyed(GtkWidget *widget, gpointer data)
{
	(void)widget;
	(void)data;
	insight_swift_run_close(playground.run);
	for (guint i = 0; i < G_N_ELEMENTS(playground.handlers); i++)
		g_signal_handler_disconnect(geany_object, playground.handlers[i]);
	memset(&playground, 0, sizeof playground);
}

/* EN: Build the Swift Playground page once and connect its native editor actions.
 * RU: Однократно создаёт вкладку Swift Playground и подключает команды редактора. */
static void create_page(void)
{
	GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	GtkWidget *source = gtk_label_new(NULL);
	GtkWidget *status = gtk_label_new(NULL);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *output = gtk_text_view_new();
	GtkWidget *tab = gtk_label_new(NULL);
	playground.page = page;
	playground.source = GTK_LABEL(source);
	playground.status = GTK_LABEL(status);
	playground.output = GTK_TEXT_VIEW(output);
	playground.scroll = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll));
	playground.run_button = gtk_button_new();
	playground.cursor_button = gtk_button_new();
	playground.stop_button = gtk_button_new();
	playground.inline_values = gtk_check_button_new();
	playground.clear_values = gtk_button_new();
	gtk_widget_set_name(page, "insight-swift-playground");
	g_object_set_data(G_OBJECT(page), "insight-message-keep-active", GINT_TO_POINTER(1));
	gtk_widget_set_name(playground.run_button, "insight-swift-playground-run");
	gtk_widget_set_name(playground.cursor_button, "insight-swift-playground-cursor-button");
	gtk_widget_set_name(playground.stop_button, "insight-swift-playground-stop");
	gtk_widget_set_name(playground.inline_values, "insight-swift-playground-inline-values");
	gtk_widget_set_name(playground.clear_values, "insight-swift-playground-clear-values");
	gtk_widget_set_name(output, "insight-swift-playground-output");
	gtk_widget_set_name(status, "insight-swift-playground-status");
	insight_i18n_key(G_OBJECT(tab), "label", "Swift Playground");
	insight_i18n_key(G_OBJECT(playground.run_button), "label", "Run");
	insight_i18n_key(G_OBJECT(playground.cursor_button), "label", "Run to Cursor");
	insight_i18n_key(G_OBJECT(playground.stop_button), "label", "Stop");
	insight_i18n_key(G_OBJECT(playground.inline_values), "label", "Inline values");
	insight_i18n_key(G_OBJECT(playground.clear_values), "label", "Clear values");
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(playground.inline_values), TRUE);
	insight_i18n_key(G_OBJECT(status), "label", "Ready to run Swift");
	gtk_label_set_xalign(GTK_LABEL(source), 0.0f);
	gtk_label_set_ellipsize(GTK_LABEL(source), PANGO_ELLIPSIZE_START);
	gtk_label_set_ellipsize(GTK_LABEL(status), PANGO_ELLIPSIZE_END);
	gtk_text_view_set_monospace(playground.output, TRUE);
	gtk_text_view_set_editable(playground.output, FALSE);
	gtk_text_view_set_cursor_visible(playground.output, FALSE);
	gtk_text_view_set_wrap_mode(playground.output, GTK_WRAP_WORD_CHAR);
	gtk_text_view_set_left_margin(playground.output, 6);
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(playground.output);
	GtkTextIter end;
	gtk_text_buffer_get_end_iter(buffer, &end);
	playground.end = gtk_text_buffer_create_mark(buffer, NULL, &end, FALSE);
	gtk_container_set_border_width(GTK_CONTAINER(page), 4);
	gtk_box_pack_start(GTK_BOX(page), controls, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(controls), playground.run_button, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(controls), playground.cursor_button, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(controls), playground.stop_button, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(controls), playground.inline_values, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(controls), playground.clear_values, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(controls), source, TRUE, TRUE, 0);
	gtk_box_pack_end(GTK_BOX(controls), insight_panel_help_button("swift-playground.md"), FALSE, FALSE, 0);
	gtk_box_pack_end(GTK_BOX(controls), status, FALSE, FALSE, 0);
	gtk_container_add(GTK_CONTAINER(scroll), output);
	gtk_box_pack_start(GTK_BOX(page), scroll, TRUE, TRUE, 0);
	gtk_notebook_append_page(GTK_NOTEBOOK(main_widgets.message_window_notebook), page, tab);
	g_signal_connect(playground.run_button, "clicked", G_CALLBACK(insight_swift_playground_run), NULL);
	g_signal_connect(playground.cursor_button, "clicked", G_CALLBACK(insight_swift_playground_run),
		GINT_TO_POINTER(TRUE));
	g_signal_connect(playground.stop_button, "clicked", G_CALLBACK(stop_clicked), NULL);
	g_signal_connect(playground.clear_values, "clicked", G_CALLBACK(clear_values_clicked), NULL);
	g_signal_connect(page, "destroy", G_CALLBACK(page_destroyed), NULL);
	playground.handlers[0] = g_signal_connect_after(geany_object, "document-activate",
		G_CALLBACK(document_activated), NULL);
	playground.handlers[1] = g_signal_connect_after(geany_object, "document-filetype-set",
		G_CALLBACK(filetype_changed), NULL);
	gtk_widget_show(tab);
	gtk_widget_show_all(page);
	update_buttons();
}

/* EN: Create the page if needed, then reveal it in the message notebook.
 * RU: При необходимости создаёт вкладку и показывает её в панели сообщений. */
static void reveal_page(void)
{
	if (!playground.page)
		create_page();
	GtkNotebook *notebook = GTK_NOTEBOOK(main_widgets.message_window_notebook);
	msgwin_switch_tab(gtk_notebook_page_num(notebook, playground.page), TRUE);
}

/* EN: Open an unsaved Swift example from the menu. widget and data are unused.
 * The example runs when the user presses Run.
 * RU: Открывает из меню несохранённый пример Swift. widget и data не используются.
 * Пример запускается кнопкой Run. */
void insight_swift_playground_new(GtkWidget *widget, gpointer data)
{
	(void)widget;
	(void)data;
	GeanyFiletype *filetype = filetypes_lookup_by_name("Swift");
	if (!filetype)
		return;
	document_new_file(NULL, filetype,
		"let numbers = [1, 2, 3, 4]\n"
		"print(numbers.map { $0 * $0 })\n");
	reveal_page();
	update_buttons();
}

/* EN: Run the active Swift buffer, including unsaved edits. widget is unused.
 * Non-NULL data limits execution to the caret line inclusive. An active run blocks new ones.
 * RU: Запускает активный буфер Swift с несохранёнными правками. widget не используется.
 * При ненулевом data выполняет код по строку курсора включительно. Повторный запуск блокируется. */
void insight_swift_playground_run(GtkWidget *widget, gpointer data)
{
	(void)widget;
	GeanyDocument *doc = document_get_current();
	if (!swift_document(doc))
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("Open a Swift buffer to run Playground"));
		return;
	}
	reveal_page();
	if (playground.run)
		return;
	ScintillaObject *sci = doc->editor->sci;
	gint length = sci_get_length(sci);
	gint line = -1;
	if (data)
	{
		line = sci_get_line_from_position(sci, sci_get_current_position(sci));
		if (line + 1 < sci_get_line_count(sci))
			length = sci_get_position_from_line(sci, line + 1);
	}
	gchar *text = length ? sci_get_contents_range(sci, 0, length) : g_strdup("");
	gchar *directory = doc->real_path ? g_path_get_dirname(doc->real_path) : NULL;
	gchar *name = doc->file_name ? g_path_get_basename(doc->file_name) : NULL;
	if (line >= 0)
	{
		gchar *scope = insight_i18n_printf("%s through line %d", name ? name : insight_tr("Untitled"), line + 1);
		insight_i18n_text(G_OBJECT(playground.source), "label", "{value}", scope);
		g_free(scope);
	}
	else if (name)
		insight_i18n_text(G_OBJECT(playground.source), "label", "{value}", name);
	else
		insight_i18n_key(G_OBJECT(playground.source), "label", "Untitled");
	g_free(name);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(playground.output), "", 0);
	clear_inline_values(sci);
	gboolean values = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(playground.inline_values));
	gchar *logger = values ? g_build_filename(app->datadir, "insight", "tools",
		"swift_playground_logger.swift", NULL) : NULL;
	playground.value_document = values ? doc->id : 0;
	GError *error = NULL;
	playground.run = insight_swift_run_start(text, length, directory, logger, append_output,
		values ? show_inline_value : NULL, show_result, NULL, &error);
	g_free(logger);
	g_free(text);
	g_free(directory);
	if (playground.run)
		insight_i18n_key(G_OBJECT(playground.status), "label", "Swift is running…");
	else
	{
		playground.value_document = 0;
		const gchar *status = g_error_matches(error, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT) ?
			(values ? "Swift or swiftc was not found in PATH" : "Swift was not found in PATH") :
			"Could not start Swift";
		insight_i18n_key(G_OBJECT(playground.status), "label", status);
		if (error)
		{
			gchar *message = g_utf8_make_valid(error->message, -1);
			append_output(message, NULL);
			g_free(message);
			g_error_free(error);
		}
	}
	update_buttons();
}

/* EN: Tear down the Swift page and any running script before editor shutdown.
 * RU: Закрывает панель Swift и текущий скрипт до завершения работы редактора. */
void insight_swift_playground_finalize(void)
{
	if (playground.page)
		gtk_widget_destroy(playground.page);
}
