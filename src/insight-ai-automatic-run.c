/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Run approved local checks, GDB observations and timing in fresh copies.
 * RU: Запускает заданные локальные проверки, наблюдения GDB и замеры в отдельных копиях. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include "insight-experiment-git.h"
#include "insight-experiment-run.h"
#include <string.h>

enum { STEP_SKIPPED = -2, STEP_STOPPED = -1, STEP_TIMEOUT = -3, LOG_LIMIT = 48 * 1024 };

typedef struct
{
	GMutex lock;
	GCond wake;
	GCancellable *cancel;
	gint64 limit;
	gboolean done, timed_out;
} StepDeadline;

typedef struct
{
	gchar *id, *root, *cwd;
	gboolean checked_out;
} Checkout;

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
static gchar *run_step(const gchar *cwd, const gchar *command, const gchar *const *argv,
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
static Checkout prepare_checkout(const InsightAiAutomatic *job, const gchar *commit)
{
	Checkout copy = {.id = g_uuid_string_random()};
	gchar *tree = insight_experiment_worktree(job->directory, copy.id, TRUE);
	copy.root = g_build_filename(tree, "files", NULL);
	g_free(tree);
	copy.checked_out = insight_experiment_checkout(job->directory, copy.id, commit);
	if (copy.checked_out)
		copy.cwd = insight_experiment_build_directory(copy.root, job->cwd);
	return copy;
}

/* EN: Remove the checkout copy belonging to job and release its paths.
 * RU: Удаляет рабочую копию copy из job и освобождает её пути. */
static void remove_checkout(const InsightAiAutomatic *job, Checkout *copy)
{
	if (copy->checked_out)
		insight_experiment_remove_checkout(job->directory, copy->id);
	g_free(copy->id);
	g_free(copy->root);
	g_free(copy->cwd);
}

/* EN: Capture GDB from copy at the crash/exit or source:line followed by one optional fixed step command.
 * job owns executable and arguments. Fill status and return UTF-8 output; cancel stops the session.
 * RU: Собирает GDB из copy при сбое или выходе либо у source:line с одним заданным шагом.
 * job хранит программу и аргументы. Возвращает вывод и status; cancel останавливает сеанс. */
static gchar *run_debugger(const InsightAiAutomatic *job, const Checkout *copy, const gchar *source,
	guint line, const gchar *step, GCancellable *cancel, gint *status)
{
	gchar *executable = insight_experiment_source_path(copy->root, job->executable, FALSE);
	gchar *target = executable ? g_filename_from_utf8(executable, -1, NULL, NULL, NULL) : NULL;
	g_free(executable);
	gchar *gdb = g_find_program_in_path("gdb");
	if (!gdb)
		gdb = g_find_program_in_path("gdb-multiarch");
	if (!gdb || !target)
	{
		*status = STEP_STOPPED;
		g_free(target);
		g_free(gdb);
		return g_strdup("GDB or the built executable was not found.");
	}
	const gchar *setup[] = {gdb, "--nx", "--quiet", "--batch",
		"-iex", "set auto-load off", "-ex", "set confirm off", "-ex", "set pagination off",
		"-ex", "set disable-randomization off", "-ex", "set startup-with-shell on",
		"-ex", "set print frame-arguments all",
		"-ex", "set debuginfod enabled off", NULL};
	GPtrArray *argv = g_ptr_array_new();
	for (guint n = 0; setup[n]; n++)
		g_ptr_array_add(argv, (gpointer)setup[n]);
	gchar *location = NULL;
	if (source)
	{
		gchar *escaped = g_strescape(source, NULL);
		location = g_strdup_printf("break \"%s\":%u", escaped, line);
		g_free(escaped);
		g_ptr_array_add(argv, "-ex");
		g_ptr_array_add(argv, location);
	}
	else
		g_ptr_array_add(argv, "--return-child-result");
	g_ptr_array_add(argv, "-ex");
	g_ptr_array_add(argv, "run");
	if (!g_strcmp0(step, "next") || !g_strcmp0(step, "step") || !g_strcmp0(step, "finish"))
	{
		g_ptr_array_add(argv, "-ex");
		g_ptr_array_add(argv, (gpointer)step);
	}
	const gchar *observe[] = {"-ex", "thread apply all bt full 12", "--args", target, NULL};
	for (guint n = 0; observe[n]; n++)
		g_ptr_array_add(argv, (gpointer)observe[n]);
	for (guint n = 0; job->arguments && job->arguments[n]; n++)
		g_ptr_array_add(argv, job->arguments[n]);
	g_ptr_array_add(argv, NULL);
	gchar *log = run_step(copy->cwd, NULL, (const gchar *const *)argv->pdata, job->timeout, cancel, status, NULL);
	g_ptr_array_unref(argv);
	g_free(location);
	g_free(target);
	g_free(gdb);
	return log;
}

/* EN: Append output and result status for phase to log, with a total size bound.
 * RU: Добавляет к log вывод и status этапа phase с ограничением общего размера. */
static void append_step(GString *log, const gchar *phase, gint status, const gchar *output)
{
	if (log->len >= LOG_LIMIT)
		return;
	g_string_append_printf(log, "\n%s (%d)\n", phase, status);
	const gchar *end = output + MIN(strlen(output), MIN((gsize)(24 * 1024), LOG_LIMIT - MIN(log->len, LOG_LIMIT)));
	while ((*end & 0xC0) == 0x80)
		end--;
	g_string_append_len(log, output, end - output);
	if (*end)
		g_string_append(log, "\n[Output truncated]\n");
	g_string_append_c(log, '\n');
}

/* EN: Run job's benchmark after successful checks in copy, saving samples and median to trial.
 * RU: После успешных проверок запускает замер job в copy и сохраняет измерения и медиану в trial. */
static void benchmark_trial(const InsightAiAutomatic *job, const Checkout *copy, InsightAiTrial *trial,
	GCancellable *cancel)
{
	gint64 lo = G_MAXINT64, hi = 0, sum = 0;
	for (guint n = 0; n < INSIGHT_AI_BENCHMARK_SAMPLES; n++)
	{
		gchar *output = run_step(copy->cwd, job->benchmark, NULL, job->timeout, cancel,
			&trial->benchmark, &trial->samples[n]);
		append_step(trial->log, "Benchmark", trial->benchmark, output);
		g_free(output);
		if (trial->benchmark != 0)
			return;
		lo = MIN(lo, trial->samples[n]);
		hi = MAX(hi, trial->samples[n]);
		sum += trial->samples[n];
	}
	trial->median = sum - lo - hi;
}

/* EN: Check commit from job in a disposable copy. Store each step and optional timings in trial.
 * cancel interrupts running steps before the checkout is removed.
 * RU: Проверяет commit из job в одноразовой копии. Записывает этапы и замеры в trial.
 * cancel прерывает запуск перед удалением копии. */
void insight_ai_automatic_evaluate(const InsightAiAutomatic *job, const gchar *commit, InsightAiTrial *trial,
	GCancellable *cancel)
{
	trial->build = trial->debug = trial->test = trial->benchmark = STEP_SKIPPED;
	trial->log = g_string_new(NULL);
	if (g_cancellable_is_cancelled(cancel))
		return;

	Checkout copy = prepare_checkout(job, commit);
	if (!copy.cwd)
	{
		g_string_append(trial->log, "The revision or configured working directory is unavailable.\n");
		remove_checkout(job, &copy);
		return;
	}
	if (*job->build)
	{
		gchar *output = run_step(copy.cwd, job->build, NULL, job->timeout, cancel, &trial->build, NULL);
		append_step(trial->log, "Build", trial->build, output);
		g_free(output);
	}
	if (trial->build == 0 || !*job->build)
	{
		if (*job->executable)
		{
			gchar *output = run_debugger(job, &copy, NULL, 0, NULL, cancel, &trial->debug);
			append_step(trial->log, "GDB", trial->debug, output);
			g_free(output);
		}
		if (*job->test)
		{
			gchar *output = run_step(copy.cwd, job->test, NULL, job->timeout, cancel, &trial->test, NULL);
			append_step(trial->log, "Test", trial->test, output);
			g_free(output);
		}
		trial->passed = (!*job->executable || trial->debug == 0) && (!*job->test || trial->test == 0);
		if (trial->passed && *job->benchmark)
			benchmark_trial(job, &copy, trial, cancel);
	}
	remove_checkout(job, &copy);
}

/* EN: Rebuild commit from job and observe path:line with an optional step in a new GDB session.
 * Return bounded output. cancel stops preparation and GDB.
 * RU: Собирает commit из job и наблюдает path:line с шагом в новом сеансе GDB.
 * Возвращает ограниченный вывод. cancel останавливает сборку и GDB. */
gchar *insight_ai_automatic_probe(const InsightAiAutomatic *job, const gchar *commit, const gchar *path,
	guint line, const gchar *step, GCancellable *cancel)
{
	Checkout copy = prepare_checkout(job, commit);
	gchar *source = copy.cwd ? insight_experiment_source_path(copy.root, path, FALSE) : NULL;
	GString *log = g_string_new(NULL);
	if (source)
	{
		gint status = 0;
		if (*job->build)
		{
			gchar *build = run_step(copy.cwd, job->build, NULL, job->timeout, cancel, &status, NULL);
			if (status != 0)
				append_step(log, "Build", status, build);
			g_free(build);
		}
		if (status == 0)
		{
			gchar *output = run_debugger(job, &copy, source, line, step, cancel, &status);
			append_step(log, "GDB observation", status, output);
			g_free(output);
		}
	}
	else
		g_string_append(log, "The requested breakpoint is outside the saved project sources.\n");
	g_free(source);
	remove_checkout(job, &copy);
	return g_string_free(log, FALSE);
}
