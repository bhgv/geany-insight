/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Inspects one named variable in a paused Bash or ash process.
 * RU: Просматривает одну переменную по имени в остановленном процессе Bash или ash. */

/* EN: Return whether name is a POSIX identifier available to the inspector.
 * RU: Проверяет, что name — допустимое имя POSIX, доступное для просмотра. */
static gboolean shell_variable_name(const gchar *name)
{
	if ((!g_ascii_isalpha(*name) && *name != '_') || g_str_has_prefix(name, "__geany_shell_"))
		return FALSE;
	for (const gchar *ch = name + 1; *ch; ch++)
		if (!g_ascii_isalnum(*ch) && *ch != '_')
			return FALSE;
	return TRUE;
}

/* EN: Show text in view's variable pane.
 * RU: Показывает text в области переменной окна view. */
static void shell_variable_text(ShellView *view, const gchar *text)
{
	gtk_text_buffer_set_text(view->variable_value, text, -1);
}

/* EN: Request the named variable in paused view. Show validation and send errors.
 * RU: Запрашивает переменную по имени на паузе view. Показывает ошибки проверки и отправки. */
static void shell_request_variable(ShellView *view)
{
	const gchar *name = gtk_entry_get_text(view->variable_name);
	if (!shell_variable_name(name))
	{
		shell_variable_text(view, insight_tr("Enter a shell variable name"));
		return;
	}
	GError *error = NULL;
	view->inspect_pending = insight_script_inspect(view->run, view->line, name, &error);
	shell_variable_text(view, insight_tr(view->inspect_pending ? "Reading shell variable…" : "Could not read shell variable"));
	if (error)
		shell_error(view, error->message);
	g_clear_error(&error);
}

/* EN: Display value in the view from data. Indicate unset variables, truncated values and failed reads.
 * RU: Показывает value в окне из data. Отмечает отсутствие переменной, сокращение и сбой чтения. */
static void shell_variable(const gchar *value, gboolean truncated, gboolean failed, gpointer data)
{
	ShellView *view = data;
	if (!view->inspect_pending || view->stopping)
		return;
	view->inspect_pending = FALSE;
	if (failed || !value || !*value)
		shell_variable_text(view, insight_tr(failed ? "Could not read shell variable" :
			value ? "Variable is empty" : "Variable is unset"));
	else if (truncated)
	{
		gchar *text = g_strconcat(value, "\n", insight_tr("Variable value truncated"), NULL);
		shell_variable_text(view, text);
		g_free(text);
	}
	else
		shell_variable_text(view, value);
	update_shell_controls(view);
}
