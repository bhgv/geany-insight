/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Provides the shared Playground controls, output and buffer snapshot execution.
 * RU: Предоставляет общие команды Playground, вывод и выполнение снимка буфера. */

#include "geany.h"
#include "SciLexer.h"

#include <string.h>

#include "document.h"
#include "editor.h"
#include "filetypes.h"
#include "geanyobject.h"
#include "insight-help.h"
#include "insight-i18n.h"
#include "insight-playground.h"
#include "msgwindow.h"
#include "navqueue.h"
#include "sciwrappers.h"
#include "ui_utils.h"

typedef struct
{
	gboolean swift;
	GtkWidget *page;
	GtkWidget *run_button;
	GtkWidget *cursor_button;
	GtkWidget *selection_button;
	GtkWidget *cell_button;
	GtkWidget *stop_button;
	GtkWidget *inline_values;
	GtkWidget *expressions;
	GtkWidget *clear_values;
	GtkWidget *stdin_entry;
	GtkWidget *send_input;
	GtkWidget *send_eof;
	GtkWidget *goto_error;
	GtkLabel *source;
	GtkLabel *status;
	GtkTextView *output;
	GtkTextMark *end;
	GtkAdjustment *scroll;
	gulong handlers[5];
	InsightPlaygroundRun *run;
	guint value_document;
	guint source_document;
	guint source_first;
	guint source_last;
	guint error_line;
	gint next_cell;
	gint initial_caret;
	gint initial_anchor;
	guint64 cell_revision;
	gboolean stopping;
} PlaygroundView;

static PlaygroundView swift_playground = {.swift = TRUE};
static PlaygroundView script_playground;

#include "insight-playground/snapshot.inc"
#include "insight-playground/cells.inc"
#include "insight-playground/cell-picker.inc"
#include "insight-playground/interaction.inc"
#include "insight-playground/values.inc"

/* EN: Return the Playground language for open doc, or NONE for an unsupported buffer.
 * RU: Возвращает язык Playground для открытого doc либо NONE для другого буфера. */
static InsightPlaygroundLanguage playground_language(const GeanyDocument *doc)
{
	if (!DOC_VALID(doc) || !doc->file_type)
		return INSIGHT_PLAYGROUND_NONE;
	if (doc->file_type->id == GEANY_FILETYPES_LUA)
		return INSIGHT_PLAYGROUND_LUA;
	if (doc->file_type->id == GEANY_FILETYPES_PYTHON)
		return INSIGHT_PLAYGROUND_PYTHON;
	if (doc->file_type == filetypes_lookup_by_name("Swift"))
		return INSIGHT_PLAYGROUND_SWIFT;
	return INSIGHT_PLAYGROUND_NONE;
}

/* EN: Test whether language can execute in view's Swift or shared script tab.
 * RU: Проверяет, можно ли выполнить language во вкладке Swift или скриптов view. */
static gboolean uses_view(const PlaygroundView *view, InsightPlaygroundLanguage language)
{
	if (view->swift)
		return language == INSIGHT_PLAYGROUND_SWIFT;
	return language == INSIGHT_PLAYGROUND_LUA || language == INSIGHT_PLAYGROUND_PYTHON;
}

/* EN: Refresh view's available controls from the active buffer and any ongoing run.
 * RU: Обновляет доступность команд view по активному буферу и текущему запуску. */
static void update_buttons(PlaygroundView *view)
{
	GeanyDocument *doc = document_get_current();
	InsightPlaygroundLanguage language = playground_language(doc);
	gboolean supported = uses_view(view, language);
	gtk_widget_set_sensitive(view->run_button, supported && !view->run);
	gtk_widget_set_sensitive(view->cursor_button, supported && !view->run);
	if (view->selection_button)
		gtk_widget_set_sensitive(view->selection_button, supported && !view->run &&
			has_run_selection(doc->editor->sci));
	if (view->cell_button)
		gtk_widget_set_sensitive(view->cell_button, supported && !view->run);
	gtk_widget_set_sensitive(view->stop_button, view->run && !view->stopping);
	gtk_widget_set_sensitive(view->inline_values, !view->run);
	if (view->expressions)
	{
		gtk_widget_set_visible(view->expressions, language == INSIGHT_PLAYGROUND_PYTHON);
		gtk_widget_set_sensitive(view->expressions, !view->run &&
			gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(view->inline_values)));
	}
	gtk_widget_set_sensitive(view->clear_values, supported &&
		g_object_get_data(G_OBJECT(doc->editor->sci), PLAYGROUND_INLINE_KEY) == view);
	if (view->stdin_entry)
	{
		input_changed(NULL, view);
		gtk_widget_set_sensitive(view->goto_error, !view->run && view->error_line != 0);
	}
}

