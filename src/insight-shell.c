/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Runs, checks and debugs Bash and ash buffers in an editor window.
 * RU: Запускает, проверяет и отлаживает буферы Bash и ash в окне редактора. */

#include "geany.h"
#include "document.h"
#include "editor.h"
#include "filetypes.h"
#include "geanyobject.h"
#include "insight-i18n.h"
#include "insight-shell.h"
#include "navqueue.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "../insight/desktop/playground_run.h"

#include <errno.h>
#include <glib/gstdio.h>
#include <string.h>
#include <sys/stat.h>

#define SHELL_SOURCE_LIMIT (4 * 1024 * 1024)

typedef enum
{
	SHELL_RUN,
	SHELL_CHECK,
	SHELL_STEP,
	SHELL_BREAKPOINT,
	SHELL_NEXT_BREAKPOINT,
	SHELL_CLEAR_BREAKPOINTS,
	SHELL_SETTINGS
} ShellAction;

typedef struct
{
	guint start;
	guint end;
} ShellRange;

typedef struct
{
	GtkWidget *window;
	GtkLabel *status;
	GtkTextView *output;
	GtkEntry *stdin_entry;
	GtkWidget *send;
	GtkWidget *eof;
	GtkWidget *step;
	GtkWidget *resume;
	GtkWidget *until;
	GtkWidget *stop;
	GtkWidget *restart;
	GtkWidget *source;
	GtkEntry *variable_name;
	GtkWidget *inspect;
	GtkTextBuffer *variable_value;
	InsightPlaygroundRun *run;
	GArray *ranges;
	guint owner;
	guint document;
	guint line;
	guint lines;
	gboolean paused;
	gboolean stopping;
	gboolean inspect_pending;
	gboolean ash;
	ShellAction action;
} ShellView;

static ShellView *shell_view;
static void shell_launch(GeanyDocument *doc, gboolean ash, ShellAction action, ShellView *reuse);

/* EN: Update view's native controls for the run, pause and input state.
 * RU: Обновляет команды view по состоянию запуска, паузы и ввода. */
static void update_shell_controls(ShellView *view)
{
	gboolean active = view->run && !view->stopping;
	gboolean input = active && view->action != SHELL_CHECK;
	gboolean ready = active && view->paused && !view->inspect_pending;
	gtk_widget_set_sensitive(view->stop, active);
	gtk_widget_set_sensitive(view->restart, view->owner && !view->stopping);
	gtk_widget_set_sensitive(view->step, ready);
	gtk_widget_set_sensitive(view->resume, ready);
	gtk_widget_set_sensitive(view->until, ready && view->document);
	gtk_widget_set_sensitive(view->inspect, ready);
	gtk_widget_set_sensitive(GTK_WIDGET(view->variable_name), ready);
	gtk_widget_set_sensitive(view->source, view->document && view->line);
	gtk_widget_set_sensitive(GTK_WIDGET(view->stdin_entry), input && insight_playground_run_has_input(view->run));
	gtk_widget_set_sensitive(view->send, input && insight_playground_run_can_input(view->run));
	gtk_widget_set_sensitive(view->eof, input && insight_playground_run_can_input(view->run));
}

/* EN: Set the localized status key for view.
 * RU: Показывает локализованное состояние key для view. */
static void shell_status(ShellView *view, const gchar *key)
{
	insight_i18n_key(G_OBJECT(view->status), "label", key);
}

/* EN: Append valid UTF-8 text to the shell window in data and follow new output.
 * RU: Добавляет text в UTF-8 в окно оболочки из data и показывает свежий вывод. */
static void shell_output(const gchar *text, gpointer data)
{
	ShellView *view = data;
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view->output);
	GtkTextIter end;
	gtk_text_buffer_get_end_iter(buffer, &end);
	gtk_text_buffer_insert(buffer, &end, text, -1);
	gtk_text_view_scroll_to_iter(view->output, &end, 0.0, FALSE, 0, 0);
}

/* EN: Display error in view's output if present.
 * RU: Показывает error в выводе view при наличии. */
static void shell_error(ShellView *view, const gchar *error)
{
	if (error)
	{
		gchar *text = g_utf8_make_valid(error, -1);
		shell_output(text, view);
		shell_output("\n", view);
		g_free(text);
	}
}

