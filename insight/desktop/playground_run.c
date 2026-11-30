/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Runs a private editor snapshot and streams bounded UTF-8 output and inline values.
 * RU: Запускает закрытую копию буфера, передаёт ограниченный вывод UTF-8 и значения. */

#include "playground_run.h"

#include <glib/gstdio.h>
#include <string.h>
#ifdef G_OS_UNIX
# include <signal.h>
# include <unistd.h>
#endif
#ifdef G_OS_WIN32
# include <windows.h>
#endif

#define PLAYGROUND_OUTPUT_LIMIT (256u * 1024u)
#define PLAYGROUND_EVENT_LIMIT (96u * 1024u + 256u)
#define SWIFT_LOGGER_MODULE "GeanyPlaygroundLogger"
#ifdef G_OS_WIN32
# define SWIFT_LOGGER_LIBRARY SWIFT_LOGGER_MODULE ".dll"
#elif defined(__APPLE__)
# define SWIFT_LOGGER_LIBRARY "lib" SWIFT_LOGGER_MODULE ".dylib"
#else
# define SWIFT_LOGGER_LIBRARY "lib" SWIFT_LOGGER_MODULE ".so"
#endif

struct InsightPlaygroundRun
{
	GSubprocess *process;
	GCancellable *cancel_read;
	GCancellable *cancel_input;
	GBytes *input_bytes;
	gchar *directory;
	gchar *working_directory;
	gchar *snapshot;
	gchar *events;
	gchar *debug_control;
	guint shell_serial;
	gint script_group;
	gboolean java_run;
	guint java_serial;
#ifdef G_OS_WIN32
	HANDLE java_job;
#endif
	GFileInputStream *event_input;
	GString *pending;
	GString *pending_events;
	GString *shell_check_output;
	gsize received;
	gsize received_events;
	guint value_timer;
	gboolean waiting;
	gboolean reading;
	gboolean preparing;
	gboolean input_pending;
	gboolean input_closed;
	InsightPlaygroundRunResult result;
	gint status;
	GError *error;
	InsightPlaygroundOutput output;
	InsightPlaygroundValue value;
	InsightPlaygroundLocation location;
	InsightPlaygroundLocation paused;
	InsightShellRange shell_range;
	InsightShellVariable shell_variable;
	InsightPlaygroundInput input_changed;
	InsightPlaygroundFinished finished;
	gpointer data;
};

static void interrupt_run(InsightPlaygroundRun *run, InsightPlaygroundRunResult result);

/* EN: Delete the private Java compiler directory at path without following symlinks.
 * RU: Удаляет закрытый каталог компилятора Java по path без обхода символических ссылок. */
static void remove_java_classes(const gchar *path)
{
	if (!g_file_test(path, G_FILE_TEST_IS_SYMLINK))
	{
		GDir *dir = g_dir_open(path, 0, NULL);
		if (dir)
		{
			const gchar *name;
			while ((name = g_dir_read_name(dir)))
			{
				gchar *child = g_build_filename(path, name, NULL);
				remove_java_classes(child);
				g_free(child);
			}
			g_dir_close(dir);
			g_rmdir(path);
			return;
		}
	}
	g_unlink(path);
}

/* EN: Remove private files of run, including its Java classes when present.
 * RU: Удаляет закрытые файлы run, включая классы Java при наличии. */
static void remove_snapshot(InsightPlaygroundRun *run)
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
				if (run->java_run && g_str_equal(name, "classes"))
					remove_java_classes(path);
				else
					g_unlink(path);
				g_free(path);
			}
			g_dir_close(directory);
		}
		g_rmdir(run->directory);
	}
	g_clear_pointer(&run->snapshot, g_free);
	g_clear_pointer(&run->events, g_free);
	g_clear_pointer(&run->debug_control, g_free);
	g_clear_pointer(&run->directory, g_free);
}

#include "playground_events.inc"

/* EN: Release run after asynchronous reads, input and process wait have completed.
 * RU: Освобождает run после завершения асинхронного чтения, ввода и ожидания процесса. */
static void free_run(InsightPlaygroundRun *run)
{
#ifdef G_OS_WIN32
	if (run->java_job)
		CloseHandle(run->java_job);
#endif
	remove_snapshot(run);
	g_clear_object(&run->process);
	g_clear_object(&run->cancel_read);
	g_clear_object(&run->cancel_input);
	g_clear_pointer(&run->input_bytes, g_bytes_unref);
	g_clear_error(&run->error);
	g_string_free(run->pending, TRUE);
	if (run->pending_events)
		g_string_free(run->pending_events, TRUE);
	if (run->shell_check_output)
		g_string_free(run->shell_check_output, TRUE);
	g_free(run->working_directory);
	g_free(run);
}