/* EN: Refresh the panel in data after object activates doc. object and doc are unused.
 * RU: Обновляет панель из data после активации doc. object и doc не используются. */
static void document_activated(GObject *object, GeanyDocument *doc, gpointer data)
{
	(void)object;
	(void)doc;
	update_buttons(data);
}

/* EN: Clear stale values when object reports a filetype change in doc.
 * old_type is unused. data points to the affected panel and its error location.
 * RU: Удаляет устаревшие значения при смене типа doc от object.
 * old_type не используется. data указывает на панель и её позицию ошибки. */
static void filetype_changed(GObject *object, GeanyDocument *doc, GeanyFiletype *old_type, gpointer data)
{
	(void)object;
	(void)old_type;
	invalidate_error(data, doc);
	invalidate_values(data, doc);
	update_buttons(data);
}

/* EN: Refresh dependent controls when button toggles inline values for the panel in data.
 * RU: Обновляет зависимые команды панели из data при переключении значений button. */
static void inline_toggled(GtkToggleButton *button, gpointer data)
{
	(void)button;
	update_buttons(data);
}

/* EN: Append decoded text to the panel in data, following at the bottom.
 * RU: Добавляет декодированный text в панель из data и прокручивает вывод внизу. */
static void append_output(const gchar *text, gpointer data)
{
	PlaygroundView *view = data;
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view->output);
	GtkTextIter end;
	gboolean follow = gtk_adjustment_get_value(view->scroll) +
		gtk_adjustment_get_page_size(view->scroll) >= gtk_adjustment_get_upper(view->scroll) - 1;
	gtk_text_buffer_get_end_iter(buffer, &end);
	gtk_text_buffer_insert(buffer, &end, text, -1);
	if (follow)
		gtk_text_view_scroll_to_mark(view->output, view->end, 0, FALSE, 0, 0);
}

/* EN: Set view's status label to swift_key or script_key for its tab.
 * RU: Устанавливает состояние view по ключу swift_key или script_key для её вкладки. */
static void set_status(PlaygroundView *view, const gchar *swift_key, const gchar *script_key)
{
	insight_i18n_key(G_OBJECT(view->status), "label", view->swift ? swift_key : script_key);
}

/* EN: Add error text to view's output, replacing invalid UTF-8 bytes.
 * RU: Добавляет error в вывод view, заменяя неверные байты UTF-8. */
static void append_error(PlaygroundView *view, const gchar *error)
{
	if (!error)
		return;
	gchar *message = g_utf8_make_valid(error, -1);
	append_output(message, view);
	g_free(message);
}

/* EN: Present result and exit_status (including error details) and release the
 * completed run in panel data. Advance the editor after successful cell runs when requested.
 * RU: Показывает result и exit_status с деталями error и освобождает
 * завершившийся запуск панели из data. При необходимости переходит к следующей ячейке при успехе. */
static void show_result(InsightPlaygroundRunResult result, gint exit_status, const gchar *error, gpointer data)
{
	PlaygroundView *view = data;
	switch (result)
	{
		case INSIGHT_PLAYGROUND_EXITED:
			if (!exit_status)
				set_status(view, "Swift finished", "Playground finished");
			else
			{
				gchar *value = g_strdup_printf("%d", exit_status);
				const gchar *key = view->swift ? "Swift exited with status {value}" :
					"Script exited with status {value}";
				insight_i18n_text(G_OBJECT(view->status), "label", key, value);
				g_free(value);
			}
			break;
		case INSIGHT_PLAYGROUND_INTERRUPTED:
			set_status(view, "Swift terminated unexpectedly", "Script terminated unexpectedly");
			break;
		case INSIGHT_PLAYGROUND_STOPPED:
			set_status(view, "Swift stopped", "Playground stopped");
			break;
		case INSIGHT_PLAYGROUND_OUTPUT_LIMIT:
			set_status(view, "Swift stopped at the output limit", "Playground stopped at the output limit");
			break;
		case INSIGHT_PLAYGROUND_LAUNCH_ERROR:
			set_status(view, "Could not start Swift", "Could not start Playground");
			break;
		case INSIGHT_PLAYGROUND_IO_ERROR:
			set_status(view, "Could not read Swift output", "Could not read Playground output");
			break;
	}
	if (error)
	{
		append_output("\n", view);
		append_error(view, error);
	}
	view->run = NULL;
	view->value_document = 0;
	if (result != INSIGHT_PLAYGROUND_EXITED || !exit_status)
		view->error_line = 0;
	view->stopping = FALSE;
	if (result == INSIGHT_PLAYGROUND_EXITED && exit_status == 0)
		advance_cell(view);
	update_buttons(view);
}

