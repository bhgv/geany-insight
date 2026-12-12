/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Evaluate and shrink reproducible browser scenarios and Git variants in detached copies.
 * RU: Проверяет и сокращает воспроизводимые сценарии браузера и варианты Git в отдельных копиях. */
#include "geany.h"
#include "insight-ai-investigation.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-environment.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include <glib/gstdio.h>
#include <string.h>

enum { INVESTIGATION_BUDGET = 40 };

typedef struct
{
	Investigation *job;
	GCancellable *cancel;
	GPtrArray *fragments;
	gchar *index, *file, *failure;
	guint scenario_argument, checks;
} Reduction;

typedef struct { guint passed, failed, unknown; } Counts;

/* EN: Release data's immutable recipe, report data and optional reviewed transfer.
 * RU: Освобождает неизменную схему data, данные отчёта и подготовленный перенос. */
void insight_ai_investigation_free(gpointer data)
{
	Investigation *job = data;
	insight_ai_automatic_free(job->recipe);
	g_free(job->base);
	g_free(job->tip);
	g_free(job->id);
	g_free(job->branch);
	g_free(job->candidate);
	g_free(job->scenario);
	g_free(job->scenario_case);
	g_free(job->environment);
	g_clear_pointer(&job->files, g_ptr_array_unref);
	g_string_free(job->log, TRUE);
	g_free(job);
}

/* EN: Return trial's selected phase outcome, or -1 for an unavailable check. Transfer checks every configured stage.
 * RU: Возвращает исход выбранного этапа trial либо -1 для недоступного. Перенос выполняет все заданные этапы. */
static gint status_of(const Investigation *job, const InsightAiTrial *trial)
{
	if (job->mode == INVESTIGATE_REPAIR || job->mode == INVESTIGATE_TRANSFER)
		return !trial->copy.cwd ? -1 : trial->passed ? 0 : 1;
	if (job->phase == INVESTIGATE_BUILD)
		return trial->build;
	if (trial->build && trial->build != STEP_SKIPPED)
		return -1;
	if (job->phase == INVESTIGATE_DEBUG)
		return trial->debug == 2 && !g_strcmp0(job->recipe->language, "chromium") ? -1 : trial->debug;
	if (job->phase == INVESTIGATE_REGRESSION)
		return trial->regression == 3 ? 1 : trial->regression == 0 ? 0 : -1;
	return trial->test;
}

/* EN: Extract the first stable browser case signature from log, or fall back to the selected phase's exit code.
 * RU: Извлекает первый устойчивый признак сбоя браузера из log либо использует код выбранного этапа. */
static gchar *failure_of(const Investigation *job, const gchar *log, gint status)
{
	if (job->phase == INVESTIGATE_DEBUG && !g_strcmp0(job->recipe->language, "chromium"))
	{
		const gchar *start = strstr(log, "\nBROWSER-FAIL\t");
		if (start)
			return g_strndup(start + 1, strcspn(start + 1, "\r\n"));
		if (job->mode == INVESTIGATE_SCENARIO || strstr(log, "BROWSER-CASE\t"))
			return NULL;
	}
	return g_strdup_printf("exit %d", status);
}

/* EN: Run commit using reduction's retained recipe, log the evidence, and count pass/fail/unavailable.
 * When expected is set, a different failure counts as unavailable. observed receives the observed signature.
 * RU: Проверяет commit по схеме reduction, пишет журнал и считает исходы.
 * При expected другой сбой считается непроверяемым. observed получает обнаруженный признак. */
