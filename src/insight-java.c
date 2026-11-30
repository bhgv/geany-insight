/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Connects the JDK compiler, JVM and JDI debugger to Java buffers and an editor window.
 * RU: Подключает компилятор JDK, JVM и отладчик JDI к буферам Java и окну редактора. */

#include "geany.h"
#include "document.h"
#include "editor.h"
#include "filetypes.h"
#include "geanyobject.h"
#include "insight-i18n.h"
#include "insight-java.h"
#include "navqueue.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "../insight/desktop/playground_run.h"

typedef enum { JAVA_RUN, JAVA_CHECK, JAVA_DEBUG, JAVA_BREAKPOINT, JAVA_CLEAR } JavaAction;

enum { JAVA_BREAKPOINT_MARKER = 14, JAVA_ACTIVE_MARKER = 13, JAVA_BREAKPOINT_MASK = 1u << 14 };

typedef struct
{
	GtkWidget *window, *stop, *source, *send, *eof, *control[4];
	GtkEntry *input;
	GtkLabel *status;
	GtkTextView *output, *stack, *locals;
	InsightPlaygroundRun *run;
	JavaAction action;
	guint document;
	gint lines;
	guint line;
	gboolean paused;
	gboolean stopping;
} JavaView;

static JavaView *java_view;

/* EN: Return the original unmodified source for view, if still open.
 * RU: Возвращает исходный неизменённый буфер view, пока он открыт. */
static GeanyDocument *java_source(const JavaView *view)
{
	return view->document ? document_find_by_id(view->document) : NULL;
}

/* EN: Set the temporary source marker for view on line, or clear it for zero.
 * RU: Ставит временную метку исходника view на line или снимает её при нуле. */
static void java_mark_source(JavaView *view, guint line)
{
	GeanyDocument *doc = java_source(view);
	if (!DOC_VALID(doc))
		return;
	ScintillaObject *sci = doc->editor->sci;
	SSM(sci, SCI_MARKERDELETEALL, JAVA_ACTIVE_MARKER, 0);
	if (line)
	{
		SSM(sci, SCI_MARKERDEFINE, JAVA_ACTIVE_MARKER, SC_MARK_BACKGROUND);
		SSM(sci, SCI_MARKERSETBACK, JAVA_ACTIVE_MARKER, view->paused ? 0x55ae68 : 0x275cdb);
		SSM(sci, SCI_MARKERSETALPHA, JAVA_ACTIVE_MARKER, 64);
		SSM(sci, SCI_MARKERADD, line - 1, JAVA_ACTIVE_MARKER);
	}
}

/* EN: Update view's buttons from the running, input and pause state.
 * RU: Обновляет кнопки view по состоянию запуска, ввода и паузы. */
static void java_controls(JavaView *view)
{
	gboolean active = view->run && !view->stopping;
	gboolean input = active && view->action != JAVA_CHECK;
	gtk_widget_set_sensitive(view->stop, active);
	gtk_widget_set_sensitive(view->source, view->document && view->line);
	gtk_widget_set_sensitive(GTK_WIDGET(view->input), input && insight_playground_run_has_input(view->run));
	gtk_widget_set_sensitive(view->send, input && insight_playground_run_can_input(view->run));
	gtk_widget_set_sensitive(view->eof, input && insight_playground_run_can_input(view->run));
	for (guint i = 0; i < G_N_ELEMENTS(view->control); i++)
		gtk_widget_set_sensitive(view->control[i], active && view->paused);
}

/* EN: Append UTF-8 text to the output of the Java view in data.
 * RU: Добавляет text в UTF-8 к выводу окна Java из data. */
static void java_output(const gchar *text, gpointer data)
{
	JavaView *view = data;
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view->output);
	GtkTextIter end;
	gtk_text_buffer_get_end_iter(buffer, &end);
	gtk_text_buffer_insert(buffer, &end, text, -1);
	gtk_text_view_scroll_to_iter(view->output, &end, 0.0, FALSE, 0, 0);
}

/* EN: Append error to view, replacing invalid UTF-8 if necessary.
 * RU: Добавляет error в view, заменяя неверные последовательности UTF-8. */
static void java_error(JavaView *view, const gchar *error)
{
	if (error)
	{
		gchar *text = g_utf8_make_valid(error, -1);
		java_output(text, view);
		java_output("\n", view);
		g_free(text);
	}
}

