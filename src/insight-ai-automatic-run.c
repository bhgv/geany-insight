/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run approved local checks, GDB observations and timing in fresh copies.
 * RU: Запускает заданные локальные проверки, наблюдения GDB и замеры в отдельных копиях. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include "insight-ai-language-debug.h"
#include "insight-ai-workspace.h"
#include "insight-experiment-git.h"
#include "insight-experiment-run.h"
#include <string.h>
#include <stdlib.h>
#include <glib/gstdio.h>

enum { LOG_LIMIT = 48 * 1024 };

typedef struct
{
	GMutex lock;
	GCond wake;
	GCancellable *cancel;
	gint64 limit;
	gboolean done, timed_out;
} StepDeadline;

/* EN: Cancel data when its step deadline passes. Return NULL to finish the watchdog.
 * RU: Отменяет data по тайм-ауту шага. Возвращает NULL при завершении наблюдения. */
static gpointer deadline_worker(gpointer data)
{
	StepDeadline *deadline = data;
	g_mutex_lock(&deadline->lock);
	while (!deadline->done)
	{
		if (!g_cond_wait_until(&deadline->wake, &deadline->lock, deadline->limit))
		{
			deadline->timed_out = TRUE;
			g_cancellable_cancel(deadline->cancel);
			break;
		}
	}
	g_mutex_unlock(&deadline->lock);
	return NULL;
}

/* EN: Forward the cancellation signal from parent to step.
 * RU: Передаёт сигнал отмены от parent к step. */
static void cancel_step(G_GNUC_UNUSED GCancellable *parent, gpointer step)
{
	g_cancellable_cancel(step);
}

/* EN: Run command or argv from cwd under timeout seconds. Return output and fill status and optional elapsed.
 * parent cancellation stops the child. Time includes launching the command and capturing its output.
 * RU: Выполняет command или argv в cwd с лимитом timeout секунд. Возвращает вывод, status и elapsed по выбору.
 * Отмена parent останавливает процесс. Время включает запуск и сбор вывода. */
gchar *insight_ai_automatic_process(const gchar *cwd, const gchar *command, const gchar *const *argv,
	guint timeout, GCancellable *parent, gint *status, gint64 *elapsed)
{
	if (g_cancellable_is_cancelled(parent))
	{
		*status = STEP_STOPPED;
		return g_strdup("");
	}
	StepDeadline deadline = {0};
	g_mutex_init(&deadline.lock);
	g_cond_init(&deadline.wake);
	deadline.cancel = g_cancellable_new();
	gulong handler = g_cancellable_connect(parent, G_CALLBACK(cancel_step), deadline.cancel, NULL);
	gint64 start = g_get_monotonic_time();
	deadline.limit = start + (gint64)timeout * G_TIME_SPAN_SECOND;
	GThread *watch = g_thread_new("insight-ai-step", deadline_worker, &deadline);
	gchar *output = command ? insight_experiment_process_log(cwd, command, deadline.cancel, status) :
		insight_experiment_process_argv(cwd, argv, deadline.cancel, status);
	gint64 stop = g_get_monotonic_time();
	g_mutex_lock(&deadline.lock);
	deadline.done = TRUE;
	g_cond_signal(&deadline.wake);
	g_mutex_unlock(&deadline.lock);
	g_thread_join(watch);
	if (elapsed)
		*elapsed = stop - start;
	if (g_cancellable_is_cancelled(parent))
		*status = STEP_STOPPED;
	else if (deadline.timed_out)
		*status = STEP_TIMEOUT;
	g_cancellable_disconnect(parent, handler);
	g_object_unref(deadline.cancel);
	g_cond_clear(&deadline.wake);
	g_mutex_clear(&deadline.lock);
	return output;
}

/* EN: Materialize commit from job, resolving its configured working folder without following links.
 * RU: Создаёт копию commit из job и определяет рабочую папку без перехода по ссылкам. */
static InsightAiCheckout prepare_checkout(const InsightAiAutomatic *job, const gchar *commit)
{
	InsightAiCheckout copy = {.id = g_uuid_string_random()};
	gchar *tree = insight_experiment_worktree(job->directory, copy.id, TRUE);
	copy.root = g_build_filename(tree, "files", NULL);
	g_free(tree);
	copy.checked_out = insight_experiment_checkout(job->directory, copy.id, commit);
	if (copy.checked_out)
		copy.cwd = insight_experiment_build_directory(copy.root, job->cwd);
	return copy;
}