#include "insight-shell-state.inc"
#include "insight-shell-breakpoints.inc"
#include "insight-shell-breakpoint-state.inc"
#include "insight-shell-inspect.inc"
#include "insight-shell-settings.inc"
#include "insight-shell-editor.inc"
#include "insight-shell-source.inc"

/* EN: Report a wait before line in shell window data and highlight the original source.
 * RU: Показывает паузу перед line в окне из data и подсвечивает исходник. */
static void shell_paused(guint line, gpointer data)
{
	ShellView *view = data;
	if (view->stopping || line > view->lines)
		return;
	view->line = line;
	view->paused = TRUE;
	shell_source_marker(view, SHELL_PAUSED_MARKER, line);
	gchar *number = g_strdup_printf("%u", line);
	insight_i18n_text(G_OBJECT(view->status), "label", "Paused before line {value}", number);
	g_free(number);
	update_shell_controls(view);
}

/* EN: Clear the pause marker, then report result, status and any error in the view from data.
 * RU: Снимает метку паузы и показывает result, status и возможную error в окне из data. */
static void shell_finished(InsightPlaygroundRunResult result, gint status, const gchar *error, gpointer data)
{
	ShellView *view = data;
	shell_source_marker(view, SHELL_PAUSED_MARKER, 0);
	view->run = NULL;
	view->paused = FALSE;
	view->stopping = FALSE;
	if (view->inspect_pending)
		shell_variable_text(view, insight_tr("Could not read shell variable"));
	view->inspect_pending = FALSE;
	if (result == INSIGHT_PLAYGROUND_EXITED && status)
	{
		gchar *number = g_strdup_printf("%d", status);
		insight_i18n_text(G_OBJECT(view->status), "label", "Script exited with status {value}", number);
		g_free(number);
	}
	else if (result == INSIGHT_PLAYGROUND_EXITED)
		shell_status(view, view->action == SHELL_CHECK ? "Shell syntax check passed" : "Shell script finished");
	else if (result == INSIGHT_PLAYGROUND_STOPPED)
		shell_status(view, "Shell script stopped");
	else if (result == INSIGHT_PLAYGROUND_OUTPUT_LIMIT)
		shell_status(view, "Shell script reached the output limit");
	else
		shell_status(view, "Shell script interrupted");
	shell_error(view, error);
	update_shell_controls(view);
}

/* EN: Refresh the input controls in data after input changes, reporting any error.
 * RU: Обновляет ввод окна из data и сообщает error при наличии. */
static void shell_input_changed(const gchar *error, gpointer data)
{
	shell_error(data, error);
	update_shell_controls(data);
}

/* EN: Dispatch widget's source, input or debugger action to the shell window in data.
 * RU: Выполняет команду widget для исходника, ввода или отладки в окне из data. */
static void shell_control(GtkWidget *widget, gpointer data)
{
	ShellView *view = data;
	if (widget == view->source)
	{
		GeanyDocument *doc = shell_source_document(view);
		if (DOC_VALID(doc) && view->line)
		{
			gint position = sci_get_position_from_line(doc->editor->sci, view->line - 1);
			navqueue_goto_position(document_get_current(), doc, position);
			document_grab_focus(doc);
		}
		return;
	}
	if (widget == view->restart)
	{
		GeanyDocument *doc = view->owner ? document_find_by_id(view->owner) : NULL;
		if (DOC_VALID(doc) && !view->stopping)
			shell_launch(doc, view->ash, view->action, view);
		return;
	}
	if (!view->run || view->stopping)
		return;
	if (widget == view->stop)
	{
		view->stopping = TRUE;
		shell_source_marker(view, SHELL_PAUSED_MARKER, 0);
		insight_playground_run_stop(view->run);
		shell_status(view, "Stopping shell script…");
	}
	else if (widget == view->send || widget == GTK_WIDGET(view->stdin_entry))
	{
		if (insight_playground_run_send(view->run, gtk_entry_get_text(view->stdin_entry)))
			gtk_entry_set_text(view->stdin_entry, "");
	}
	else if (widget == view->eof)
		insight_playground_run_end_input(view->run);
	else if (view->paused && !view->inspect_pending)
	{
		if (widget == view->inspect || widget == GTK_WIDGET(view->variable_name))
		{
			shell_request_variable(view);
			update_shell_controls(view);
			return;
		}
		guint target = 0;
		if (widget == view->until)
		{
			target = shell_cursor_target(view);
			if (!target)
			{
				shell_status(view, "Place the source cursor on a later shell statement");
				return;
			}
		}
		GError *error = NULL;
		if (insight_script_resume(view->run, view->line, widget == view->resume, target, &error))
		{
			view->paused = FALSE;
			shell_source_marker(view, SHELL_PAUSED_MARKER, 0);
			shell_variable_text(view, "");
			shell_status(view, "Shell script running…");
		}
		if (error)
			shell_error(view, error->message);
		g_clear_error(&error);
	}
	update_shell_controls(view);
}