static void run_check(Reduction *reduction, const gchar *commit, const gchar *expected, gchar **observed, Counts *counts)
{
	Investigation *job = reduction->job;
	InsightAiAutomatic *recipe = job->recipe;
	InsightAiRegression regression = {recipe->fixed_regression_path, recipe->fixed_regression_text};
	InsightAiTrial trial = {0};
	insight_ai_automatic_evaluate(recipe, commit, &trial,
		regression.path && regression.text ? &regression : NULL, reduction->cancel);
	gint status = status_of(job, &trial);
	gchar *failure = status > 0 ? failure_of(job, trial.log->str, status) : NULL;
	gboolean available = status >= 0 && status != 124 && status != 126 && status != 127 &&
		!g_cancellable_is_cancelled(reduction->cancel) &&
		(!status || ((!observed || failure) && (!expected || !g_strcmp0(expected, failure))));
	counts->unknown += !available;
	counts->failed += available && status != 0;
	counts->passed += available && status == 0;
	g_string_append_printf(job->log, "%.12s · %s · %d%s%s\n", commit,
		insight_tr(!available ? "Unavailable" : status ? "Failed" : "Passed"), status,
		failure ? " · " : "", failure ? failure : "");
	gchar **rows = g_strsplit(trial.log->str, "\n", -1);
	for (guint n = 0; rows[n]; n++)
		if (g_str_has_prefix(rows[n], "BROWSER-TOOL\t") || g_str_has_prefix(rows[n], "BROWSER-CASE\t") ||
			g_str_has_prefix(rows[n], "CASE-ENV\t"))
			g_string_append_printf(job->log, "  %s\n", rows[n]);
	g_strfreev(rows);
	if (job->mode == INVESTIGATE_TRANSFER && status)
		insight_ai_automatic_append_log(job->log, "Rehearsal", status, trial.log->str);
	if (observed)
		*observed = g_steal_pointer(&failure);
	g_free(failure);
	insight_ai_automatic_remove_checkout(recipe->directory, &trial.copy);
	g_string_free(trial.log, TRUE);
}

/* EN: Run a single-case plan helper on the frozen source, optionally writing mask to reduction's file.
 * Return owned output on success and report input errors in job's log.
 * RU: Запускает помощник сценария на закреплённом файле, при mask записывает выбранные шаги.
 * Возвращает вывод при успехе и пишет ошибки ввода в журнал job. */
static gchar *scenario_helper(Reduction *reduction, guint64 mask)
{
	Investigation *job = reduction->job;
	InsightAiAutomatic *recipe = job->recipe;
	gchar *directory = g_path_get_dirname(recipe->debug_helper);
	gchar *helper = g_build_filename(directory, "ai_reduce_browser_scenario.py", NULL);
	gchar *bits = g_strdup_printf("%" G_GINT64_MODIFIER "x", mask);
	const gchar *args[] = {recipe->python, "-I", helper, job->scenario, job->scenario_case,
		mask ? bits : NULL, reduction->file, NULL};
	gint status;
	gchar *output = insight_ai_automatic_process(recipe->directory, NULL, args, 10, reduction->cancel, &status, NULL);
	if (status)
	{
		insight_ai_automatic_append_log(job->log, "Browser scenario", status, output);
		g_clear_pointer(&output, g_free);
	}
	g_free(bits);
	g_free(helper);
	g_free(directory);
	return output;
}

/* EN: In alternating order, run both commits and require the working side to pass and the other to reproduce.
 * When establish is true, use the baseline failure as the signature for all later candidates.
 * RU: Чередует два коммита, требуя успеха рабочего и воспроизведения у сбойного.
 * При establish запоминает признак исходного сбоя для последующих вариантов. */
static gboolean contrast(Reduction *reduction, const gchar *good, const gchar *bad, gboolean establish)
{
	Investigation *job = reduction->job;
	const gchar *commits[] = {good, bad};
	Counts counts[2] = {{0}};
	for (guint n = 0; n < job->repeats && !g_cancellable_is_cancelled(reduction->cancel); n++)
		for (guint i = 0; i < 2; i++)
		{
			guint side = (i + n) % 2;
			gchar **first = side && establish && !reduction->failure ? &reduction->failure : NULL;
			run_check(reduction, commits[side], side ? reduction->failure : NULL, first, &counts[side]);
		}
	return counts[0].passed == job->repeats && counts[1].failed == job->repeats && reduction->failure;
}

/* EN: Require all checks to pass on commit in repeated runs of reduction, or return FALSE.
 * RU: Проверяет, что все проверки commit успешны при повторных запусках reduction. */
static gboolean green(Reduction *reduction, const gchar *commit)
{
	Counts counts = {0};
	for (guint n = 0; n < reduction->job->repeats && !g_cancellable_is_cancelled(reduction->cancel); n++)
	{
		run_check(reduction, commit, NULL, NULL, &counts);
		if (!counts.passed || counts.failed || counts.unknown)
			break;
	}
	return counts.passed == reduction->job->repeats;
}

