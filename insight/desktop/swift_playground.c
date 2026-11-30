/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Runs a private snapshot of a Swift buffer and streams bounded UTF-8 output.
 * RU: Запускает закрытую копию буфера Swift и передаёт ограниченный вывод UTF-8. */

#include "swift_playground.h"

#include <glib/gstdio.h>
#include <string.h>

#define SWIFT_OUTPUT_LIMIT (256u * 1024u)
#define SWIFT_VALUES_LIMIT (96u * 1024u)
#define SWIFT_LOGGER_MODULE "GeanyPlaygroundLogger"
#ifdef G_OS_WIN32
# define SWIFT_LOGGER_LIBRARY SWIFT_LOGGER_MODULE ".dll"
#elif defined(__APPLE__)
# define SWIFT_LOGGER_LIBRARY "lib" SWIFT_LOGGER_MODULE ".dylib"
#else
# define SWIFT_LOGGER_LIBRARY "lib" SWIFT_LOGGER_MODULE ".so"
#endif

struct InsightSwiftRun
{
	GSubprocess *process;
	GCancellable *cancel_read;
	gchar *directory;
	gchar *working_directory;
	gchar *snapshot;
	gchar *events;
	GFileInputStream *event_input;
	GString *pending;
	GString *pending_events;
	gsize received;
	gsize received_events;
	guint value_timer;
	gboolean waiting;
	gboolean reading;
	gboolean preparing;
	InsightSwiftRunResult result;
	gint status;
	GError *error;
	InsightSwiftOutput output;
	InsightSwiftValue value;
	InsightSwiftFinished finished;
	gpointer data;
};

/* EN: Remove the private inputs and compiler files of run. Only immediate
 * files inside the owned directory are removed.
 * RU: Удаляет закрытые исходники и файлы компилятора run. Удаляются только
 * файлы непосредственно в принадлежащем запуску каталоге. */
static void remove_snapshot(InsightSwiftRun *run)
{
	g_clear_handle_id(&run->value_timer, g_source_remove);
	g_clear_object(&run->event_input);
	if (run->directory && !g_file_test(run->directory, G_FILE_TEST_IS_SYMLINK))
	{
		GDir *directory = g_dir_open(run->directory, 0, NULL);
		if (directory)
		{
			const gchar *name;
			while ((name = g_dir_read_name(directory)))
			{
				gchar *path = g_build_filename(run->directory, name, NULL);
				g_unlink(path);
				g_free(path);
			}
			g_dir_close(directory);
		}
		g_rmdir(run->directory);
	}
	g_clear_pointer(&run->snapshot, g_free);
	g_clear_pointer(&run->events, g_free);
	g_clear_pointer(&run->directory, g_free);
}

/* EN: Decode one UTF-8 Base64 field from encoded. Return an owned string, or
 * NULL if the bytes are invalid or contain a NUL.
 * RU: Декодирует поле UTF-8 Base64 encoded. Возвращает выделенную строку
 * либо NULL при неверных байтах или NUL. */
static gchar *event_field(const gchar *encoded)
{
	if (!*encoded)
		return g_strdup("");
	gsize length = 0;
	guchar *bytes = g_base64_decode(encoded, &length);
	gchar *decoded = g_utf8_validate((const gchar *)bytes, length, NULL) ?
		g_strndup((const gchar *)bytes, length) : NULL;
	g_free(bytes);
	return decoded;
}

/* EN: Deliver complete records from run, retaining a partial trailing line.
 * RU: Передаёт полные записи run, сохраняя неполную последнюю строку. */