/* EN: Remove copy from directory and release its paths.
 * RU: Удаляет copy из directory и освобождает пути. */
void insight_ai_automatic_remove_checkout(const gchar *directory, InsightAiCheckout *copy)
{
	if (copy->checked_out)
		insight_experiment_remove_checkout(directory, copy->id);
	g_free(copy->id);
	g_free(copy->root);
	g_free(copy->cwd);
	*copy = (InsightAiCheckout){0};
}

/* EN: Run the selected local debugger for copy. Pass only decoded observations and literal arguments.
 * Return its log and status, allowing cancel to stop the session.
 * RU: Запускает выбранный отладчик для copy с разобранными observations и буквальными аргументами.
 * Возвращает журнал и status, cancel останавливает сеанс. */
static gchar *run_debugger(const InsightAiAutomatic *job, const InsightAiCheckout *copy,
	const GPtrArray *observations, GCancellable *cancel, gint *status)
{
	gchar *executable = insight_experiment_source_path(copy->root, job->executable, FALSE);
	gchar *target = executable ? g_filename_from_utf8(executable, -1, NULL, NULL, NULL) : NULL;
	g_free(executable);
	if (!target && !g_strcmp0(job->language, "swift") && insight_ai_language_relative(job->executable, FALSE))
	{
		gchar *relative = g_filename_from_utf8(job->executable, -1, NULL, NULL, NULL);
		target = relative ? g_build_filename(copy->root, relative, NULL) : NULL;
		g_free(relative);
	}
	if (!target)
	{
		*status = STEP_STOPPED;
		return g_strdup("The program to debug was not found in the checkout.");
	}

	guint count = observations ? observations->len : 0;
	GPtrArray *argv = g_ptr_array_new_with_free_func(g_free);
	const gchar *prefix[] = {job->python, "-I", job->debug_helper, job->language, copy->root, target};
	for (guint n = 0; n < G_N_ELEMENTS(prefix); n++)
		g_ptr_array_add(argv, g_strdup(prefix[n]));
	g_ptr_array_add(argv, g_strdup_printf("%u", job->timeout));
	g_ptr_array_add(argv, g_strdup_printf("%u", count));
	gboolean valid = TRUE;
	for (guint n = 0; valid && n < count; n++)
	{
		const InsightAiObservation *point = observations->pdata[n];
		gchar *path = point->path ? insight_experiment_source_path(copy->root, point->path, FALSE) : g_strdup("");
		gchar *native = path ? g_filename_from_utf8(path, -1, NULL, NULL, NULL) : NULL;
		g_free(path);
		valid = native != NULL;
		g_ptr_array_add(argv, native);
		g_ptr_array_add(argv, g_strdup_printf("%u", point->line));
		g_ptr_array_add(argv, g_strdup(point->step));
		g_ptr_array_add(argv, g_strdup_printf("%u", point->thread));
		g_ptr_array_add(argv, g_strdup_printf("%u", point->frame));
		g_ptr_array_add(argv, g_strdup(point->variable ? point->variable : ""));
	}
	for (guint n = 0; job->arguments && job->arguments[n]; n++)
		g_ptr_array_add(argv, g_strdup(job->arguments[n]));
	g_ptr_array_add(argv, NULL);
	*status = STEP_STOPPED;
	gchar *log = valid ? insight_ai_automatic_process(copy->cwd, NULL, (const gchar *const *)argv->pdata,
		job->timeout + 6, cancel, status, NULL) : g_strdup("The breakpoint is outside the saved project sources.");
	if (*status == 124)
		*status = STEP_TIMEOUT;
	g_ptr_array_unref(argv);
	g_free(target);
	return log;
}

/* EN: Append output and result status for phase to log, with a total size bound.
 * RU: Добавляет к log вывод и status этапа phase с ограничением общего размера. */