/* EN: Clear markers and source navigation in the view from data after changes to doc. object is unused.
 * RU: Снимает метки и отключает переход к строкам окна из data после изменения doc. object не используется. */
static void shell_source_changed(GObject *object, GeanyDocument *doc, gpointer data)
{
	(void)object;
	ShellView *view = data;
	if (doc->id == view->document)
	{
		shell_clear_source(view);
		view->document = 0;
		update_shell_controls(view);
	}
}

/* EN: Detach doc from the view in data on close. object is the signal sender.
 * RU: Отвязывает закрываемый doc от окна из data. object — источник сигнала. */
static void shell_source_closed(GObject *object, GeanyDocument *doc, gpointer data)
{
	ShellView *view = data;
	if (doc->id == view->owner)
	{
		view->owner = 0;
		shell_source_changed(object, doc, data);
		update_shell_controls(view);
	}
}

/* EN: Observe text changes in editor. notice and data identify the change and shell view.
 * RU: Отслеживает изменения editor. notice и data определяют изменение и окно. */
static gboolean shell_editor_notice(GObject *object, GeanyEditor *editor, SCNotification *notice, gpointer data)
{
	if (notice->nmhdr.code == SCN_MODIFIED &&
		(notice->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)))
		shell_source_changed(object, editor->document, data);
	return FALSE;
}

/* EN: Clear the source markers and end the session from data on destruction. window is unused.
 * RU: Снимает метки исходника и завершает сеанс из data при закрытии. window не используется. */
static void shell_destroyed(GtkWidget *window, gpointer data)
{
	(void)window;
	ShellView *view = data;
	shell_clear_source(view);
	shell_view = NULL;
	g_signal_handlers_disconnect_by_data(geany_object, view);
	insight_playground_run_close(view->run);
	g_array_unref(view->ranges);
	g_free(view);
}

#include "insight-shell-window.inc"

/* EN: Run a fresh snapshot of doc using ash (or Bash) and action. reuse may be an existing view.
 * RU: Запускает свежий снимок doc через ash (или Bash) в режиме action. reuse может быть прежним окном. */
static void shell_launch(GeanyDocument *doc, gboolean ash, ShellAction action, ShellView *reuse)
{
	ScintillaObject *sci = doc->editor->sci;
	gint length = sci_get_length(sci);
	if (length > SHELL_SOURCE_LIMIT)
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("Shell script exceeds 4 MiB"));
		return;
	}
	gchar *source = sci_get_contents(sci, length + 1);
	if (!g_utf8_validate(source, length, NULL))
	{
		g_free(source);
		ui_set_statusbar(FALSE, "%s", insight_tr("Shell tools require UTF-8 source without NUL bytes"));
		return;
	}

	ShellView *view = reuse;
	if (view)
	{
		shell_clear_source(view);
		insight_playground_run_close(view->run);
		view->run = NULL;
		view->paused = view->stopping = view->inspect_pending = FALSE;
		view->line = 0;
		g_array_set_size(view->ranges, 0);
		gtk_text_buffer_set_text(gtk_text_view_get_buffer(view->output), "", 0);
		gtk_entry_set_text(view->stdin_entry, "");
		shell_variable_text(view, "");
	}
	else
	{
		if (shell_view)
			gtk_widget_destroy(shell_view->window);
		view = shell_view = shell_window(ash, action);
	}
	view->owner = doc->id;
	view->document = doc->id;
	view->lines = sci_get_line_count(sci);
	gchar *tools = g_build_filename(app->datadir, "insight", "tools", NULL);
	ShellSettings *settings = action == SHELL_CHECK ? NULL : shell_settings_get(doc);
	gchar *directory = shell_working_directory(doc, settings ? settings->directory : NULL);
	gchar *breakpoints = action == SHELL_STEP ? shell_breakpoints(sci) : NULL;
	InsightPlaygroundOptions options = {
		.language = ash ? INSIGHT_SCRIPT_ASH : INSIGHT_SCRIPT_BASH,
		.directory = directory,
		.tools_directory = tools,
		.shell_check = action == SHELL_CHECK,
		.shell_paused = action == SHELL_STEP ? shell_paused : NULL,
		.shell_range = action == SHELL_STEP ? shell_range : NULL,
		.shell_variable = action == SHELL_STEP ? shell_variable : NULL,
		.shell_breakpoints = breakpoints,
		.shell_arguments = settings ? (const gchar *const *)settings->arguments : NULL,
		.location = action == SHELL_RUN ? NULL : shell_diagnostic,
		.input_changed = shell_input_changed,
	};
	GError *error = NULL;
	view->run = insight_playground_run_start(source, length, &options, shell_output, NULL, shell_finished, view, &error);
	shell_status(view, view->run ? "Shell script running…" : "Could not start the shell");
	if (error)
		shell_error(view, insight_tr(error->message));
	g_clear_error(&error);
	g_free(breakpoints);
	g_free(directory);
	g_free(tools);
	g_free(source);
	update_shell_controls(view);
}