static void dispatch_values(InsightSwiftRun *run)
{
	GString *pending = run->pending_events;
	gsize offset = 0;
	while (offset < pending->len && run->value)
	{
		const gchar *start = pending->str + offset;
		const gchar *end = memchr(start, '\n', pending->len - offset);
		if (!end)
			break;
		gsize length = end - start;
		offset += length + 1;
		if (length > 4096 || memchr(start, '\0', length))
			continue;
		gchar *record = g_strndup(start, length);
		gchar **columns = g_strsplit(record, "\t", 4);
		guint64 line = 0;
		if (g_strv_length(columns) == 3 &&
			g_ascii_string_to_unsigned(columns[0], 10, 1, G_MAXINT, &line, NULL))
		{
			gchar *name = event_field(columns[1]);
			gchar *value = event_field(columns[2]);
			if (name && value)
				run->value(line, name, value, run->data);
			g_free(name);
			g_free(value);
		}
		g_strfreev(columns);
		g_free(record);
	}
	g_string_erase(pending, 0, offset);
}

/* EN: Read at most budget event bytes for run from the open regular file.
 * EOF can be temporary while Swift is writing. A read error stops polling.
 * RU: Читает до budget байтов событий run из открытого обычного файла.
 * EOF бывает временным при работе Swift. Ошибка чтения прекращает опрос. */
static void publish_values(InsightSwiftRun *run, gsize budget)
{
	gchar bytes[4096];
	budget = MIN(budget, SWIFT_VALUES_LIMIT - run->received_events);
	while (run->event_input && run->value && budget)
	{
		gssize length = g_input_stream_read(G_INPUT_STREAM(run->event_input), bytes,
			MIN(budget, sizeof bytes), NULL, NULL);
		if (length < 0)
			run->received_events = SWIFT_VALUES_LIMIT;
		if (length <= 0)
			break;
		run->received_events += length;
		budget -= length;
		g_string_append_len(run->pending_events, bytes, length);
		dispatch_values(run);
	}
}

/* EN: Display newly written events for run in data and stop at the byte cap.
 * RU: Показывает новые события run из data и прекращает опрос при пределе байтов. */
static gboolean poll_values(gpointer data)
{
	InsightSwiftRun *run = data;
	publish_values(run, 8192);
	if (run->received_events < SWIFT_VALUES_LIMIT)
		return G_SOURCE_CONTINUE;
	run->value_timer = 0;
	return G_SOURCE_REMOVE;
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
	if (run->pending_events)
		g_string_free(run->pending_events, TRUE);
	g_free(run->working_directory);
	g_free(run);
}

static gboolean spawn_phase(InsightSwiftRun *run, const gchar *logger, GError **error);

/* EN: After both operations on run finish, launch the instrumented script
 * if its logger compiled successfully. Otherwise report the result and release run.
 * RU: После завершения обеих операций run запускает скрипт, если модуль
 * записи собран. В остальных случаях сообщает результат и освобождает run. */
