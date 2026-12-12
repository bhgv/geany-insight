/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Iterate on automatic assistant trials while retaining the best verified Git revision.
 * RU: Проводит попытки автоматического помощника, сохраняя лучшую проверенную версию Git. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include "insight-ai-experiment.h"
#include "insight-ai-change-git.h"
#include "insight-ai-automatic-model.h"
#include "insight-ai-language-debug.h"
#include "insight-experiment-git.h"
#include "insight-experiment-environment.h"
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
	g_free(job->fixed_regression_path);
	g_free(job->fixed_regression_text);
	g_free(job->rules);
	g_free(job->rules_file);
	g_strfreev(job->allow_paths);
	g_strfreev(job->deny_paths);
	g_strfreev(job->input_paths);
	g_clear_pointer(&job->checkpoint, g_key_file_unref);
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

/* EN: Return whether candidate is verified and improves best for job. The configured margin avoids selecting timing noise.
 * RU: Проверяет, подтверждён ли candidate и лучше ли он best для job. Заданный порог отсеивает шум замеров. */
static gboolean improves(const InsightAiAutomatic *job, const Revision *candidate, const Revision *best)
{
	if (!candidate->trial.passed || (*job->benchmark && candidate->trial.median <= 0) ||
		((job->required & AUTO_REQUIRE_BUILD) && candidate->trial.build != 0) ||
		((job->required & AUTO_REQUIRE_TEST) && candidate->trial.test != 0) ||
		((job->required & AUTO_REQUIRE_DEBUG) && candidate->trial.debug != 0))
		return FALSE;
	if (!best || !*job->benchmark)
		return TRUE;
	gint64 reference = candidate->trial.reference_median;
	gint64 margin = MAX(1, reference * MAX(1, job->minimum_gain) / 100);
	return reference > 0 && candidate->trial.median <= reference - margin;
}

#include "insight-ai-automatic-record.inc"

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
	gchar *regression = g_key_file_get_string(report, "run", "regression-source", NULL);
	if (regression)
	{
		gchar *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, regression, -1);
		g_key_file_set_string(report, "run", "regression-sha", hash);
		g_free(hash);
		g_free(regression);
	}
	gchar *journal = insight_ai_control_snapshot(job->control, NULL, NULL, NULL);
	g_key_file_set_string(report, "run", "journal", journal);
	g_free(journal);
	if (message)
		g_key_file_set_string(report, "run", "message", message);
	else if (complete)
		g_key_file_remove_key(report, "run", "message", NULL);
	return insight_experiment_store(job->directory, "automatic-runs", job->id, report);
}

/* EN: Generate and prove a regression in baseline from job. Return its fixed text or set error.
 * path is the chosen project test path; cancel stops generation or execution.
 * RU: Создаёт и подтверждает тест baseline из job. Возвращает неизменный текст либо error.
 * path — путь теста проекта; cancel прерывает генерацию или исполнение. */
static gchar *prove_regression(const InsightAiAutomatic *job, Revision *baseline, const gchar *path,
	GCancellable *cancel, GError **error)
{
	gchar *text = g_strdup(job->fixed_regression_text);
	if (!text)
	{
		insight_ai_control_event(job->control, "Writing a regression test before editing sources", NULL);
		text = insight_ai_automatic_ask_regression(job, baseline->files, baseline->id, path,
			&baseline->trial, cancel, error);
	}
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

/* EN: Run the initial snapshot and persist it only after its checks finish.
 * RU: Проверяет исходный снимок и сохраняет его после завершения проверок. */
static void run_baseline(const InsightAiAutomatic *job, GKeyFile *report, Revision *baseline,
	InsightAiRegression *regression, GCancellable *cancel, GError **error)
{
	insight_ai_control_event(job->control, "Opened the saved project revision", job->base);
	insight_ai_automatic_evaluate(job, baseline->tip, &baseline->trial, NULL, cancel);
	if (job->regression && insight_ai_control_checkpoint(job->control, baseline->tip, cancel))
	{
		regression->path = job->fixed_regression_path ? g_strdup(job->fixed_regression_path) :
			g_strdup_printf("insight_regression_%.8s.py", job->id);
		regression->text = prove_regression(job, baseline, regression->path, cancel, error);
	}
	if (regression->text)
	{
		g_key_file_set_string(report, "run", "regression-path", regression->path);
		g_key_file_set_string(report, "run", "regression-source", regression->text);
	}
	if (insight_ai_control_checkpoint(job->control, baseline->tip, cancel))
		insight_ai_automatic_measure(job, &baseline->trial, NULL, cancel);
}

/* EN: Reinstate a pending candidate from report if it was saved before an interruption.
 * RU: Восстанавливает незавершённую попытку report, если она была записана перед прерыванием. */
static Revision *pending_candidate(const InsightAiAutomatic *job, GKeyFile *report, GError **error)
{
	gchar *id = g_key_file_get_string(report, "run", "pending-id", NULL);
	if (!id)
		return NULL;
	gchar *tip = g_key_file_get_string(report, "run", "pending-tip", NULL);
	gchar *current = insight_experiment_id_valid(id) ? insight_experiment_tip(job->directory, id) : NULL;
	Revision *candidate = current && !g_strcmp0(current, tip) ? new_revision(job->directory, g_strdup(id), tip) : NULL;
	if (candidate)
		candidate->review = TRUE;
	else
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "The pending experiment branch has changed.");
	g_free(current);
	g_free(tip);
	g_free(id);
	return candidate;
}

