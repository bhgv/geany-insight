/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Queues one bounded asynchronous stdin action per live script process.
 * RU: Ставит одно ограниченное асинхронное действие stdin в очередь процесса скрипта. */

#define PLAYGROUND_INPUT_LIMIT (16u * 1024u)

/* EN: Report input availability for run, with an optional error unless cancelled.
 * RU: Сообщает доступность ввода run и необязательную ошибку error вне отмены. */
static void input_notify(InsightPlaygroundRun *run, const GError *error)
{
	if (run->input_changed)
		run->input_changed(error ? error->message : NULL, run->data);
}

/* EN: Disable and cancel stdin for run when it stops or the child exits.
 * RU: Отключает stdin run и отменяет операции при остановке или выходе процесса. */
static void cancel_input(InsightPlaygroundRun *run)
{
	if (!run->cancel_input || g_cancellable_is_cancelled(run->cancel_input))
		return;
	run->input_closed = TRUE;
	g_cancellable_cancel(run->cancel_input);
	input_notify(run, NULL);
}

/* EN: Report whether the stdin channel for run is still open.
 * RU: Проверяет, открыт ли канал stdin у run. */
gboolean insight_playground_run_has_input(const InsightPlaygroundRun *run)
{
	return run && run->cancel_input && run->waiting && !run->input_closed;
}

/* EN: Report whether run currently accepts a line or an EOF request.
 * RU: Проверяет, принимает ли run строку или запрос EOF. */
gboolean insight_playground_run_can_input(const InsightPlaygroundRun *run)
{
	return insight_playground_run_has_input(run) && !run->input_pending;
}

/* EN: Finish an asynchronous write or close of stream for run in data,
 * notify the UI and release the run when all I/O and the process have finished.
 * RU: Завершает асинхронную запись или закрытие stream для run из data,
 * уведомляет интерфейс и освобождает запуск после окончания ввода-вывода и процесса. */
static void input_ready(GObject *stream, GAsyncResult *result, gpointer data)
{
	InsightPlaygroundRun *run = data;
	GError *error = NULL;
	if (run->input_bytes)
		g_output_stream_write_all_finish(G_OUTPUT_STREAM(stream), result, NULL, &error);
	else
		g_output_stream_close_finish(G_OUTPUT_STREAM(stream), result, &error);
	g_clear_pointer(&run->input_bytes, g_bytes_unref);
	run->input_pending = FALSE;
	if (error)
		run->input_closed = TRUE;
	input_notify(run, g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED) ? NULL : error);
	g_clear_error(&error);
	finish_if_ready(run);
}

/* EN: Queue text and LF for run. Return false if stdin is busy, closed or text is too long.
 * RU: Ставит text с LF в очередь run. Возвращает false при занятом или закрытом stdin либо длинном text. */
gboolean insight_playground_run_send(InsightPlaygroundRun *run, const gchar *text)
{
	if (!insight_playground_run_can_input(run) || strlen(text) >= PLAYGROUND_INPUT_LIMIT)
		return FALSE;
	run->input_pending = TRUE;
	run->input_bytes = g_bytes_new_take(g_strconcat(text, "\n", NULL), strlen(text) + 1);
	gsize length;
	gconstpointer bytes = g_bytes_get_data(run->input_bytes, &length);
	GOutputStream *stream = g_subprocess_get_stdin_pipe(run->process);
	g_output_stream_write_all_async(stream, bytes, length, G_PRIORITY_DEFAULT, run->cancel_input,
		input_ready, run);
	input_notify(run, NULL);
	return TRUE;
}

/* EN: Queue closure of run's stdin. Return false if it is busy or already closed.
 * RU: Закрывает stdin run асинхронно. Возвращает false, если он занят или закрыт. */
gboolean insight_playground_run_end_input(InsightPlaygroundRun *run)
{
	if (!insight_playground_run_can_input(run))
		return FALSE;
	run->input_closed = TRUE;
	run->input_pending = TRUE;
	GOutputStream *stream = g_subprocess_get_stdin_pipe(run->process);
	g_output_stream_close_async(stream, G_PRIORITY_DEFAULT, run->cancel_input, input_ready, run);
	input_notify(run, NULL);
	return TRUE;
}