/* EN: Record the diagnostic line in the view from data and enable navigation.
 * RU: Показывает строку диагностики line в окне из data и включает переход. */
static void java_diagnostic(guint line, gpointer data)
{
	JavaView *view = data;
	if (view->stopping)
		return;
	view->line = MIN(line, (guint)view->lines);
	java_mark_source(view, view->line);
	java_controls(view);
}

/* EN: Show the pause in the view from data. Zero line means a frame outside the current source.
 * RU: Показывает паузу в окне из data. Нулевая line означает кадр из другого исходника. */
static void java_paused(guint line, gpointer data)
{
	JavaView *view = data;
	if (view->stopping)
		return;
	view->paused = TRUE;
	view->line = line <= (guint)view->lines ? line : 0;
	java_mark_source(view, view->line);
	if (view->line)
	{
		gchar *number = g_strdup_printf("%u", view->line);
		insight_i18n_text(G_OBJECT(view->status), "label", "Java paused at line {value}", number);
		g_free(number);
	}
	else
		insight_i18n_key(G_OBJECT(view->status), "label", "Java debugger paused");
	java_controls(view);
}

/* EN: Update the stack or locals field named name with text in the view from data. line is unused.
 * RU: Обновляет стек или переменные name текстом text в окне из data. line не используется. */
static void java_debug_data(G_GNUC_UNUSED guint line, const gchar *name, const gchar *text, gpointer data)
{
	JavaView *view = data;
	GtkTextView *target = NULL;
	if (g_str_equal(name, "stack"))
		target = view->stack;
	else if (g_str_equal(name, "locals"))
		target = view->locals;
	if (target && !view->stopping)
		gtk_text_buffer_set_text(gtk_text_view_get_buffer(target), text, -1);
}

/* EN: Report result, status and error in the Java view from data after exit.
 * RU: Показывает result, status и error в окне Java из data после завершения. */
static void java_finished(InsightPlaygroundRunResult result, gint status, const gchar *error, gpointer data)
{
	JavaView *view = data;
	view->run = NULL;
	if (view->paused || (view->action == JAVA_DEBUG && result != INSIGHT_PLAYGROUND_EXITED))
		java_mark_source(view, 0);
	view->paused = view->stopping = FALSE;
	if (result == INSIGHT_PLAYGROUND_EXITED && status)
	{
		gchar *number = g_strdup_printf("%d", status);
		insight_i18n_text(G_OBJECT(view->status), "label", "Java exited with status {value}", number);
		g_free(number);
	}
	else
	{
		const gchar *message = "Java interrupted";
		if (result == INSIGHT_PLAYGROUND_EXITED)
			message = view->action == JAVA_CHECK ? "Java compilation check passed" : "Java finished";
		else if (result == INSIGHT_PLAYGROUND_STOPPED)
			message = "Java stopped";
		else if (result == INSIGHT_PLAYGROUND_OUTPUT_LIMIT)
			message = "Java reached the output limit";
		insight_i18n_key(G_OBJECT(view->status), "label", message);
	}
	java_error(view, error);
	java_controls(view);
}

/* EN: Report input error if present and refresh the buttons in data.
 * RU: Показывает ошибку ввода error и обновляет кнопки окна из data. */
static void java_input_changed(const gchar *error, gpointer data)
{
	java_error(data, error);
	java_controls(data);
}

/* EN: Release editable source mapping after doc changes or closes in the view from data.
 * RU: Отключает привязку к исходнику после изменения или закрытия doc для окна из data. */
static void java_source_changed(G_GNUC_UNUSED GObject *object, GeanyDocument *doc, gpointer data)
{
	JavaView *view = data;
	if (view->document == doc->id)
	{
		java_mark_source(view, 0);
		view->document = 0;
		java_controls(view);
	}
}

/* EN: Use notice and editor to invalidate the snapshot mapping in data after a text edit.
 * RU: По notice и editor отключает привязку снимка в data после изменения текста. */
static gboolean java_editor_notice(GObject *object, GeanyEditor *editor, SCNotification *notice, gpointer data)
{
	if (notice->nmhdr.code == SCN_MODIFIED &&
		(notice->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)))
		java_source_changed(object, editor->document, data);
	return FALSE;
}

