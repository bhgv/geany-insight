/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Iterate on automatic assistant trials while retaining the best verified Git revision.
 * RU: Проводит попытки автоматического помощника, сохраняя лучшую проверенную версию Git. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include "insight-ai-experiment.h"
#include "insight-ai-automatic-model.h"
#include "insight-ai-language-debug.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include "../insight/desktop/ai_client.h"
#include <glib/gstdio.h>
#include <string.h>

typedef struct
{
	gchar *id, *tip, *files, *reference;
	InsightAiTrial trial;
	gboolean review;
} Revision;

/* EN: Release job data, clearing the transient model credential.
 * RU: Освобождает данные job, очищая временный ключ модели. */
void insight_ai_automatic_free(gpointer data)
{
	InsightAiAutomatic *job = data;
	if (job->key)
		memset(job->key, 0, strlen(job->key));
	g_free(job->project);
	g_free(job->root);
	g_free(job->directory);
	g_free(job->id);
	g_free(job->base);
	g_free(job->python);
	g_free(job->helper);
	g_free(job->endpoint);
	g_free(job->model);
	g_free(job->key);
	g_free(job->question);
	g_free(job->context);
	g_free(job->location);
	g_free(job->attachments);
	g_free(job->cwd);
	g_free(job->build);
	g_free(job->test);
	g_free(job->test_suite);
	g_free(job->benchmark);
	g_free(job->executable);
	g_free(job->argument_text);
	g_free(job->frozen_arguments);
	g_free(job->language);
	g_free(job->debug_helper);
	g_free(job->profile_helper);
	g_free(job->regression_helper);
	if (job->control)
		insight_ai_control_free(job->control);
	g_strfreev(job->arguments);
	g_free(job);
}

/* EN: Release data's revision metadata and captured checks.
 * RU: Освобождает данные версии data и вывод проверок. */
static void free_revision(gpointer data)
{
	Revision *revision = data;
	g_free(revision->id);
	g_free(revision->reference);
	g_free(revision->tip);
	g_free(revision->files);
	g_free(revision->trial.profile);
	if (revision->trial.log)
		g_string_free(revision->trial.log, TRUE);
	g_free(revision);
}

/* EN: Return a revision for id and tip in directory if its private sources folder is ready.
 * RU: Возвращает версию id и tip из directory, если её папка исходников готова. */
static Revision *new_revision(const gchar *directory, gchar *id, const gchar *tip)
{
	gchar *tree = insight_experiment_worktree(directory, id, FALSE);
	gchar *files = tree ? g_build_filename(tree, "files", NULL) : NULL;
	g_free(tree);
	if (!files || g_mkdir_with_parents(files, 0700) != 0)
	{
		g_free(files);
		g_free(id);
		return NULL;
	}
	Revision *revision = g_new0(Revision, 1);
	revision->tip = g_strdup(tip);
	revision->id = id;
	revision->files = files;
	return revision;
}

/* EN: Return whether candidate is verified and improves best for job. A 3% margin avoids selecting timing noise.
 * RU: Проверяет, подтверждён ли candidate и лучше ли он best для job. Порог 3% отсеивает шум замеров. */
static gboolean improves(const InsightAiAutomatic *job, const Revision *candidate, const Revision *best)
{
	if (!candidate->trial.passed || (*job->benchmark && candidate->trial.median <= 0))
		return FALSE;
	if (!best || !*job->benchmark)
		return TRUE;
	gint64 reference = candidate->trial.reference_median;
	gint64 margin = MAX(1, reference * 3 / 100);
	return reference > 0 && candidate->trial.median <= reference - margin;
}

/* EN: Save source markers and scenario outcomes from this trial, omitting prior model evidence.
 * RU: Сохраняет метки и результаты сценариев этого прогона без наблюдений прежних попыток. */
static void record_locations(GKeyFile *report, const gchar *group, const gchar *output)
{
	GString *locations = g_string_new(NULL);
	GString *cases = g_string_new(NULL);
	gchar **rows = g_strsplit(output, "\n", -1);
	for (guint n = 0, count = 0; rows[n]; n++)
	{
		if (g_str_has_prefix(rows[n], "BROWSER-CASE\t") && cases->len < 4096)
			g_string_append_printf(cases, "Browser\t%s\n", rows[n] + 13);
		else if (g_str_has_prefix(rows[n], "CASE\t") && cases->len < 4096)
			g_string_append_printf(cases, "Test\t%s\n", rows[n] + 5);
		if (count < 60 && g_str_has_prefix(rows[n], "SOURCE\t") && strlen(rows[n]) <= 1100)
		{
			g_string_append_printf(locations, "%s\n", rows[n]);
			count++;
		}
	}
	g_key_file_set_string(report, group, "locations", locations->str);
	g_key_file_set_string(report, group, "cases", cases->str);
	g_string_free(cases, TRUE);
	g_strfreev(rows);
	g_string_free(locations, TRUE);
}