static gboolean spawn_swift(InsightPlaygroundRun *run, const gchar *logger, GError **error);

/* EN: After pending operations on run finish, launch the instrumented script
 * if its logger compiled successfully. Otherwise report locations and result, then release run.
 * RU: После завершения операций run запускает скрипт, если модуль
 * записи собран. Иначе сообщает позиции и результат, затем освобождает run. */
static void finish_if_ready(InsightPlaygroundRun *run)
{
	if (run->reading || run->waiting || run->input_pending)
		return;
	if (run->preparing && run->result == INSIGHT_PLAYGROUND_EXITED && run->status == 0)
	{
		run->preparing = FALSE;
		g_clear_object(&run->process);
		if (spawn_swift(run, NULL, &run->error))
			return;
		run->result = INSIGHT_PLAYGROUND_LAUNCH_ERROR;
	}
	g_clear_handle_id(&run->value_timer, g_source_remove);
	publish_values(run, PLAYGROUND_EVENT_LIMIT);
	publish_shell_check(run);
	if (run->finished)
		run->finished(run->result, run->status, run->error ? run->error->message : NULL, run->data);
	free_run(run);
}

#include "playground_input.inc"

/* EN: Mark run with result, terminate its process and cancel pending I/O.
 * RU: Записывает result для run, завершает процесс и отменяет ввод-вывод. */