/* EN: Disconnect the view in data and stop its JVM when window is destroyed.
 * RU: Отключает окно из data и останавливает JVM при закрытии window. */
static void java_destroyed(G_GNUC_UNUSED GtkWidget *window, gpointer data)
{
	JavaView *view = data;
	java_mark_source(view, 0);
	java_view = NULL;
	g_signal_handlers_disconnect_by_data(geany_object, view);
	insight_playground_run_close(view->run);
	g_free(view);
}

/* EN: Execute the native Java window action for widget in the view from data.
 * RU: Выполняет команду widget в окне Java из data. */
static void java_clicked(GtkWidget *widget, gpointer data)
{
	JavaView *view = data;
	if (widget == view->source)
	{
		GeanyDocument *doc = java_source(view);
		if (DOC_VALID(doc) && view->line)
		{
			navqueue_goto_position(document_get_current(), doc,
				sci_get_position_from_line(doc->editor->sci, view->line - 1));
			document_grab_focus(doc);
		}
		return;
	}
	if (!view->run || view->stopping)
		return;
	if (widget == view->stop)
	{
		view->stopping = TRUE;
		java_mark_source(view, 0);
		insight_playground_run_stop(view->run);
	}
	else if (widget == view->eof)
		insight_playground_run_end_input(view->run);
	else if (widget == view->send || widget == GTK_WIDGET(view->input))
	{
		if (insight_playground_run_send(view->run, gtk_entry_get_text(view->input)))
			gtk_entry_set_text(view->input, "");
	}
	else if (view->paused)
	{
		GError *error = NULL;
		const gchar *command = g_object_get_data(G_OBJECT(widget), "insight-java-step");
		if (command && insight_java_resume(view->run, command, &error))
		{
			view->paused = FALSE;
			view->line = 0;
			java_mark_source(view, 0);
			java_debug_data(0, "stack", "", view);
			java_debug_data(0, "locals", "", view);
			insight_i18n_key(G_OBJECT(view->status), "label", "Java running…");
		}
		java_error(view, error ? error->message : NULL);
		g_clear_error(&error);
	}
	java_controls(view);
}

#include "insight-java-window.inc"

/* EN: Serialize one-based Java breakpoint lines for sci. Return an owned string.
 * RU: Собирает строки точек Java в sci с нумерацией от единицы. Возвращает выделенную строку. */
static gchar *java_breakpoint_lines(ScintillaObject *sci)
{
	GString *lines = g_string_new(NULL);
	gint line = 0;
	while ((line = SSM(sci, SCI_MARKERNEXT, line, JAVA_BREAKPOINT_MASK)) >= 0)
	{
		g_string_append_printf(lines, "%d\n", line + 1);
		line++;
	}
	return g_string_free(lines, FALSE);
}

/* EN: Change the breakpoint at doc's caret, or remove all if clear is true.
 * RU: Переключает точку останова под курсором doc или удаляет все при clear. */
static void java_change_breakpoint(GeanyDocument *doc, gboolean clear)
{
	ScintillaObject *sci = doc->editor->sci;
	gint line = sci_get_line_from_position(sci, sci_get_current_position(sci));
	if (clear)
		SSM(sci, SCI_MARKERDELETEALL, JAVA_BREAKPOINT_MARKER, 0);
	else if (SSM(sci, SCI_MARKERGET, line, 0) & JAVA_BREAKPOINT_MASK)
		SSM(sci, SCI_MARKERDELETE, line, JAVA_BREAKPOINT_MARKER);
	else
	{
		SSM(sci, SCI_MARKERDEFINE, JAVA_BREAKPOINT_MARKER, SC_MARK_CIRCLE);
		SSM(sci, SCI_MARKERSETFORE, JAVA_BREAKPOINT_MARKER, 0x2020df);
		SSM(sci, SCI_MARKERSETBACK, JAVA_BREAKPOINT_MARKER, 0x2020df);
		SSM(sci, SCI_MARKERADD, line, JAVA_BREAKPOINT_MARKER);
	}
	if (java_view && java_view->run && java_view->action == JAVA_DEBUG && java_source(java_view) == doc)
	{
		gchar *breakpoints = java_breakpoint_lines(sci);
		GError *error = NULL;
		insight_script_breakpoints(java_view->run, breakpoints, &error);
		java_error(java_view, error ? error->message : NULL);
		g_clear_error(&error);
		g_free(breakpoints);
	}
}