/* EN: Save work checkpoints after each finished trial and before checking a newly committed candidate.
 * RU: Сохраняет контрольные точки после завершённых попыток и перед проверкой нового коммита кандидата. */
static gboolean execute_trials(const InsightAiAutomatic *job, GKeyFile *report, GPtrArray *revisions,
	gint *chosen, InsightAiRegression *regression, GCancellable *cancel, GError **error, gchar **message)
{
	Revision *last = revisions->pdata[revisions->len - 1];
	Revision *working = *chosen >= 0 ? revisions->pdata[*chosen] : last;
	for (guint n = revisions->len; n <= job->attempts && !*error &&
		insight_ai_control_checkpoint(job->control, working->tip, cancel); n++)
	{
		GString *evidence = g_string_new(NULL);
		gchar *summary = g_key_file_get_string(report, "run", "pending-summary", NULL);
		Revision *candidate = pending_candidate(job, report, error);
		if (!candidate && !*error)
		{
			InsightAiAnswer *answer = insight_ai_automatic_ask_patch(job, working->files, working->id, working->tip,
				&working->trial, &last->trial, regression->text ? regression->path : NULL, evidence, cancel, error);
			if (answer && answer->files && answer->files->len && !g_cancellable_is_cancelled(cancel))
			{
				gchar *rejection = insight_ai_automatic_path_rejection(job, answer->files);
				if (rejection)
				{
					candidate = new_revision(job->directory, g_strdup(working->id), working->tip);
					if (candidate)
					{
						candidate->trial.log = g_string_new(rejection);
						candidate->trial.build = candidate->trial.test = candidate->trial.debug =
							candidate->trial.regression = candidate->trial.benchmark = STEP_SKIPPED;
					}
					insight_ai_control_event(job->control, "Rejected a candidate by project rules", rejection);
					g_free(rejection);
				}
				else
				{
					insight_ai_control_event(job->control, "Saving the proposed changes in an experiment", answer->explanation);
					candidate = save_candidate(job, working, n, answer, regression->text ? regression : NULL, error);
					g_free(summary);
					summary = g_strdup(answer->explanation);
				}
			}
			else if (answer)
				*message = g_strdup(answer->explanation);
			insight_ai_answer_free(answer);
		}
		if (candidate)
		{
			Revision *best = *chosen >= 0 ? revisions->pdata[*chosen] : NULL;
			if (candidate->review)
			{
				g_key_file_set_string(report, "run", "pending-id", candidate->id);
				g_key_file_set_string(report, "run", "pending-tip", candidate->tip);
				g_key_file_set_string(report, "run", "pending-summary", summary ? summary : "");
				save_checkpoint(job, report, revisions->len, *chosen, FALSE, cancel, NULL);
				insight_ai_automatic_evaluate(job, candidate->tip, &candidate->trial,
					regression->text ? regression : NULL, cancel);
				if (insight_ai_control_checkpoint(job->control, candidate->tip, cancel))
				{
					candidate->reference = best ? g_strdup(best->tip) : NULL;
					insight_ai_automatic_measure(job, &candidate->trial, best ? &best->trial : NULL, cancel);
				}
				if (candidate->trial.passed && best && *job->benchmark && !improves(job, candidate, best))
					g_string_append_printf(candidate->trial.log, "\nRequired timing gain: %u%%.\n", job->minimum_gain);
			}
			if (g_cancellable_is_cancelled(cancel))
			{
				insight_ai_automatic_remove_checkout(job->directory, &candidate->trial.copy);
				free_revision(candidate);
			}
			else
			{
				g_ptr_array_add(revisions, candidate);
				record_trial(report, candidate, n, evidence->str, summary);
				last = candidate;
				if (improves(job, candidate, best))
				{
					*chosen = (gint)n;
					insight_ai_control_event(job->control, "Selected the verified candidate", candidate->tip);
				}
				working = *chosen >= 0 ? revisions->pdata[*chosen] : candidate;
				const gchar *keys[] = {"pending-id", "pending-tip", "pending-summary"};
				for (guint k = 0; k < G_N_ELEMENTS(keys); k++)
					g_key_file_remove_key(report, "run", keys[k], NULL);
				save_checkpoint(job, report, revisions->len, *chosen, FALSE, cancel, NULL);
			}
		}
		g_free(summary);
		g_string_free(evidence, TRUE);
		if (!candidate || (*chosen == (gint)n && !*job->benchmark))
			break;
	}
	return !g_cancellable_is_cancelled(cancel) && !*error;
}