void insight_ai_automatic_append_log(GString *log, const gchar *phase, gint status, const gchar *output)
{
	if (log->len >= LOG_LIMIT)
		return;
	g_string_append_printf(log, "\n%s (%d)\n", phase, status);
	gboolean replay = strstr(output, "\nE2E-RACE-PLAN\t1\t") ||
		strstr(output, "\nE2E-FAIL-PLAN\t1\t");
	gsize budget = replay ? 80 * 1024 : MIN((gsize)(24 * 1024), LOG_LIMIT - MIN(log->len, LOG_LIMIT));
	gsize length = strlen(output);
	const gchar *start = output + (length > budget ? length - budget : 0);
	while ((*start & 0xC0) == 0x80)
		start++;
	if (start != output)
		g_string_append(log, "[Earlier output truncated]\n");
	g_string_append(log, start);
	g_string_append_c(log, '\n');
}

/* EN: Record local V8 stack paths from output below root in log for source navigation.
 * RU: Сохраняет в log локальные пути V8 из output внутри root для перехода к исходнику. */
static void record_node_stack(GString *log, const gchar *root, const gchar *output)
{
	GRegex *regex = g_regex_new("^\\h*at\\h+(?:[^\\r\\n]*?\\()?([^\\r\\n()]+?):([1-9][0-9]*):[0-9]+\\)?\\h*$",
		G_REGEX_MULTILINE | G_REGEX_OPTIMIZE, 0, NULL);
	GMatchInfo *match = NULL;
	g_regex_match(regex, output, 0, &match);
	for (guint n = 0; g_match_info_matches(match) && n < 60 && log->len < LOG_LIMIT; n++)
	{
		gchar *name = g_match_info_fetch(match, 1);
		gchar *native = g_str_has_prefix(name, "file:") ? g_filename_from_uri(name, NULL, NULL) : g_strdup(name);
		gchar *relative = native && g_path_is_absolute(native) ? insight_ai_workspace_relative(root, native) : NULL;
		gchar *line = g_match_info_fetch(match, 2);
		if (relative && insight_ai_language_backend(relative) && !strpbrk(relative, "\t\r\n"))
			g_string_append_printf(log, "SOURCE\t%s\t%s\n", relative, line);
		g_free(name);
		g_free(native);
		g_free(relative);
		g_free(line);
		g_match_info_next(match, NULL);
	}
	g_match_info_free(match);
	g_regex_unref(regex);
}

/* EN: Run command in copy for job with optional elapsed time and record phase in log.
 * RU: Выполняет command в copy для job, по выбору измеряет elapsed и записывает phase в log. */
static gint check_command(const InsightAiAutomatic *job, const InsightAiCheckout *copy, const gchar *phase,
	const gchar *command, GString *log, gint64 *elapsed, GCancellable *cancel)
{
	gint status;
	gchar *output;
	if (job->test_suite && !strcmp(phase, "Test"))
	{
		gchar *directory = g_path_get_dirname(job->debug_helper);
		gchar *helper = g_build_filename(directory, "ai_case_matrix.py", NULL);
		gchar *limit = g_strdup_printf("%u", job->timeout + 4);
		const gchar *argv[] = {job->python, "-I", helper, job->test_suite, limit, NULL};
		output = insight_ai_automatic_process(copy->cwd, NULL, argv, job->timeout + 2, cancel, &status, elapsed);
		g_free(limit);
		g_free(helper);
		g_free(directory);
	}
	else
		output = insight_ai_automatic_process(copy->cwd, command, NULL, job->timeout, cancel, &status, elapsed);
	insight_ai_automatic_append_log(log, phase, status, output);
	if (status && !strcmp(phase, "Test") && (!g_strcmp0(job->language, "javascript") ||
		!g_strcmp0(job->language, "typescript") || !g_strcmp0(job->language, "chromium")))
		record_node_stack(log, copy->root, output);
	g_free(output);
	return status;
}

/* EN: Order signed 64-bit time samples a and b for qsort.
 * RU: Сравнивает 64-битные замеры a и b для qsort. */
static int compare_time(const void *a, const void *b)
{
	gint64 left = *(const gint64 *)a, right = *(const gint64 *)b;
	return (left > right) - (left < right);
}

/* EN: Return median from the fixed set of samples without reordering the stored runs.
 * RU: Возвращает медиану samples, сохраняя исходный порядок запусков. */
static gint64 median_time(const gint64 *samples)
{
	gint64 sorted[INSIGHT_AI_BENCHMARK_SAMPLES];
	memcpy(sorted, samples, sizeof sorted);
	qsort(sorted, G_N_ELEMENTS(sorted), sizeof sorted[0], compare_time);
	return sorted[G_N_ELEMENTS(sorted) / 2];
}