/* EN: Test whether removing some fragments in mask keeps the original contrast or a green repair.
 * RU: Проверяет, сохраняет ли набор mask исходную разницу или все успешные проверки исправления. */
static gboolean accepts(Reduction *reduction, guint64 mask)
{
	Investigation *job = reduction->job;
	if (reduction->checks >= INVESTIGATION_BUDGET || g_cancellable_is_cancelled(reduction->cancel))
		return FALSE;
	reduction->checks++;
	g_string_append_printf(job->log, "\n#%u · 0x%" G_GINT64_MODIFIER "x\n", reduction->checks, mask);
	if (job->mode == INVESTIGATE_SCENARIO)
	{
		if (!mask)
			return FALSE;
		gchar *output = scenario_helper(reduction, mask);
		gboolean accepted = output && contrast(reduction, job->base, job->tip, reduction->checks == 1);
		g_free(output);
		return accepted;
	}
	gchar *commit = insight_investigation_commit(job, reduction->index, job->base,
		reduction->fragments, mask, FALSE, reduction->cancel);
	gboolean accepted = FALSE;
	if (commit && job->mode == INVESTIGATE_REPAIR)
		accepted = green(reduction, commit);
	else if (commit)
	{
		Counts counts = {0};
		for (guint n = 0; n < job->repeats && !g_cancellable_is_cancelled(reduction->cancel); n++)
			run_check(reduction, commit, reduction->failure, NULL, &counts);
		accepted = counts.failed == job->repeats;
	}
	g_free(commit);
	return accepted;
}

/* EN: Delete progressively smaller groups from the retained set. Restart after a successful deletion.
 * RU: Удаляет всё меньшие группы из сохраняемого набора. После успешного удаления начинает обход заново. */
static guint64 minimize(Reduction *reduction, guint count)
{
	guint64 retained = (G_GUINT64_CONSTANT(1) << count) - 1;
	for (guint width = (count + 1) / 2; width && reduction->checks < INVESTIGATION_BUDGET &&
		!g_cancellable_is_cancelled(reduction->cancel);)
	{
		gboolean removed = FALSE;
		for (guint start = 0; start < count && reduction->checks < INVESTIGATION_BUDGET; start += width)
		{
			guint size = MIN(width, count - start);
			guint64 group = ((G_GUINT64_CONSTANT(1) << size) - 1) << start;
			guint64 candidate = retained & ~group;
			if (candidate != retained && accepts(reduction, candidate))
			{
				retained = candidate;
				removed = TRUE;
			}
		}
		if (!retained)
			break;
		if (!removed)
			width = width > 1 ? (width + 1) / 2 : 0;
	}
	return retained;
}

/* EN: Append retained step numbers/patch anchors and persist the exact selected Git variant when available.
 * RU: Добавляет номера шагов или заголовки блоков и сохраняет точный выбранный вариант Git. */
static void record_selection(Reduction *reduction, guint count, guint64 mask)
{
	Investigation *job = reduction->job;
	g_string_append_printf(job->log, "\n%s\n", insight_tr("Retained fragments"));
	for (guint n = 0; n < count; n++)
		if (mask & (G_GUINT64_CONSTANT(1) << n))
		{
			const gchar *fragment = reduction->fragments ? g_ptr_array_index(reduction->fragments, n) : NULL;
			const gchar *line = fragment ? strstr(fragment, "\n@@ ") : NULL;
			g_string_append_printf(job->log, "%u", n + 1);
			if (fragment)
				g_string_append_printf(job->log, " · %.*s", (gint)strcspn(fragment, "\n"), fragment);
			if (line)
				g_string_append_printf(job->log, " · %.*s", (gint)strcspn(line + 1, "\n"), line + 1);
			g_string_append_c(job->log, '\n');
		}
	if (job->mode == INVESTIGATE_SCENARIO)
	{
		gchar *written = scenario_helper(reduction, mask);
		gchar *text = NULL;
		job->success = written && g_file_get_contents(reduction->file, &text, NULL, NULL);
		if (job->success)
		{
			g_free(job->scenario);
			job->scenario = text;
		}
		g_free(written);
	}
	else
	{
		job->candidate = insight_investigation_commit(job, reduction->index, job->base,
			reduction->fragments, mask, FALSE, reduction->cancel);
		if (job->candidate && !g_cancellable_is_cancelled(reduction->cancel))
			job->branch = insight_experiment_create_from(job->recipe->directory, insight_tr(job->mode == INVESTIGATE_CAUSE ?
				"Isolated regression fragments" : "Reduced repair"), job->candidate, job->base);
		job->success = job->branch != NULL;
		if (job->branch)
			g_string_append_printf(job->log, "\n%s · %s · %s\n", insight_tr("Experiment"), job->branch, job->candidate);
	}
}