/* EN: Launch action on doc's current Java buffer and bind outputs to the native view.
 * RU: Запускает action для текущего буфера Java doc и привязывает вывод к штатному окну. */
static void java_launch(GeanyDocument *doc, JavaAction action)
{
	ScintillaObject *sci = doc->editor->sci;
	gint length = sci_get_length(sci);
	if (length > 4 * 1024 * 1024)
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("Java source exceeds 4 MiB"));
		return;
	}
	gchar *source = sci_get_contents(sci, length + 1);
	if (!g_utf8_validate(source, length, NULL))
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("Java tools require UTF-8 source without NUL bytes"));
		g_free(source);
		return;
	}
	insight_java_finalize();
	JavaView *view = java_view = java_window(action);
	view->document = doc->id;
	view->lines = sci_get_line_count(sci);
	gchar *directory = doc->real_path ? g_path_get_dirname(doc->real_path) : NULL;
	gchar *tools = g_build_filename(app->datadir, "insight", "tools", NULL);
	gchar *breakpoints = action == JAVA_DEBUG ? java_breakpoint_lines(sci) : NULL;
	InsightPlaygroundOptions options = {
		.language = INSIGHT_SCRIPT_JAVA,
		.filename = doc->real_path,
		.directory = directory,
		.tools_directory = tools,
		.location = java_diagnostic,
		.paused = action == JAVA_DEBUG ? java_paused : NULL,
		.input_changed = java_input_changed,
		.java_mode = action == JAVA_DEBUG ? "debug" : action == JAVA_CHECK ? "check" : "run",
		.breakpoints = breakpoints,
	};
	GError *error = NULL;
	view->run = insight_playground_run_start(source, length, &options, java_output,
		action == JAVA_DEBUG ? java_debug_data : NULL, java_finished, view, &error);
	insight_i18n_key(G_OBJECT(view->status), "label", view->run ? "Java running…" : "Could not start Java");
	java_error(view, error ? insight_tr(error->message) : NULL);
	g_clear_error(&error);
	g_free(breakpoints);
	g_free(tools);
	g_free(directory);
	g_free(source);
	java_controls(view);
}

/* EN: Apply the action from data to the active Java buffer. item is unused.
 * RU: Выполняет действие из data для активного буфера Java. item не используется. */
static void java_menu_action(G_GNUC_UNUSED GtkWidget *item, gpointer data)
{
	GeanyDocument *doc = document_get_current();
	if (!DOC_VALID(doc) || doc->file_type->id != GEANY_FILETYPES_JAVA)
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("Open a Java source file in the editor"));
		return;
	}
	JavaAction action = GPOINTER_TO_INT(data);
	if (action == JAVA_BREAKPOINT || action == JAVA_CLEAR)
		java_change_breakpoint(doc, action == JAVA_CLEAR);
	else if (java_view && java_view->run)
		gtk_window_present(GTK_WINDOW(java_view->window));
	else
		java_launch(doc, action);
}

/* EN: Install the Java execution and debugging commands in menu.
 * RU: Добавляет команды запуска и отладки Java в menu. */
void insight_java_menu(GtkWidget *menu)
{
	static const gchar *const labels[] = {
		"Run Current Java Buffer", "Check Java Compilation", "Debug Current Java Buffer…",
		"Toggle Breakpoint at Cursor", "Clear Java Breakpoints"
	};
	static const gchar *const names[] = {"run", "check", "debug", "breakpoint", "clear-breakpoints"};
	for (guint i = 0; i < G_N_ELEMENTS(labels); i++)
	{
		GtkWidget *item = gtk_menu_item_new();
		gchar *name = g_strconcat("insight-tools-java-", names[i], NULL);
		gtk_widget_set_name(item, name);
		g_free(name);
		insight_i18n_key(G_OBJECT(item), "label", labels[i]);
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
		g_signal_connect(item, "activate", G_CALLBACK(java_menu_action), GUINT_TO_POINTER(i));
		gtk_widget_show(item);
	}
}

/* EN: Close the Java window and stop its session at shutdown.
 * RU: Закрывает окно Java и останавливает сеанс при завершении редактора. */
void insight_java_finalize(void)
{
	if (java_view)
		gtk_widget_destroy(java_view->window);
}