/* EN: Warm up trial and its optional reference, then alternate their measured runs for job.
 * Store the two medians and sample series; cancel stops the current run.
 * RU: Прогревает trial и необязательную reference, затем чередует их замеры для job.
 * Сохраняет медианы и серии, cancel прерывает запуск. */
void insight_ai_automatic_measure(const InsightAiAutomatic *job, InsightAiTrial *trial,
	const InsightAiTrial *reference, GCancellable *cancel)
{
	if (!trial->passed || !*job->benchmark)
		return;
	insight_ai_control_event(job->control, reference ? "Warming up and alternating benchmark runs" :
		"Warming up and measuring the saved revision", NULL);
	const InsightAiCheckout *copies[] = {&trial->copy, reference ? &reference->copy : NULL};
	gint64 *samples[] = {trial->samples, trial->reference};
	for (guint i = 0; i < G_N_ELEMENTS(copies) && copies[i]; i++)
	{
		if (!insight_ai_control_checkpoint(job->control, NULL, cancel))
			return;
		trial->benchmark = check_command(job, copies[i], i ? "Reference warm-up" : "Warm-up",
			job->benchmark, trial->log, NULL, cancel);
		if (trial->benchmark)
			return;
	}
	for (guint n = 0; n < INSIGHT_AI_BENCHMARK_SAMPLES; n++)
	{
		for (guint i = 0; i < (reference ? 2 : 1); i++)
		{
			if (!insight_ai_control_checkpoint(job->control, NULL, cancel))
				return;
			guint side = reference ? (n + i) % 2 : 0;
			trial->benchmark = check_command(job, copies[side], side ? "Reference benchmark" : "Benchmark",
				job->benchmark, trial->log, &samples[side][n], cancel);
			if (trial->benchmark)
				return;
		}
	}
	trial->median = median_time(trial->samples);
	if (reference)
		trial->reference_median = median_time(trial->reference);
}

/* EN: Execute the fixed regression source from copy. Return 3 for a reproduced assertion and 0 for a pass.
 * job configures the interpreter and cancel stops the subprocess; log records failures.
 * RU: Выполняет неизменный регрессионный тест из copy. Возвращает 3 при воспроизведении и 0 при успехе.
 * job задаёт интерпретатор, cancel останавливает процесс; log хранит сбои. */
gint insight_ai_automatic_regression(const InsightAiAutomatic *job, const InsightAiCheckout *copy,
	const InsightAiRegression *regression, GString *log, GCancellable *cancel)
{
	if (!copy->cwd || !regression || !regression->text)
		return STEP_SKIPPED;
	gchar *target = insight_experiment_source_path(copy->root, regression->path, TRUE);
	gchar *native = target ? g_filename_from_utf8(target, -1, NULL, NULL, NULL) : NULL;
	g_free(target);
	gint status = 2;
	gchar *saved = NULL;
	gboolean present = native && g_file_get_contents(native, &saved, NULL, NULL);
	gboolean usable = native && (present ? !strcmp(saved, regression->text) :
		g_file_set_contents(native, regression->text, -1, NULL));
	if (usable)
	{
		const gchar *argv[] = {job->python, "-I", job->regression_helper, native, NULL};
		gchar *output = insight_ai_automatic_process(copy->cwd, NULL, argv, job->timeout, cancel, &status, NULL);
		insight_ai_automatic_append_log(log, "Regression", status, output);
		g_free(output);
		if (!present)
			g_unlink(native);
	}
	else
		insight_ai_automatic_append_log(log, "Regression", status, "The regression test differs from the verified copy.");
	g_free(saved);
	g_free(native);
	return status;
}

/* EN: Collect optional profiles for job using its benchmark or test in trial's checkout.
 * RU: Собирает необязательные профили job на команде замера или теста из копии trial. */
static void profile_trial(const InsightAiAutomatic *job, InsightAiTrial *trial, GCancellable *cancel)
{
	const gchar *workload = *job->benchmark ? job->benchmark : job->test;
	if (!job->profile || !*workload || (job->test_suite && !*job->benchmark))
		return;
	insight_ai_control_event(job->control, "Collecting CPU and memory profiles", NULL);
	const gchar *argv[] = {job->python, "-I", job->profile_helper, trial->copy.root, workload, job->language, NULL};
	gint status;
	trial->profile = insight_ai_automatic_process(trial->copy.cwd, NULL, argv, job->timeout, cancel, &status, NULL);
}

