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

typedef enum
{
	SHELL_RUN,
	SHELL_CHECK,
	SHELL_STEP,
	SHELL_BREAKPOINT,
	SHELL_CLEAR_BREAKPOINTS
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
	GtkWidget *source;
	GtkEntry *variable_name;
	GtkWidget *inspect;
	GtkTextBuffer *variable_value;
	InsightPlaygroundRun *run;
	GArray *ranges;
	guint document;
	guint line;
	guint lines;
	gboolean paused;
	gboolean stopping;
	gboolean inspect_pending;
	ShellAction action;
} ShellView;

static ShellView *shell_view;

/* EN: Update view's native controls for the run, pause and input state.
 * RU: Обновляет команды view по состоянию запуска, паузы и ввода. */
static void update_shell_controls(ShellView *view)
{
	gboolean active = view->run && !view->stopping;
	gboolean input = active && view->action != SHELL_CHECK;
	gboolean ready = active && view->paused && !view->inspect_pending;
	gtk_widget_set_sensitive(view->stop, active);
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

#include "insight-shell-breakpoints.inc"
#include "insight-shell-inspect.inc"

/* EN: Report a wait before line in shell window data.
 * RU: Сообщает об остановке перед строкой line в окне из data. */
static void shell_paused(guint line, gpointer data)
{
	ShellView *view = data;
	if (view->stopping || line > view->lines)
		return;
	view->line = line;
	view->paused = TRUE;
	gchar *number = g_strdup_printf("%u", line);
	insight_i18n_text(G_OBJECT(view->status), "label", "Paused before line {value}", number);
	g_free(number);
	update_shell_controls(view);
}

/* EN: Report result and status for the shell window in data. Display error if present.
 * RU: Показывает result и status в окне из data и сообщение error при наличии. */
static void shell_finished(InsightPlaygroundRunResult result, gint status, const gchar *error, gpointer data)
{
	ShellView *view = data;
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
		GeanyDocument *doc = view->document ? document_find_by_id(view->document) : NULL;
		if (DOC_VALID(doc) && view->line)
		{
			gint position = sci_get_position_from_line(doc->editor->sci, view->line - 1);
			navqueue_goto_position(document_get_current(), doc, position);
			document_grab_focus(doc);
		}
		return;
	}
	if (!view->run || view->stopping)
		return;
	if (widget == view->stop)
	{
		view->stopping = TRUE;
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
			shell_variable_text(view, "");
			shell_status(view, "Shell script running…");
		}
		if (error)
			shell_error(view, error->message);
		g_clear_error(&error);
	}
	update_shell_controls(view);
}

/* EN: Disable source navigation for view after doc's buffer is replaced or closed.
 * RU: Отключает переход к строкам view после замены или закрытия буфера doc. */