static void interrupt_run(InsightPlaygroundRun *run, InsightPlaygroundRunResult result)
{
	run->result = result;
	if (run->waiting)
	{
#ifdef G_OS_UNIX
		if (run->script_group > 0)
			kill(-run->script_group, SIGKILL);
#endif
#ifdef G_OS_WIN32
		if (run->java_job)
			TerminateJobObject(run->java_job, 1);
#endif
		g_subprocess_force_exit(run->process);
	}
	g_cancellable_cancel(run->cancel_read);
	cancel_input(run);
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

/* EN: Capture shell check diagnostics and send decoded output from run to the UI,
 * keeping incomplete UTF-8 until final. Invalid bytes become replacement glyphs.
 * RU: Сохраняет диагностику оболочки и передаёт вывод run в интерфейс.
 * Удерживает неполный UTF-8 до final; заменяет неверные байты. */
static void emit_output(InsightPlaygroundRun *run, gboolean final)
{
	gsize length = final ? run->pending->len : complete_length(run->pending);
	if (run->shell_check_output && run->shell_check_output->len < SHELL_CHECK_OUTPUT_LIMIT)
		g_string_append_len(run->shell_check_output, run->pending->str,
			MIN(length, SHELL_CHECK_OUTPUT_LIMIT - run->shell_check_output->len));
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
	InsightPlaygroundRun *run = data;
	GInputStream *input = G_INPUT_STREAM(stream);
	GError *error = NULL;
	GBytes *bytes = g_input_stream_read_bytes_finish(input, result, &error);
	if (bytes && !g_cancellable_is_cancelled(run->cancel_read))
	{
		gsize length;
		const gchar *text = g_bytes_get_data(bytes, &length);
		if (length)
		{
			gsize keep = MIN(length, PLAYGROUND_OUTPUT_LIMIT - run->received);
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
				interrupt_run(run, INSIGHT_PLAYGROUND_OUTPUT_LIMIT);
			bytes = NULL;
		}
	}
	g_clear_pointer(&bytes, g_bytes_unref);
	if (error && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
	{
		g_clear_error(&run->error);
		run->error = g_steal_pointer(&error);
		interrupt_run(run, INSIGHT_PLAYGROUND_IO_ERROR);
	}
	g_clear_error(&error);
	emit_output(run, TRUE);
	run->reading = FALSE;
	finish_if_ready(run);
}

/* EN: Collect the termination status of process from result for run in data.
 * Preserve a stop or output failure recorded by the reader and disable input.
 * RU: Получает статус завершения process из result для run в data.
 * Сохраняет записанную остановку или ошибку чтения и отключает ввод. */
static void process_ready(GObject *process, GAsyncResult *result, gpointer data)
{
	InsightPlaygroundRun *run = data;
	GError *error = NULL;
	gboolean waited = g_subprocess_wait_finish(G_SUBPROCESS(process), result, &error);
	run->waiting = FALSE;
	cancel_input(run);
	if (run->result == INSIGHT_PLAYGROUND_EXITED)
	{
		if (!waited)
		{
			run->error = g_steal_pointer(&error);
			interrupt_run(run, INSIGHT_PLAYGROUND_IO_ERROR);
		}
		else if (g_subprocess_get_if_exited(G_SUBPROCESS(process)))
			run->status = g_subprocess_get_exit_status(G_SUBPROCESS(process));
		else
			run->result = INSIGHT_PLAYGROUND_INTERRUPTED;
	}
	g_clear_error(&error);
	finish_if_ready(run);
}

/* EN: Prepare the private event file for run, keeping an open read handle
 * throughout execution. Return false with error if it cannot be opened.
 * RU: Готовит закрытый файл событий run и удерживает дескриптор чтения.
 * Возвращает false с error, если файл не удалось открыть. */
static gboolean prepare_events(InsightPlaygroundRun *run, GError **error)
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

/* EN: Observe run's spawned process and start the optional values poll.
 * RU: Следит за запущенным процессом run и включает опрос значений при collect_values. */
static void observe_process(InsightPlaygroundRun *run, gboolean collect_values)
{
	if (collect_values && run->event_input)
		run->value_timer = g_timeout_add(120, poll_values, run);
	run->waiting = TRUE;
	run->reading = TRUE;
	g_subprocess_wait_async(run->process, NULL, process_ready, run);
	GInputStream *stream = g_subprocess_get_stdout_pipe(run->process);
	g_input_stream_read_bytes_async(stream, 4096, G_PRIORITY_DEFAULT, run->cancel_read, output_ready, run);
}

/* EN: Launch run's Swift script or compile its separate logger when supplied.
 * Return false with error on launch failure.
 * RU: Запускает Swift-скрипт run либо собирает отдельный logger при наличии.
 * Возвращает false с error при отказе запуска. */
static gboolean spawn_swift(InsightPlaygroundRun *run, const gchar *logger, GError **error)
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
	observe_process(run, logger == NULL);
	return TRUE;
}

#include "playground_programs.inc"

/* EN: Execute length bytes of source with options. output, optional value and
 * finished receive data on the main context. Return a live run or NULL with error.
 * RU: Запускает length байтов source по options. Обработчики output, необязательный
 * value и finished получают data в главном контексте. Возвращает запуск либо NULL с error. */
InsightPlaygroundRun *insight_playground_run_start(const gchar *source, gsize length,
	const InsightPlaygroundOptions *options, InsightPlaygroundOutput output,
	InsightPlaygroundValue value, InsightPlaygroundFinished finished, gpointer data, GError **error)
{
	InsightPlaygroundRun *run = g_new0(InsightPlaygroundRun, 1);
	run->output = output;
	run->value = value;
	run->location = options->location;
	if (options->shell_check && options->location)
		run->shell_check_output = g_string_new(NULL);
	run->paused = options->paused;
	run->shell_range = options->shell_range;
	run->shell_variable = options->shell_variable;
	run->input_changed = options->input_changed;
	run->finished = finished;
	run->data = data;
	run->pending = g_string_new(NULL);
	run->working_directory = g_strdup(options->directory);
	run->cancel_read = g_cancellable_new();
	run->preparing = options->language == INSIGHT_PLAYGROUND_SWIFT && value != NULL;
	run->java_run = options->language == INSIGHT_SCRIPT_JAVA;
	run->directory = g_dir_make_tmp("geany-playground-XXXXXX", error);
	if (run->directory)
	{
		const gchar *name = "source";
		if (options->language == INSIGHT_PLAYGROUND_SWIFT)
			name = run->preparing ? "main.swift" : "Playground.swift";
		run->snapshot = g_build_filename(run->directory, name, NULL);
		if (value || (run->location && !options->shell_check) || run->paused)
			run->events = g_build_filename(run->directory, "values.tsv", NULL);
		if (g_file_set_contents(run->snapshot, source, length, error) &&
			(!run->events || prepare_events(run, error)))
			start_program(run, options, error);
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
void insight_playground_run_stop(InsightPlaygroundRun *run)
{
	if (run && !g_cancellable_is_cancelled(run->cancel_read))
		interrupt_run(run, INSIGHT_PLAYGROUND_STOPPED);
}

/* EN: Close run with its UI, detaching callbacks and removing its snapshot once
 * the process stops. Asynchronous completions finish freeing the state.
 * RU: Закрывает run с интерфейсом, отключает обработчики и удаляет копию после
 * остановки процесса. Асинхронные завершения освобождают состояние. */
void insight_playground_run_close(InsightPlaygroundRun *run)
{
	if (!run)
		return;
	run->output = NULL;
	run->value = NULL;
	run->location = NULL;
	run->paused = NULL;
	run->shell_range = NULL;
	run->shell_variable = NULL;
	run->input_changed = NULL;
	run->finished = NULL;
	insight_playground_run_stop(run);
	if (run->waiting)
		g_subprocess_wait(run->process, NULL, NULL);
	remove_snapshot(run);
}