/* EN: Dispatch the shell action from item on the active document. data identifies ash.
 * RU: Выполняет действие оболочки из item для открытого документа. data указывает на ash. */
static void shell_menu_activate(GtkWidget *item, gpointer data)
{
	gboolean ash = GPOINTER_TO_INT(data);
	ShellAction action = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "insight-shell-action"));
	GeanyDocument *doc = document_get_current();
	if (!shell_document(doc))
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("Open a shell script in the editor"));
		return;
	}
	shell_attach_breakpoints(doc, FALSE);
	if (action == SHELL_BREAKPOINT)
	{
		ScintillaObject *sci = doc->editor->sci;
		shell_change_breakpoints(doc, sci_get_line_from_position(sci, sci_get_current_position(sci)));
	}
	else if (action == SHELL_CLEAR_BREAKPOINTS)
		shell_change_breakpoints(doc, -1);
	else if (action == SHELL_NEXT_BREAKPOINT)
		shell_next_breakpoint(doc);
	else if (action == SHELL_SETTINGS)
		shell_configure(doc);
	else if (shell_view && shell_view->run)
		gtk_window_present(GTK_WINDOW(shell_view->window));
	else
		shell_launch(doc, ash, action, NULL);
}

/* EN: Add native shell actions to menu for ash (or Bash), connecting shared editor handlers.
 * RU: Добавляет команды оболочки ash (или Bash) в menu и подключает общие обработчики редактора. */
void insight_shell_menu(GtkWidget *menu, gboolean ash)
{
	static const gchar *const labels[] = {
		"Run Current Buffer", "Check Current Buffer Syntax", "Step Through Current Script…",
		"Toggle Breakpoint at Cursor", "Go to Next Shell Breakpoint", "Clear Shell Breakpoints", "Shell Run Settings…"
	};
	static const gchar *const names[] = {
		"run", "check", "step", "breakpoint", "next-breakpoint", "clear-breakpoints", "settings"
	};
	shell_connect_editor();
	for (guint i = 0; i < G_N_ELEMENTS(labels); i++)
	{
		GtkWidget *item = gtk_menu_item_new();
		gchar *name = g_strdup_printf("insight-tools-%s-%s", ash ? "ash" : "bash", names[i]);
		gtk_widget_set_name(item, name);
		g_free(name);
		insight_i18n_key(G_OBJECT(item), "label", labels[i]);
		g_object_set_data(G_OBJECT(item), "insight-shell-action", GUINT_TO_POINTER(i));
		g_signal_connect(item, "activate", G_CALLBACK(shell_menu_activate), GINT_TO_POINTER(ash));
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
		gtk_widget_show(item);
	}
}

/* EN: Close the active shell window and disconnect editor handlers at shutdown.
 * RU: Закрывает окно оболочки и отключает обработчики редактора при завершении работы. */
void insight_shell_finalize(void)
{
	if (shell_view)
		gtk_widget_destroy(shell_view->window);
	if (shell_hooks_connected)
	{
		g_signal_handlers_disconnect_by_data(geany_object, &shell_hooks_connected);
		shell_hooks_connected = FALSE;
	}
}