static void shell_source_changed(GObject *object, GeanyDocument *doc, gpointer data)
{
	(void)object;
	ShellView *view = data;
	if (doc->id == view->document)
	{
		view->document = 0;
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

/* EN: Detach the session in data on window destruction. window is unused.
 * RU: Завершает сеанс из data при закрытии окна. window не используется. */
static void shell_destroyed(GtkWidget *window, gpointer data)
{
	(void)window;
	ShellView *view = data;
	shell_view = NULL;
	g_signal_handlers_disconnect_by_data(geany_object, view);
	insight_playground_run_close(view->run);
	g_array_unref(view->ranges);
	g_free(view);
}

/* EN: Add a button named name with translated label in box for view.
 * RU: Добавляет в box кнопку view с именем name и переводимой подписью label. */
static GtkWidget *shell_button(ShellView *view, GtkWidget *box, const gchar *name, const gchar *label)
{
	GtkWidget *button = gtk_button_new();
	gtk_widget_set_name(button, name);
	insight_i18n_key(G_OBJECT(button), "label", label);
	gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
	g_signal_connect(button, "clicked", G_CALLBACK(shell_control), view);
	return button;
}

/* EN: Create the window and controls for ash (or Bash) and the requested action.
 * RU: Создаёт окно и команды для ash (или Bash) согласно action. */
static ShellView *shell_window(gboolean ash, ShellAction action)
{
	ShellView *view = g_new0(ShellView, 1);
	view->action = action;
	view->ranges = g_array_new(FALSE, FALSE, sizeof(ShellRange));
	view->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(view->window, "insight-shell-window");
	gtk_window_set_transient_for(GTK_WINDOW(view->window), GTK_WINDOW(main_widgets.window));
	gtk_window_set_destroy_with_parent(GTK_WINDOW(view->window), TRUE);
	gtk_window_set_default_size(GTK_WINDOW(view->window), 690, 380);
	insight_i18n_key(G_OBJECT(view->window), "title", ash ? "ash Script" : "Bash Script");
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	gtk_container_add(GTK_CONTAINER(view->window), box);
	GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(box), actions, FALSE, FALSE, 0);
	view->step = shell_button(view, actions, "insight-shell-step", "Step");
	view->resume = shell_button(view, actions, "insight-shell-continue", "Continue");
	view->until = shell_button(view, actions, "insight-shell-until", "Run to Cursor");
	view->stop = shell_button(view, actions, "insight-shell-stop", "Stop");
	view->source = shell_button(view, actions, "insight-shell-source", "Go to Source");
	view->status = GTK_LABEL(gtk_label_new(NULL));
	gtk_widget_set_name(GTK_WIDGET(view->status), "insight-shell-status");
	gtk_label_set_xalign(view->status, 0);
	gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(view->status), FALSE, FALSE, 0);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	view->output = GTK_TEXT_VIEW(gtk_text_view_new());
	gtk_widget_set_name(GTK_WIDGET(view->output), "insight-shell-output");
	gtk_text_view_set_editable(view->output, FALSE);
	gtk_text_view_set_monospace(view->output, TRUE);
	gtk_container_add(GTK_CONTAINER(scroll), GTK_WIDGET(view->output));
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GtkWidget *variables = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_box_pack_start(GTK_BOX(box), variables, FALSE, FALSE, 0);
	GtkWidget *variable_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(variables), variable_actions, FALSE, FALSE, 0);
	view->variable_name = GTK_ENTRY(gtk_entry_new());
	gtk_entry_set_max_length(view->variable_name, 128);
	gtk_widget_set_name(GTK_WIDGET(view->variable_name), "insight-shell-variable-name");
	insight_i18n_key(G_OBJECT(view->variable_name), "placeholder-text", "Variable name");
	gtk_box_pack_start(GTK_BOX(variable_actions), GTK_WIDGET(view->variable_name), TRUE, TRUE, 0);
	g_signal_connect(view->variable_name, "activate", G_CALLBACK(shell_control), view);
	view->inspect = shell_button(view, variable_actions, "insight-shell-inspect", "Inspect Variable");
	GtkWidget *variable_scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(variable_scroll), 58);
	GtkWidget *variable_value = gtk_text_view_new();
	gtk_widget_set_name(variable_value, "insight-shell-variable-value");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(variable_value), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(variable_value), TRUE);
	view->variable_value = gtk_text_view_get_buffer(GTK_TEXT_VIEW(variable_value));
	gtk_container_add(GTK_CONTAINER(variable_scroll), variable_value);
	gtk_box_pack_start(GTK_BOX(variables), variable_scroll, FALSE, FALSE, 0);
	GtkWidget *input = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(box), input, FALSE, FALSE, 0);
	view->stdin_entry = GTK_ENTRY(gtk_entry_new());
	gtk_widget_set_name(GTK_WIDGET(view->stdin_entry), "insight-shell-input");
	gtk_entry_set_max_length(view->stdin_entry, 4095);
	insight_i18n_key(G_OBJECT(view->stdin_entry), "placeholder-text", "Script input");
	gtk_box_pack_start(GTK_BOX(input), GTK_WIDGET(view->stdin_entry), TRUE, TRUE, 0);
	g_signal_connect(view->stdin_entry, "activate", G_CALLBACK(shell_control), view);
	view->send = shell_button(view, input, "insight-shell-send", "Send");
	view->eof = shell_button(view, input, "insight-shell-eof", "Send EOF");
	g_signal_connect(view->window, "destroy", G_CALLBACK(shell_destroyed), view);
	g_signal_connect(geany_object, "editor-notify", G_CALLBACK(shell_editor_notice), view);
	g_signal_connect(geany_object, "document-close", G_CALLBACK(shell_source_changed), view);
	g_signal_connect(geany_object, "document-reload", G_CALLBACK(shell_source_changed), view);
	gtk_widget_show_all(view->window);
	if (action != SHELL_STEP)
	{
		gtk_widget_hide(view->step);
		gtk_widget_hide(view->resume);
		gtk_widget_hide(view->until);
		gtk_widget_hide(view->source);
		gtk_widget_hide(variables);
	}
	if (action == SHELL_CHECK)
		gtk_widget_hide(input);
	return view;
}

/* EN: Open or run the shell action attached to item. data identifies ash.
 * RU: Выполняет команду оболочки из item. data указывает на ash. */
static void shell_menu_activate(GtkWidget *item, gpointer data)
{
	gboolean ash = GPOINTER_TO_INT(data);
	ShellAction action = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "insight-shell-action"));
	GeanyDocument *doc = document_get_current();
	if (!DOC_VALID(doc) || (doc->file_type != filetypes_lookup_by_name("Bash") &&
		doc->file_type != filetypes_lookup_by_name("Ash") && doc->file_type->id != GEANY_FILETYPES_SH))
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("Open a shell script in the editor"));
		return;
	}
	if (action == SHELL_BREAKPOINT || action == SHELL_CLEAR_BREAKPOINTS)
	{
		shell_change_breakpoints(doc, action == SHELL_CLEAR_BREAKPOINTS);
		return;
	}
	if (shell_view && shell_view->run)
	{
		gtk_window_present(GTK_WINDOW(shell_view->window));
		return;
	}
	ScintillaObject *sci = doc->editor->sci;
	gint length = sci_get_length(sci);
	if (length > 4 * 1024 * 1024)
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

	insight_shell_finalize();
	ShellView *view = shell_view = shell_window(ash, action);
	view->document = doc->id;
	view->lines = sci_get_line_count(sci);
	gchar *tools = g_build_filename(app->datadir, "insight", "tools", NULL);
	gchar *directory = doc->real_path ? g_path_get_dirname(doc->real_path) : NULL;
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

/* EN: Add native shell actions to menu for ash (or Bash).
 * RU: Добавляет команды оболочки ash (или Bash) в menu. */
void insight_shell_menu(GtkWidget *menu, gboolean ash)
{
	static const gchar *const labels[] = {
		"Run Current Buffer", "Check Current Buffer Syntax", "Step Through Current Script…",
		"Toggle Breakpoint at Cursor", "Clear Shell Breakpoints"
	};
	static const gchar *const names[] = {"run", "check", "step", "breakpoint", "clear-breakpoints"};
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

/* EN: Close the shell window and stop an active script on editor shutdown.
 * RU: Закрывает окно оболочки и останавливает скрипт при завершении редактора. */
void insight_shell_finalize(void)
{
	if (shell_view)
		gtk_widget_destroy(shell_view->window);
}