/* EN: Stop the run owned by panel data and keep its output. widget is unused.
 * RU: Останавливает запуск панели из data и сохраняет вывод. widget не используется. */
static void stop_clicked(GtkWidget *widget, gpointer data)
{
	(void)widget;
	PlaygroundView *view = data;
	if (view->run && !view->stopping)
	{
		view->stopping = TRUE;
		insight_playground_run_stop(view->run);
		set_status(view, "Stopping Swift…", "Stopping Playground…");
		update_buttons(view);
	}
}

/* EN: Detach the widget's view in data and stop its run before its UI is freed.
 * RU: Отсоединяет панель widget из data и останавливает запуск до освобождения интерфейса. */
static void page_destroyed(GtkWidget *widget, gpointer data)
{
	(void)widget;
	PlaygroundView *view = data;
	insight_playground_run_close(view->run);
	for (guint i = 0; i < G_N_ELEMENTS(view->handlers); i++)
		g_signal_handler_disconnect(geany_object, view->handlers[i]);
	*view = (PlaygroundView){.swift = view->swift};
}

static void run_buffer(PlaygroundView *view, GeanyDocument *doc, PlaygroundAction action);

/* EN: Execute the active buffer for panel data with the range selected by widget.
 * RU: Выполняет активный буфер панели из data в диапазоне, заданном widget. */
static void run_clicked(GtkWidget *widget, gpointer data)
{
	PlaygroundView *view = data;
	PlaygroundAction action = PLAYGROUND_BUFFER;
	if (widget == view->cursor_button)
		action = PLAYGROUND_TO_CURSOR;
	else if (widget == view->selection_button)
		action = PLAYGROUND_SELECTION;
	run_buffer(view, document_get_current(), action);
}

#include "insight-playground/panel.inc"

/* EN: Show doc and span in view according to action, with the optional cell title.
 * RU: Показывает doc и span в view согласно action с необязательным заголовком title. */
static void show_source(PlaygroundView *view, GeanyDocument *doc, const PlaygroundSpan *span,
	PlaygroundAction action, const gchar *title)
{
	gtk_widget_set_tooltip_text(GTK_WIDGET(view->source), doc->file_name);
	if (!doc->file_name && action == PLAYGROUND_BUFFER)
	{
		insight_i18n_key(G_OBJECT(view->source), "label", "Untitled");
		return;
	}
	gchar *name = doc->file_name ? g_path_get_basename(doc->file_name) : g_strdup(insight_tr("Untitled"));
	gchar *scope = NULL;
	if (action == PLAYGROUND_TO_CURSOR)
		scope = insight_i18n_printf("%s through line %d", name, span->last + 1);
	else if (title && *title)
		scope = g_strdup_printf("%s · %s", name, title);
	else if (action != PLAYGROUND_BUFFER)
		scope = insight_i18n_printf("%s, lines %d–%d", name, span->first + 1, span->last + 1);
	else
		scope = g_strdup(name);
	insight_i18n_text(G_OBJECT(view->source), "label", "{value}", scope);
	if (title && *title)
	{
		gchar *tooltip = g_strconcat(scope, "\n", doc->file_name ? doc->file_name : "", NULL);
		gtk_widget_set_tooltip_text(GTK_WIDGET(view->source), tooltip);
		g_free(tooltip);
	}
	g_free(scope);
	g_free(name);
}

/* EN: Execute doc's range for action in view, or open the cell chooser.
 * Cell runs replace only the values inside the executed range.
 * RU: Выполняет диапазон doc по action в view либо открывает список ячеек.
 * Запуск ячейки меняет значения только в выполненном диапазоне. */