/* EN: Save revision as row n in report. The chosen row is recorded separately.
 * RU: Сохраняет revision в строку n отчёта report. Выбранная строка записывается отдельно. */
static void record_trial(GKeyFile *report, const Revision *revision, guint n, const gchar *evidence,
	const gchar *summary)
{
	gchar *group = g_strdup_printf("trial-%u", n);
	g_key_file_set_string(report, group, "id", revision->id);
	g_key_file_set_string(report, group, "commit", revision->tip);
	g_key_file_set_boolean(report, group, "review", revision->review);
	g_key_file_set_boolean(report, group, "passed", revision->trial.passed);
	g_key_file_set_integer(report, group, "build", revision->trial.build);
	g_key_file_set_integer(report, group, "gdb", revision->trial.debug);
	g_key_file_set_integer(report, group, "test", revision->trial.test);
	g_key_file_set_integer(report, group, "benchmark", revision->trial.benchmark);
	g_key_file_set_integer(report, group, "regression", revision->trial.regression);
	g_key_file_set_int64(report, group, "reference-median", revision->trial.reference_median);
	if (revision->reference && revision->trial.reference_median > 0)
		g_key_file_set_string(report, group, "reference-commit", revision->reference);
	if (revision->trial.profile)
		g_key_file_set_string(report, group, "profile", revision->trial.profile);
	g_key_file_set_int64(report, group, "median", revision->trial.median);
	for (guint i = 0; i < G_N_ELEMENTS(revision->trial.samples); i++)
	{
		gchar *sample = g_strdup_printf("sample-%u", i);
		g_key_file_set_int64(report, group, sample, revision->trial.samples[i]);
		g_free(sample);
		sample = g_strdup_printf("reference-%u", i);
		g_key_file_set_int64(report, group, sample, revision->trial.reference[i]);
		g_free(sample);
	}
	GString *log = g_string_new(NULL);
	if (summary)
	{
		insight_ai_automatic_excerpt(log, summary, 8000);
		g_string_append(log, "\n\n");
	}
	insight_ai_automatic_excerpt(log, evidence, 18000);
	g_string_append(log, revision->trial.log->str);
	g_key_file_set_string(report, group, "log", log->str);
	record_locations(report, group, revision->trial.log->str);
	g_string_free(log, TRUE);
	g_free(group);
}

/* EN: Save run inputs from job to report so logs can be interpreted later.
 * RU: Записывает параметры job в report для последующего разбора результата. */
static void record_inputs(const InsightAiAutomatic *job, GKeyFile *report)
{
	g_key_file_set_string(report, "run", "question", job->question);
	g_key_file_set_string(report, "run", "cwd", job->cwd);
	g_key_file_set_string(report, "run", "build", job->build);
	g_key_file_set_string(report, "run", "test", job->test);
	if (job->test_suite)
		g_key_file_set_string(report, "run", "test-suite", job->test_suite);
	g_key_file_set_string(report, "run", "benchmark", job->benchmark);
	g_key_file_set_string(report, "run", "executable", job->executable);
	g_key_file_set_string(report, "run", "language", job->language);
	g_key_file_set_string(report, "run", "arguments", job->frozen_arguments ? job->frozen_arguments : job->argument_text);
	g_key_file_set_integer(report, "run", "timeout", job->timeout);
	g_key_file_set_integer(report, "run", "attempts", job->attempts);
}

/* EN: Add the immutable regression file to sources for a new candidate if it is absent in parent.
 * Return FALSE and set error if the model tried changing the recorded test.
 * RU: Добавляет к sources неизменный тест, если его нет в parent.
 * Возвращает FALSE и error, если модель пыталась заменить зафиксированный тест. */
static gboolean include_regression(const Revision *parent, GPtrArray *sources, const InsightAiRegression *regression,
	InsightAiFile *test, GError **error)
{
	if (!regression)
		return TRUE;
	for (guint n = 0; n < sources->len; n++)
	{
		const InsightAiFile *file = sources->pdata[n];
		if (!g_ascii_strcasecmp(file->name, regression->path))
		{
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "The model tried to change the frozen regression test.");
			return FALSE;
		}
	}
	gchar *existing = insight_experiment_source_path(parent->files, regression->path, FALSE);
	if (!existing)
	{
		test->name = (gchar *)regression->path;
		test->mime = "text/x-python";
		test->data = g_bytes_new_static(regression->text, strlen(regression->text));
		g_ptr_array_add(sources, test);
	}
	g_free(existing);
	return TRUE;
}