/* EN: Execute data's saved or new run in task, retaining completed results. object is unused.
 * RU: Выполняет новый или сохранённый запуск data в task и сохраняет результаты. object не используется. */
void insight_ai_automatic_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	const InsightAiAutomatic *job = data;
	gchar *slot = reserve_run(job);
	if (!slot || !checkpoint_current(job))
	{
		if (slot)
			release_run(slot);
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED,
			"The automatic run is already active or the checkpoint changed.");
		return;
	}
	GKeyFile *report = job->checkpoint ? g_key_file_ref(job->checkpoint) : g_key_file_new();
	gint chosen = -1;
	GError *error = NULL;
	gchar *message = NULL;
	GPtrArray *revisions = g_ptr_array_new_with_free_func(free_revision);
	InsightAiRegression regression = {NULL, NULL};
	gboolean ready = !job->checkpoint || restore_trials(job, report, revisions, &chosen);
	if (!ready)
	{
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "An experiment branch changed after the checkpoint.");
		g_ptr_array_unref(revisions);
		g_key_file_unref(report);
		release_run(slot);
		return;
	}
	if (!job->checkpoint)
	{
		record_inputs(job, report);
		save_checkpoint(job, report, 0, -1, FALSE, cancel, NULL);
	}
	if (!g_key_file_has_key(report, "run", "environment-sha", NULL))
		record_environment(job, report, cancel);
	else if (!g_cancellable_is_cancelled(cancel))
		check_resumed_environment(job, report, cancel);
	if (!revisions->len)
	{
		Revision *baseline = new_revision(job->directory, g_strdup(job->id), job->base);
		if (baseline)
		{
			run_baseline(job, report, baseline, &regression, cancel, &error);
			if (g_cancellable_is_cancelled(cancel))
			{
				insight_ai_automatic_remove_checkout(job->directory, &baseline->trial.copy);
				free_revision(baseline);
			}
			else
			{
				g_ptr_array_add(revisions, baseline);
				record_trial(report, baseline, 0, NULL, NULL);
				chosen = improves(job, baseline, NULL) ? 0 : -1;
				save_checkpoint(job, report, revisions->len, chosen, FALSE, cancel, NULL);
			}
		}
		else
			g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not open the saved project snapshot.");
	}
	else
	{
		regression.path = g_key_file_get_string(report, "run", "regression-path", NULL);
		regression.text = g_key_file_get_string(report, "run", "regression-source", NULL);
		insight_ai_control_event(job->control, "Resumed the saved automatic checkpoint", NULL);
		if (chosen >= 0 && *job->benchmark && !g_cancellable_is_cancelled(cancel))
		{
			Revision *best = revisions->pdata[chosen];
			InsightAiTrial fresh = {0};
			insight_ai_automatic_evaluate(job, best->tip, &fresh, chosen && regression.text ? &regression : NULL, cancel);
			best->trial.copy = fresh.copy;
			g_clear_pointer(&fresh.profile, g_free);
			if (fresh.log)
				g_string_free(fresh.log, TRUE);
			if (!fresh.passed && !g_cancellable_is_cancelled(cancel))
				g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "The saved benchmark reference no longer passes its checks.");
		}
	}
	gboolean finished = revisions->len && execute_trials(job, report, revisions, &chosen, &regression, cancel, &error, &message);
	insight_ai_control_event(job->control, g_cancellable_is_cancelled(cancel) ? "Automatic experiment stopped" :
		"Automatic experiment finished", error ? error->message : NULL);
	gboolean saved = save_checkpoint(job, report, revisions->len, chosen, finished, cancel, error ? error->message : message);
	for (guint n = 0; n < revisions->len; n++)
	{
		Revision *revision = revisions->pdata[n];
		insight_ai_automatic_remove_checkout(job->directory, &revision->trial.copy);
	}
	g_ptr_array_unref(revisions);
	g_key_file_unref(report);
	g_free((gchar *)regression.path);
	g_free((gchar *)regression.text);
	g_free(message);
	g_clear_error(&error);
	release_run(slot);
	if (saved)
		g_task_return_boolean(task, TRUE);
	else
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not save the automatic report.");
}