/* EN: Build and verify commit from job in trial's own disposable checkout, retaining it for paired benchmarks.
 * When supplied, run the identical regression on the candidate. cancel stops local commands.
 * RU: Собирает и проверяет commit из job в копии trial и сохраняет её для парных замеров.
 * При наличии regression запускает тот же тест. cancel останавливает команды. */
void insight_ai_automatic_evaluate(const InsightAiAutomatic *job, const gchar *commit, InsightAiTrial *trial,
	const InsightAiRegression *regression, GCancellable *cancel)
{
	trial->build = trial->debug = trial->test = trial->benchmark = trial->regression = STEP_SKIPPED;
	trial->log = g_string_new(NULL);
	if (!insight_ai_control_checkpoint(job->control, commit, cancel))
		return;

	trial->copy = prepare_checkout(job, commit);
	if (!trial->copy.cwd)
	{
		g_string_append(trial->log, "The revision or configured working directory is unavailable.\n");
		return;
	}
	if (*job->build)
	{
		insight_ai_control_event(job->control, "Building the saved revision", commit);
		trial->build = check_command(job, &trial->copy, "Build", job->build, trial->log, NULL, cancel);
	}
	if ((trial->build == 0 || !*job->build) && insight_ai_control_checkpoint(job->control, commit, cancel))
	{
		if (*job->executable)
		{
			insight_ai_control_event(job->control, "Running the local debugger", job->language);
			gchar *output = run_debugger(job, &trial->copy, NULL, cancel, &trial->debug);
			insight_ai_automatic_append_log(trial->log, "Debugger", trial->debug, output);
			if (!g_strcmp0(job->language, "chromium"))
				record_node_stack(trial->log, trial->copy.root, output);
			g_free(output);
		}
		if (*job->test && insight_ai_control_checkpoint(job->control, commit, cancel))
		{
			insight_ai_control_event(job->control, "Running configured tests", NULL);
			trial->test = check_command(job, &trial->copy, "Test", job->test, trial->log, NULL, cancel);
		}
		if (regression && insight_ai_control_checkpoint(job->control, commit, cancel))
		{
			insight_ai_control_event(job->control, "Replaying the same regression test", regression->path);
			trial->regression = insight_ai_automatic_regression(job, &trial->copy, regression, trial->log, cancel);
		}
		trial->passed = (!*job->executable || trial->debug == 0) && (!*job->test || trial->test == 0) &&
			(!regression || trial->regression == 0);
		if (trial->passed && insight_ai_control_checkpoint(job->control, commit, cancel))
			profile_trial(job, trial, cancel);
	}
}

/* EN: Rebuild commit from job then replay the ordered observations in one debugger session.
 * Return bounded output. cancel stops the checkout process.
 * RU: Собирает commit из job и воспроизводит цепочку observations в одном сеансе отладчика.
 * Возвращает ограниченный вывод. cancel останавливает обработку копии. */
gchar *insight_ai_automatic_probe(const InsightAiAutomatic *job, const gchar *commit,
	const GPtrArray *observations, GCancellable *cancel)
{
	InsightAiCheckout copy = prepare_checkout(job, commit);
	GString *log = g_string_new(NULL);
	if (copy.cwd)
	{
		gint status = *job->build ? check_command(job, &copy, "Build", job->build, log, NULL, cancel) : 0;
		if (status == 0)
		{
			gchar *output = run_debugger(job, &copy, observations, cancel, &status);
			insight_ai_automatic_append_log(log, "Debugger observation", status, output);
			g_free(output);
		}
	}
	else
		g_string_append(log, "Could not recreate the saved checkout.\n");
	insight_ai_automatic_remove_checkout(job->directory, &copy);
	return g_string_free(log, FALSE);
}

/* EN: Release the typed observation in data. RU: Освобождает наблюдение из data. */
void insight_ai_observation_free(gpointer data)
{
	InsightAiObservation *point = data;
	g_free(point->path);
	g_free(point->step);
	g_free(point->variable);
	g_free(point);
}
