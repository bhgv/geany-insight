/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Runs a private snapshot of a Swift buffer and streams bounded UTF-8 output.
 * RU: Запускает закрытую копию буфера Swift и передаёт ограниченный вывод UTF-8. */

#include "swift_playground.h"

#include <glib/gstdio.h>

#define SWIFT_OUTPUT_LIMIT (256u * 1024u)

struct InsightSwiftRun
{
	GSubprocess *process;
	GCancellable *cancel_read;
	gchar *directory;
	gchar *snapshot;
	GString *pending;
	gsize received;
	gboolean waiting;
	gboolean reading;
	InsightSwiftRunResult result;
	gint status;
	GError *error;
	InsightSwiftOutput output;
	InsightSwiftFinished finished;
	gpointer data;
};

/* EN: Remove the private input and directory of run, if they were created.
 * RU: Удаляет закрытую копию исходника и каталог run, если они созданы. */
static void remove_snapshot(InsightSwiftRun *run)
{
	if (run->snapshot)
		g_unlink(run->snapshot);
	if (run->directory)
		g_rmdir(run->directory);
	g_clear_pointer(&run->snapshot, g_free);
	g_clear_pointer(&run->directory, g_free);
}

/* EN: Release run after its asynchronous read and process wait have completed.
 * RU: Освобождает run после завершения асинхронного чтения и ожидания процесса. */
static void free_run(InsightSwiftRun *run)
{
	remove_snapshot(run);
	g_clear_object(&run->process);
	g_clear_object(&run->cancel_read);
	g_clear_error(&run->error);
	g_string_free(run->pending, TRUE);
	g_free(run);
}

/* EN: Once both operations on run are done, report the result and release run.
 * RU: По завершении обеих операций run сообщает результат и освобождает run. */
static void finish_if_ready(InsightSwiftRun *run)
{
	if (run->reading || run->waiting)
		return;
	if (run->finished)
		run->finished(run->result, run->status, run->error ? run->error->message : NULL, run->data);
	free_run(run);
}

/* EN: Mark run with result, terminate its process and cancel pending output reads.
 * RU: Записывает result для run, завершает процесс и отменяет чтение вывода. */
static void interrupt_run(InsightSwiftRun *run, InsightSwiftRunResult result)
{
	run->result = result;
	if (run->waiting)
		g_subprocess_force_exit(run->process);
	g_cancellable_cancel(run->cancel_read);
}

/* EN: Return the number of complete bytes at the front of pending, preserving
 * an unfinished trailing UTF-8 character for the next read.
 * RU: Возвращает число полных байтов в начале pending, сохраняя незаконченный
 * символ UTF-8 для следующего чтения. */
static gsize complete_length(const GString *pending)
{
	if (!pending->len)
		return 0;
	const gchar *end = pending->str + pending->len;
	const gchar *last = end - 1;
	while (last > pending->str && end - last < 4 && ((guchar)*last & 0xc0) == 0x80)
		last--;
	if ((guchar)*last >= 0xc0 && g_utf8_get_char_validated(last, end - last) == (gunichar)-2)
		return last - pending->str;
	return pending->len;
}

/* EN: Send decoded output from run to the UI, retaining partial bytes until
 * final is true. Invalid UTF-8 and embedded NUL bytes become replacement glyphs.
 * RU: Передаёт декодированный вывод run интерфейсу, удерживая неполные байты
 * до final. Неверный UTF-8 и нулевые байты заменяются символом замены. */
static void emit_output(InsightSwiftRun *run, gboolean final)
{
	gsize length = final ? run->pending->len : complete_length(run->pending);
	if (length && run->output)
	{
		gchar *text = g_utf8_make_valid(run->pending->str, length);
		run->output(text, run->data);
		g_free(text);
	}
	g_string_erase(run->pending, 0, length);
}

/* EN: Finish the read from stream described by result for run in data. Continue
 * reading in chunks until EOF, cancellation or the combined output limit.
 * RU: Завершает описанное result чтение stream для run из data. Продолжает
 * читать блоками до EOF, отмены или предела общего вывода. */