static void run_buffer(PlaygroundView *view, GeanyDocument *doc, PlaygroundAction action)
{
	InsightPlaygroundLanguage language = playground_language(doc);
	if (!uses_view(view, language))
	{
		const gchar *key = view->swift ? "Open a Swift buffer to run Playground" :
			"Open a Lua or Python buffer to run Playground";
		ui_set_statusbar(FALSE, "%s", insight_tr(key));
		return;
	}
	reveal_page(view);
	ScintillaObject *sci = doc->editor->sci;
	gboolean replay = action == PLAYGROUND_THROUGH_CELL;
	gboolean cell = action == PLAYGROUND_CELL || action == PLAYGROUND_CELL_ADVANCE || replay;
	if ((cell || action == PLAYGROUND_PICK_CELL) && sci_get_length(sci) > SCRIPT_PLAYGROUND_LIMIT)
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("Playground script exceeds 4 MiB"));
		return;
	}
	if (action == PLAYGROUND_PICK_CELL)
	{
		pick_cell(view, doc, language);
		return;
	}
	if (view->run)
		return;
	if (action == PLAYGROUND_SELECTION && !has_run_selection(sci))
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("Select one continuous range to run it"));
		return;
	}

	CellAtCaret current = {.next = -1};
	PlaygroundSpan span;
	if (cell)
	{
		current = cell_at_caret(sci, language);
		span = current.span;
	}
	else
		span = snapshot_span(sci, action);
	if (replay)
		span.first = span.start = 0;
	if (cell && span.start == span.end)
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("This Playground cell is empty"));
		g_free(current.title);
		return;
	}
	show_source(view, doc, &span, action, replay ? NULL : current.title);
	g_free(current.title);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(view->output), "", 0);
	if (cell)
		clear_value_lines(view, sci, span.first, span.last);
	else
		clear_inline_values(view, sci);
	view->error_line = 0;
	view->source_document = 0;
	view->next_cell = action == PLAYGROUND_CELL_ADVANCE ? current.next : -1;
	view->initial_caret = sci_get_current_position(sci);
	view->initial_anchor = scintilla_send_message(sci, SCI_GETANCHOR, 0, 0);
	if (view->stdin_entry)
		gtk_entry_set_text(GTK_ENTRY(view->stdin_entry), "");
	const gchar *failure = NULL;
	gsize length = 0;
	gchar *text = snapshot_text(sci, &span, language, action, &length, &failure);
	if (!text)
	{
		insight_i18n_key(G_OBJECT(view->status), "label", failure);
		update_buttons(view);
		return;
	}
	gchar *directory = doc->real_path ? g_path_get_dirname(doc->real_path) : NULL;
	gchar *tools = g_build_filename(app->datadir, "insight", "tools", NULL);
	gboolean values = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(view->inline_values));
	InsightPlaygroundOptions options = {
		.language = language,
		.filename = doc->real_path,
		.directory = directory,
		.tools_directory = tools,
		.python_expressions = view->expressions &&
			gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(view->expressions)),
		.selection = action == PLAYGROUND_SELECTION,
		.location = view->swift ? NULL : remember_error,
		.input_changed = view->swift ? NULL : input_changed,
	};
	view->value_document = values ? doc->id : 0;
	GError *error = NULL;
	view->run = insight_playground_run_start(text, length, &options, append_output,
		values ? show_inline_value : NULL, show_result, view, &error);
	g_free(tools);
	g_free(text);
	g_free(directory);
	if (view->run)
	{
		if (!view->swift)
		{
			view->source_document = doc->id;
			view->source_first = span.first + 1;
			view->source_last = span.last + 1;
		}
		set_status(view, "Swift is running…", "Playground is running…");
	}
	else
	{
		view->value_document = 0;
		if (view->swift && g_error_matches(error, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT))
			insight_i18n_key(G_OBJECT(view->status), "label", values ?
				"Swift or swiftc was not found in PATH" : "Swift was not found in PATH");
		else
			set_status(view, "Could not start Swift", "Could not start Playground");
		if (error)
			append_error(view, error->message);
		g_clear_error(&error);
	}
	update_buttons(view);
}

#include "insight-playground/menu.inc"

/* EN: Tear down the Playground pages and stop their interpreters before editor shutdown.
 * RU: Закрывает вкладки Playground и останавливает интерпретаторы перед выходом. */
void insight_playground_finalize(void)
{
	if (swift_playground.page)
		gtk_widget_destroy(swift_playground.page);
	if (script_playground.page)
		gtk_widget_destroy(script_playground.page);
}