/* EN: Minimize actions in job's saved Chromium case in a private temporary directory.
 * RU: Сокращает действия сохранённого сценария Chromium из job в закрытом временном каталоге. */
static void reduce_scenario(Reduction *reduction)
{
	Investigation *job = reduction->job;
	gchar *dir = g_dir_make_tmp("geany-browser-reduction-XXXXXX", NULL);
	if (!dir)
		return;
	reduction->file = g_build_filename(dir, "scenario.json", NULL);
	gchar *output = scenario_helper(reduction, 0);
	guint64 count = output ? g_ascii_strtoull(output, NULL, 10) : 0;
	g_free(output);
	gchar **argument = &job->recipe->arguments[reduction->scenario_argument];
	gchar *original = *argument;
	*argument = reduction->file;
	if (count && count <= 60 && accepts(reduction, (G_GUINT64_CONSTANT(1) << count) - 1))
	{
		guint64 mask = minimize(reduction, count);
		record_selection(reduction, count, mask);
	}
	*argument = original;
	g_unlink(reduction->file);
	g_free(reduction->file);
	g_rmdir(dir);
	g_free(dir);
}

/* EN: Confirm the aggregate of parts exactly matches the original source tree before reduction.
 * RU: Сверяет, что полный набор parts даёт исходное дерево файлов до сокращения. */
static gboolean matches_original(Reduction *reduction, guint64 full)
{
	Investigation *job = reduction->job;
	gchar *commit = insight_investigation_commit(job, reduction->index, job->base,
		reduction->fragments, full, FALSE, reduction->cancel);
	const gchar *args[] = {"diff", "--name-only", "--no-ext-diff", commit, job->tip, "--", "files", NULL};
	gchar *difference = commit ? insight_private_git_run(job->recipe->directory, args, NULL) : NULL;
	gboolean exact = difference && !*difference;
	if (!exact)
		g_string_append(job->log, "The full fragment set did not reproduce the original Git tree.\n");
	g_free(difference);
	g_free(commit);
	return exact;
}

/* EN: Rehearse transfer or reduce a Git patch using one temporary staging index.
 * RU: Репетирует перенос или сокращает патч Git, используя один временный индекс. */
static void inspect_patch(Reduction *reduction)
{
	Investigation *job = reduction->job;
	const gchar *directory = job->recipe->directory;
	reduction->fragments = insight_investigation_fragments(job);
	gboolean transfer = job->mode == INVESTIGATE_TRANSFER;
	const gchar *checkout = transfer ? job->recipe->base : job->base;
	if (!reduction->fragments || !checkout || !insight_experiment_checkout(directory, job->id, checkout))
	{
		g_string_append(job->log, "No usable patch or checkout (limit: 60 fragments and 1 MiB).\n");
		g_clear_pointer(&reduction->fragments, g_ptr_array_unref);
		return;
	}
	reduction->index = insight_experiment_worktree(directory, job->id, TRUE);
	if (transfer)
	{
		if (insight_investigation_prepare_transfer(job, checkout, reduction->index, reduction->fragments, reduction->cancel))
			job->success = green(reduction, job->candidate);
		else
			g_string_append_printf(job->log, "\n%s\n", insight_tr("Could not prepare an exact transfer. Review conflicts and file limits."));
	}
	else if (job->mode == INVESTIGATE_CAUSE ? contrast(reduction, job->base, job->tip, TRUE) : green(reduction, job->tip))
	{
		guint count = reduction->fragments->len;
		guint64 full = (G_GUINT64_CONSTANT(1) << count) - 1;
		if (matches_original(reduction, full) && accepts(reduction, full))
			record_selection(reduction, count, minimize(reduction, count));
	}
	insight_experiment_remove_checkout(directory, job->id);
	g_free(reduction->index);
	g_ptr_array_unref(reduction->fragments);
}