static void output_ready(GObject *stream, GAsyncResult *result, gpointer data)
{
	InsightSwiftRun *run = data;
	GInputStream *input = G_INPUT_STREAM(stream);
	GError *error = NULL;
	GBytes *bytes = g_input_stream_read_bytes_finish(input, result, &error);
	if (bytes && !g_cancellable_is_cancelled(run->cancel_read))
	{
		gsize length;
		const gchar *text = g_bytes_get_data(bytes, &length);
		if (length)
		{
			gsize keep = MIN(length, SWIFT_OUTPUT_LIMIT - run->received);
			g_string_append_len(run->pending, text, keep);
			run->received += keep;
			g_bytes_unref(bytes);
			emit_output(run, FALSE);
			if (keep == length && !g_cancellable_is_cancelled(run->cancel_read))
			{
				g_input_stream_read_bytes_async(input, 4096, G_PRIORITY_DEFAULT, run->cancel_read,
					output_ready, run);
				return;
			}
			if (keep < length)
				interrupt_run(run, INSIGHT_SWIFT_OUTPUT_LIMIT);
			bytes = NULL;
		}
	}
	g_clear_pointer(&bytes, g_bytes_unref);
	if (error && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
	{
		g_clear_error(&run->error);
		run->error = g_steal_pointer(&error);
		interrupt_run(run, INSIGHT_SWIFT_IO_ERROR);
	}
	g_clear_error(&error);
	emit_output(run, TRUE);
	run->reading = FALSE;
	finish_if_ready(run);
}

/* EN: Collect the termination status of process from result for run in data.
 * Preserve a stop or output failure already recorded by the reader.
 * RU: Получает статус завершения process из result для run в data.
 * Сохраняет уже записанную остановку или ошибку чтения. */
static void process_ready(GObject *process, GAsyncResult *result, gpointer data)
{
	InsightSwiftRun *run = data;
	GError *error = NULL;
	gboolean waited = g_subprocess_wait_finish(G_SUBPROCESS(process), result, &error);
	run->waiting = FALSE;
	if (run->result == INSIGHT_SWIFT_EXITED)
	{
		if (!waited)
		{
			run->error = g_steal_pointer(&error);
			interrupt_run(run, INSIGHT_SWIFT_IO_ERROR);
		}
		else if (g_subprocess_get_if_exited(G_SUBPROCESS(process)))
			run->status = g_subprocess_get_exit_status(G_SUBPROCESS(process));
		else
			run->result = INSIGHT_SWIFT_INTERRUPTED;
	}
	g_clear_error(&error);
	finish_if_ready(run);
}

/* EN: Write length bytes of source into a private Swift script, launch swift
 * in directory (or inherit the editor's working directory) and stream output.
 * output and finished receive data on the main context. Return an active run
 * owned until finished, or NULL with error and no snapshot left on launch failure.
 * RU: Пишет length байтов source в закрытую копию и запускает swift в directory
 * (или в рабочем каталоге редактора). output и finished получают data в главном
 * контексте. Возвращает активный до finished запуск либо NULL с error и удаляет
 * копию при ошибке запуска. */
InsightSwiftRun *insight_swift_run_start(const gchar *source, gsize length,
	const gchar *directory, InsightSwiftOutput output, InsightSwiftFinished finished,
	gpointer data, GError **error)
{
	InsightSwiftRun *run = g_new0(InsightSwiftRun, 1);
	run->output = output;
	run->finished = finished;
	run->data = data;
	run->pending = g_string_new(NULL);
	run->directory = g_dir_make_tmp("geany-swift-XXXXXX", error);
	if (run->directory)
	{
		run->snapshot = g_build_filename(run->directory, "Playground.swift", NULL);
		if (g_file_set_contents(run->snapshot, source, length, error))
		{
			const gchar *argv[] = {"swift", run->snapshot, NULL};
			GSubprocessLauncher *launcher = g_subprocess_launcher_new(
				G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE);
			if (directory)
				g_subprocess_launcher_set_cwd(launcher, directory);
			run->process = g_subprocess_launcher_spawnv(launcher, argv, error);
			g_object_unref(launcher);
		}
	}
	if (!run->process)
	{
		free_run(run);
		return NULL;
	}

	run->cancel_read = g_cancellable_new();
	run->waiting = TRUE;
	run->reading = TRUE;
	g_subprocess_wait_async(run->process, NULL, process_ready, run);
	GInputStream *stream = g_subprocess_get_stdout_pipe(run->process);
	g_input_stream_read_bytes_async(stream, 4096, G_PRIORITY_DEFAULT, run->cancel_read, output_ready, run);
	return run;
}

/* EN: Stop a running or draining run, keeping its collected output and completion callback.
 * RU: Останавливает выполнение или дочитывание run, сохраняя вывод и обработчик завершения. */
void insight_swift_run_stop(InsightSwiftRun *run)
{
	if (run && !g_cancellable_is_cancelled(run->cancel_read))
		interrupt_run(run, INSIGHT_SWIFT_STOPPED);
}

/* EN: Close run with its UI, detaching callbacks and removing its snapshot once
 * swift is terminated. The asynchronous completions finish freeing the state.
 * RU: Закрывает run с интерфейсом, отключает обработчики и удаляет копию после
 * остановки swift. Асинхронные завершения освобождают состояние. */
void insight_swift_run_close(InsightSwiftRun *run)
{
	if (!run)
		return;
	run->output = NULL;
	run->finished = NULL;
	insight_swift_run_stop(run);
	if (run->waiting)
		g_subprocess_wait(run->process, NULL, NULL);
	remove_snapshot(run);
}