/* EN: Build a fresh candidate n from parent in job and save answer. Return candidate or set error.
 * Include regression when supplied.
 * RU: Создаёт новую попытку n от parent из job и записывает answer и необязательный regression.
 * Возвращает попытку либо задаёт error. */
static Revision *save_candidate(const InsightAiAutomatic *job, const Revision *parent, guint n,
	const InsightAiAnswer *answer, const InsightAiRegression *regression, GError **error)
{
	GPtrArray *sources = g_ptr_array_new();
	for (guint n = 0; n < answer->files->len; n++)
		g_ptr_array_add(sources, answer->files->pdata[n]);
	InsightAiFile test = {0};
	if (!include_regression(parent, sources, regression, &test, error))
	{
		g_ptr_array_unref(sources);
		return NULL;
	}
	gchar *name = g_strdup_printf(insight_tr("Automatic AI · attempt %u"), n);
	Revision *candidate = new_revision(job->directory,
		insight_experiment_create_from(job->directory, name, parent->tip, job->base), parent->tip);
	g_free(name);
	if (!candidate)
	{
		g_ptr_array_unref(sources);
		g_clear_pointer(&test.data, g_bytes_unref);
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not create an automatic AI candidate.");
		return NULL;
	}
	GKeyFile *settings = insight_ai_language_settings(job);
	gboolean ok = insight_ai_experiment_apply_background(job->directory, candidate->id, candidate->files,
		parent->tip, job->base, job->question, answer->explanation, sources, settings, error);
	g_clear_pointer(&settings, g_key_file_unref);
	g_ptr_array_unref(sources);
	g_clear_pointer(&test.data, g_bytes_unref);
	if (ok)
	{
		g_free(candidate->tip);
		candidate->tip = insight_experiment_tip(job->directory, candidate->id);
		ok = candidate->tip != NULL;
		if (!ok)
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not read the automatic AI commit.");
	}
	if (!ok)
	{
		free_revision(candidate);
		return NULL;
	}
	candidate->review = TRUE;
	GKeyFile *link = g_key_file_new();
	g_key_file_set_string(link, "run", "id", job->id);
	insight_experiment_store(job->directory, "automatic-links", candidate->id, link);
	g_key_file_unref(link);
	return candidate;
}

/* EN: Save count, chosen row and worker journal from job to report, including cancel or message.
 * Return whether the persisted checkpoint was updated.
 * RU: Сохраняет count, выбранную строку и журнал job в report с отметкой cancel или message.
 * Возвращает успех обновления контрольной точки. */
static gboolean save_checkpoint(const InsightAiAutomatic *job, GKeyFile *report, guint count,
	gint chosen, gboolean complete, GCancellable *cancel, const gchar *message)
{
	g_key_file_set_integer(report, "run", "count", (gint)count);
	g_key_file_set_integer(report, "run", "selected", chosen);
	g_key_file_set_boolean(report, "run", "complete", complete);
	g_key_file_set_boolean(report, "run", "cancelled", g_cancellable_is_cancelled(cancel));
	gchar *journal = insight_ai_control_snapshot(job->control, NULL, NULL, NULL);
	g_key_file_set_string(report, "run", "journal", journal);
	g_free(journal);
	if (message)
		g_key_file_set_string(report, "run", "message", message);
	return insight_experiment_store(job->directory, "automatic-runs", job->id, report);
}

/* EN: Generate and prove a regression in baseline from job. Return its fixed text or set error.
 * path is the chosen project test path; cancel stops generation or execution.
 * RU: Создаёт и подтверждает тест baseline из job. Возвращает неизменный текст либо error.
 * path — путь теста проекта; cancel прерывает генерацию или исполнение. */
static gchar *prove_regression(const InsightAiAutomatic *job, Revision *baseline, const gchar *path,
	GCancellable *cancel, GError **error)
{
	insight_ai_control_event(job->control, "Writing a regression test before editing sources", NULL);
	gchar *text = insight_ai_automatic_ask_regression(job, baseline->files, baseline->id, path,
		&baseline->trial, cancel, error);
	if (!text)
		return NULL;
	InsightAiRegression regression = {path, text};
	insight_ai_control_event(job->control, "Checking that the regression fails on the original revision", path);
	baseline->trial.regression = insight_ai_automatic_regression(job, &baseline->trial.copy,
		&regression, baseline->trial.log, cancel);
	if (baseline->trial.regression != 3)
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
			"The generated regression did not reproduce an assertion on the original revision.");
		g_clear_pointer(&text, g_free);
	}
	baseline->trial.passed = FALSE;
	return text;
}

/* EN: Execute data through automatic checks and edits for task. cancel interrupts the current step.
 * object is unused. Save checkpoints as results arrive and retain them on cancellation.
 * RU: Выполняет проверки и правки из data для task. cancel прерывает этап, object не используется.
 * Сохраняет контрольные точки по мере готовности и оставляет их при отмене. */