/* EN: Measure paired outcomes, reversing order every repetition, and summarize the denominator and unknowns.
 * RU: Измеряет исходы парами с чередованием порядка, сохраняет число повторов и непроверяемые исходы. */
static void measure_flakiness(Reduction *reduction)
{
	Investigation *job = reduction->job;
	Counts stats[2] = {{0}};
	const gchar *commits[] = {job->base, job->tip};
	for (guint n = 0; n < job->repeats && !g_cancellable_is_cancelled(reduction->cancel); n++)
		for (guint i = 0; i < 2; i++)
		{
			guint side = (n + i) % 2;
			run_check(reduction, commits[side], NULL, NULL, &stats[side]);
		}
	for (guint side = 0; side < 2; side++)
		g_string_append_printf(job->log, "%.12s · %s %u · %s %u · %s %u\n", commits[side],
			insight_tr("Passed"), stats[side].passed, insight_tr("Failed"), stats[side].failed,
			insight_tr("Unavailable"), stats[side].unknown);
	job->success = stats[0].passed + stats[0].failed + stats[1].passed + stats[1].failed > 0;
}

/* EN: Run the selected operation, persist its evidence and return completion to task. object is unused.
 * RU: Выполняет выбранную операцию, сохраняет свидетельства и результат в task. object не используется. */
void insight_ai_investigation_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	Investigation *job = data;
	Reduction reduction = {0};
	reduction.job = job;
	reduction.cancel = cancel;
	job->recipe->profile = FALSE;
	GKeyFile *environment = insight_check_environment_capture(job->recipe->directory, cancel);
	job->environment = g_key_file_to_data(environment, NULL, NULL);
	g_key_file_unref(environment);
	g_string_append_printf(job->log, "%s\n\n%s → %s\n", job->environment, job->base, job->tip);
	if (job->mode == INVESTIGATE_SCENARIO)
	{
		for (guint n = 1; job->recipe->arguments && job->recipe->arguments[n]; n++)
			if (!strcmp(job->recipe->arguments[n - 1], "--scenario"))
			{
				reduction.scenario_argument = n;
				job->scenario = g_strdup(job->recipe->arguments[n]);
				break;
			}
		if (job->scenario)
			reduce_scenario(&reduction);
		else
			g_string_append(job->log, "Choose a Chromium report with a saved --scenario.\n");
	}
	else if (job->mode == INVESTIGATE_FLAKY)
		measure_flakiness(&reduction);
	else if (job->mode == INVESTIGATE_MUTATIONS)
		insight_ai_assurance_browser(job, cancel);
	else
		inspect_patch(&reduction);
	g_free(reduction.failure);
	if (reduction.checks >= INVESTIGATION_BUDGET)
		g_string_append(job->log, "\nSearch budget reached. The retained set was verified within the budget.\n");
	job->success &= !g_cancellable_is_cancelled(cancel);
	GKeyFile *record = g_key_file_new();
	g_key_file_set_int64(record, "investigation", "time", g_get_real_time());
	g_key_file_set_integer(record, "investigation", "mode", job->mode);
	g_key_file_set_string(record, "investigation", "base", job->base);
	g_key_file_set_string(record, "investigation", "tip", job->tip);
	g_key_file_set_boolean(record, "investigation", "success", job->success);
	g_key_file_set_string(record, "investigation", "log", job->log->str);
	if (job->branch)
		g_key_file_set_string(record, "investigation", "branch", job->branch);
	if ((job->mode == INVESTIGATE_SCENARIO || job->mode == INVESTIGATE_MUTATIONS) && job->success)
		g_key_file_set_string(record, "investigation", "scenario", job->scenario);
	if (!insight_experiment_store(job->recipe->directory, "automatic-investigations", job->id, record))
		g_string_append(job->log, "Could not save investigation history.\n");
	g_key_file_unref(record);
	g_task_return_boolean(task, job->success);
}