static void finish_if_ready(InsightSwiftRun *run)
{
	if (run->reading || run->waiting)
		return;
	if (run->preparing && run->result == INSIGHT_SWIFT_EXITED && run->status == 0)
	{
		run->preparing = FALSE;
		g_clear_object(&run->process);
		if (spawn_phase(run, NULL, &run->error))
			return;
		run->result = INSIGHT_SWIFT_LAUNCH_ERROR;
	}
	g_clear_handle_id(&run->value_timer, g_source_remove);
	publish_values(run, SWIFT_VALUES_LIMIT);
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

/* EN: Prepare the private event file for run, keeping an open read handle
 * throughout execution. Return false with error if it cannot be opened.
 * RU: Готовит закрытый файл событий run и удерживает дескриптор чтения.
 * Возвращает false с error, если файл не удалось открыть. */
static gboolean prepare_events(InsightSwiftRun *run, GError **error)
{
	if (!g_file_set_contents(run->events, "", 0, error))
		return FALSE;
	GFile *file = g_file_new_for_path(run->events);
	run->event_input = g_file_read(file, NULL, error);
	g_object_unref(file);
	if (run->event_input)
		run->pending_events = g_string_new(NULL);
	return run->event_input != NULL;
}

/* EN: Start logger compilation or script execution for run. A separate logger
 * module keeps its implementation out of the compiler's instrumented source.
 * Return false with error on launch failure.
 * RU: Запускает сборку logger или исполнение скрипта для run. Отдельный модуль
 * logger исключает его реализацию из обрабатываемого исходника.
 * Возвращает false с error при отказе запуска. */
static gboolean spawn_phase(InsightSwiftRun *run, const gchar *logger, GError **error)
{
	GSubprocessLauncher *launcher = g_subprocess_launcher_new(
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE);
	if (logger)
	{
		g_subprocess_launcher_set_cwd(launcher, run->directory);
		gchar *library = g_build_filename(run->directory, SWIFT_LOGGER_LIBRARY, NULL);
		gchar *module = g_build_filename(run->directory, SWIFT_LOGGER_MODULE ".swiftmodule", NULL);
		const gchar *argv[] = {"swiftc", "-emit-library", "-emit-module", "-module-name",
			SWIFT_LOGGER_MODULE, "-emit-module-path", module, "-o", library, logger, NULL};
		run->process = g_subprocess_launcher_spawnv(launcher, argv, error);
		g_free(module);
		g_free(library);
	}
	else
	{
		if (run->working_directory)
			g_subprocess_launcher_set_cwd(launcher, run->working_directory);
		const gchar *plain[] = {"swift", run->snapshot, NULL};
		const gchar *instrumented[] = {"swift", "-frontend", "-interpret", "-playground",
			"-playground-high-performance", "-import-module", SWIFT_LOGGER_MODULE,
			"-I", run->directory, "-L", run->directory, "-l" SWIFT_LOGGER_MODULE, run->snapshot, NULL};
		if (run->events)
			g_subprocess_launcher_setenv(launcher, "GEANY_SWIFT_PLAYGROUND_VALUES", run->events, TRUE);
		run->process = g_subprocess_launcher_spawnv(launcher, run->events ? instrumented : plain, error);
	}
	g_object_unref(launcher);
	if (!run->process)
		return FALSE;
	if (!logger && run->event_input && run->value)
		run->value_timer = g_timeout_add(120, poll_values, run);
	run->waiting = TRUE;
	run->reading = TRUE;
	g_subprocess_wait_async(run->process, NULL, process_ready, run);
	GInputStream *stream = g_subprocess_get_stdout_pipe(run->process);
	g_input_stream_read_bytes_async(stream, 4096, G_PRIORITY_DEFAULT, run->cancel_read, output_ready, run);
	return TRUE;
}

/* EN: Run length bytes of source as a private script in directory (or inherit
 * the working directory). logger optionally enables compiler instrumentation.
 * output, value and finished receive data on the main context. Return the live
 * run or NULL with error, removing temporary files on failure.
 * RU: Запускает length байтов source в закрытой копии из directory либо
 * текущего каталога. logger включает обработку компилятором. output, value
 * и finished получают data в главном контексте. Возвращает активный запуск
 * либо NULL с error, удаляя временные файлы при ошибке. */
InsightSwiftRun *insight_swift_run_start(const gchar *source, gsize length,
	const gchar *directory, const gchar *logger, InsightSwiftOutput output,
	InsightSwiftValue value, InsightSwiftFinished finished, gpointer data, GError **error)
{
	InsightSwiftRun *run = g_new0(InsightSwiftRun, 1);
	run->output = output;
	run->value = value;
	run->finished = finished;
	run->data = data;
	run->pending = g_string_new(NULL);
	run->working_directory = g_strdup(directory);
	run->cancel_read = g_cancellable_new();
	run->preparing = logger != NULL;
	run->directory = g_dir_make_tmp("geany-swift-XXXXXX", error);
	if (run->directory)
	{
		run->snapshot = g_build_filename(run->directory, logger ? "main.swift" : "Playground.swift", NULL);
		if (logger)
			run->events = g_build_filename(run->directory, "values.tsv", NULL);
		if (g_file_set_contents(run->snapshot, source, length, error) &&
			(!run->events || prepare_events(run, error)))
			spawn_phase(run, logger, error);
	}
	if (!run->process)
	{
		free_run(run);
		return NULL;
	}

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
	run->value = NULL;
	run->finished = NULL;
	insight_swift_run_stop(run);
	if (run->waiting)
		g_subprocess_wait(run->process, NULL, NULL);
	remove_snapshot(run);
}