void insight_ai_automatic_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	const InsightAiAutomatic *job = data;
	Revision *baseline = new_revision(job->directory, g_strdup(job->id), job->base);
	if (!baseline)
	{
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not open the saved project snapshot.");
		return;
	}
	GPtrArray *revisions = g_ptr_array_new_with_free_func(free_revision);
	g_ptr_array_add(revisions, baseline);
	GKeyFile *report = g_key_file_new();
	record_inputs(job, report);
	insight_ai_control_event(job->control, "Opened the saved project revision", job->base);
	insight_ai_automatic_evaluate(job, baseline->tip, &baseline->trial, NULL, cancel);
	GError *error = NULL;
	gchar *regression_path = job->regression ? g_strdup_printf("insight_regression_%.8s.py", job->id) : NULL;
	gchar *regression_text = NULL;
	if (job->regression && insight_ai_control_checkpoint(job->control, baseline->tip, cancel))
		regression_text = prove_regression(job, baseline, regression_path, cancel, &error);
	InsightAiRegression regression = {regression_path, regression_text};
	if (regression_text)
	{
		g_key_file_set_string(report, "run", "regression-path", regression_path);
		g_key_file_set_string(report, "run", "regression-source", regression_text);
	}
	if (insight_ai_control_checkpoint(job->control, baseline->tip, cancel))
		insight_ai_automatic_measure(job, &baseline->trial, NULL, cancel);
	record_trial(report, baseline, 0, NULL, NULL);
	gint chosen = improves(job, baseline, NULL) ? 0 : -1;
	save_checkpoint(job, report, revisions->len, chosen, FALSE, cancel, NULL);
	Revision *working = baseline, *last = baseline;
	gchar *message = NULL;
	for (guint n = 1; n <= job->attempts && !error &&
		insight_ai_control_checkpoint(job->control, working->tip, cancel); n++)
	{
		GString *evidence = g_string_new(NULL);
		InsightAiAnswer *answer = insight_ai_automatic_ask_patch(job, working->files, working->id, working->tip,
			&working->trial, &last->trial, regression_text ? regression_path : NULL, evidence, cancel, &error);
		if (answer && answer->files && answer->files->len &&
			insight_ai_control_checkpoint(job->control, working->tip, cancel))
		{
			insight_ai_control_event(job->control, "Saving the proposed changes in an experiment", answer->explanation);
			Revision *candidate = save_candidate(job, working, n, answer, regression_text ? &regression : NULL, &error);
			if (candidate)
			{
				g_ptr_array_add(revisions, candidate);
				Revision *best = chosen >= 0 ? revisions->pdata[chosen] : NULL;
				insight_ai_automatic_evaluate(job, candidate->tip, &candidate->trial,
					regression_text ? &regression : NULL, cancel);
				if (insight_ai_control_checkpoint(job->control, candidate->tip, cancel))
				{
					candidate->reference = best ? g_strdup(best->tip) : NULL;
					insight_ai_automatic_measure(job, &candidate->trial, best ? &best->trial : NULL, cancel);
				}
				record_trial(report, candidate, n, evidence->str, answer->explanation);
				last = candidate;
				if (!g_cancellable_is_cancelled(cancel) && improves(job, candidate, best))
				{
					chosen = (gint)n;
					insight_ai_control_event(job->control, "Selected the verified candidate", candidate->tip);
				}
				else
					insight_ai_control_event(job->control, "The candidate did not replace the selected revision", candidate->tip);
				working = chosen >= 0 ? revisions->pdata[chosen] : candidate;
				save_checkpoint(job, report, revisions->len, chosen, FALSE, cancel, NULL);
			}
		}
		else if (answer)
			message = g_strdup(answer->explanation);
		insight_ai_answer_free(answer);
		g_string_free(evidence, TRUE);
		if (message || (chosen == (gint)n && !*job->benchmark))
			break;
	}
	insight_ai_control_event(job->control, g_cancellable_is_cancelled(cancel) ? "Automatic experiment stopped" :
		"Automatic experiment finished", error ? error->message : NULL);
	gboolean saved = save_checkpoint(job, report, revisions->len, chosen, TRUE, cancel, error ? error->message : message);
	for (guint n = 0; n < revisions->len; n++)
	{
		Revision *revision = revisions->pdata[n];
		insight_ai_automatic_remove_checkout(job->directory, &revision->trial.copy);
	}
	g_key_file_unref(report);
	g_ptr_array_unref(revisions);
	g_clear_error(&error);
	g_free(message);
	g_free(regression_path);
	g_free(regression_text);
	if (saved)
		g_task_return_boolean(task, TRUE);
	else
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not save the automatic AI report.");
}
