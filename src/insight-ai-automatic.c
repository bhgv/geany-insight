/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Iterate on automatic assistant trials while retaining the best verified Git revision.
 * RU: Проводит попытки автоматического помощника, сохраняя лучшую проверенную версию Git. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include "insight-ai-experiment.h"
#include "insight-ai-workspace.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include "../insight/desktop/ai_client.h"
#include <glib/gstdio.h>
#include <string.h>

typedef struct
{
	gchar *id, *tip, *files;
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
	g_free(job->benchmark);
	g_free(job->executable);
	g_free(job->argument_text);
	g_strfreev(job->arguments);
	g_free(job);
}

/* EN: Release data's revision metadata and captured checks.
 * RU: Освобождает данные версии data и вывод проверок. */
static void free_revision(gpointer data)
{
	Revision *revision = data;
	g_free(revision->id);
	g_free(revision->tip);
	g_free(revision->files);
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

/* EN: Append at most limit bytes of UTF-8 value to text without splitting a character.
 * RU: Добавляет к text до limit байт UTF-8 value, сохраняя целые символы. */
static void append_excerpt(GString *text, const gchar *value, gsize limit)
{
	if (!value)
		return;
	const gchar *end = value + MIN(strlen(value), limit);
	while ((*end & 0xC0) == 0x80)
		end--;
	g_string_append_len(text, value, end - value);
}

/* EN: Read a normalized observation from answer. Run it at revision from job via cancel and return its log.
 * RU: Читает наблюдение из answer, выполняет его на revision из job с cancel и возвращает вывод. */
static gchar *get_probe(const InsightAiAutomatic *job, const Revision *revision, const InsightAiAnswer *answer,
	GCancellable *cancel)
{
	GKeyFile *action = g_key_file_new();
	gchar *log = NULL;
	if (g_key_file_load_from_data(action, answer->operation, -1, G_KEY_FILE_NONE, NULL))
	{
		gchar *kind = g_key_file_get_string(action, "action", "kind", NULL);
		gchar *path = g_key_file_get_string(action, "action", "path", NULL);
		gint line = g_key_file_get_integer(action, "action", "line", NULL);
		gchar *step = g_key_file_get_string(action, "action", "step", NULL);
		if (!g_strcmp0(kind, "debugger-probe") && path && line > 0 && line <= 2000000 &&
			(!g_strcmp0(step, "inspect") || !g_strcmp0(step, "next") ||
			 !g_strcmp0(step, "step") || !g_strcmp0(step, "finish")))
			log = insight_ai_automatic_probe(job, revision->tip, path, (guint)line, step, cancel);
		g_free(step);
		g_free(path);
		g_free(kind);
	}
	g_key_file_unref(action);
	return log;
}

/* EN: Ask for edits against revision in job using timed evidence and recent rejected trial last.
 * evidence retains any extra GDB observation sent to the model. Return an answer or error; cancel stops work.
 * RU: Запрашивает правки revision из job по результатам и последней отклонённой версии last.
 * evidence хранит дополнительное наблюдение GDB. Возвращает ответ либо error; cancel отменяет работу. */
static InsightAiAnswer *request_trial(const InsightAiAutomatic *job, const Revision *revision,
	const Revision *last, GString *evidence, GCancellable *cancel, GError **error)
{
	gchar *workspace = insight_ai_workspace_experiment_disk(revision->files, job->directory, revision->id, error);
	if (!workspace)
		return NULL;
	GString *context = g_string_new("Task runs in a private local development experiment. "
		"Propose one source plan. Preserve the behavior checked by the existing tests. "
		"Do not change tests or measurements to produce a misleading result.\n\n");
	append_excerpt(context, job->context, 8000);
	g_string_append_printf(context, "\n\nCurrent source revision %s. Build %d, GDB %d, tests %d.\n", revision->tip,
		revision->trial.build, revision->trial.debug, revision->trial.test);
	if (revision->trial.median)
		g_string_append_printf(context, "Current benchmark median: %" G_GINT64_FORMAT " microseconds.\n",
			revision->trial.median);
	append_excerpt(context, revision->trial.log->str, 31000);
	if (last && last != revision)
	{
		g_string_append_printf(context, "\nPrevious candidate %s was rejected. Its median: %" G_GINT64_FORMAT
			" microseconds.\n", last->tip, last->trial.median);
		append_excerpt(context, last->trial.log->str, 8000);
	}
	InsightAiRequest request = {.endpoint = job->endpoint, .model = job->model, .key = job->key,
		.question = job->question, .context = context->str, .location = job->location,
		.attachments = job->attachments, .source_files = TRUE, .workspace = workspace};
	gboolean probe = *job->executable && revision->trial.debug >= 0;
	InsightAiAnswer *answer = insight_ai_request_with_probe(job->python, job->helper, &request, probe, cancel, error);
	if (probe && answer && answer->operation && !g_cancellable_is_cancelled(cancel))
	{
		gchar *log = get_probe(job, revision, answer, cancel);
		insight_ai_answer_free(answer);
		answer = NULL;
		if (log)
		{
			g_string_append(context, "\nAdditional GDB output on the same revision:\n");
			append_excerpt(context, log, 12000);
			append_excerpt(evidence, log, 18000);
			g_free(log);
			request.context = context->str;
			answer = insight_ai_request(job->python, job->helper, &request, cancel, error);
		}
		else
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid debugger observation.");
	}
	g_string_free(context, TRUE);
	g_free(workspace);
	return answer;
}

/* EN: Return whether candidate is verified and improves best for job. A 3% margin avoids selecting timing noise.
 * RU: Проверяет, подтверждён ли candidate и лучше ли он best для job. Порог 3% отсеивает шум замеров. */
static gboolean improves(const InsightAiAutomatic *job, const Revision *candidate, const Revision *best)
{
	if (!candidate->trial.passed || (*job->benchmark && candidate->trial.median <= 0))
		return FALSE;
	if (!best || !*job->benchmark)
		return TRUE;
	gint64 margin = MAX(1, best->trial.median * 3 / 100);
	return candidate->trial.median <= best->trial.median - margin;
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
	g_key_file_set_int64(report, group, "median", revision->trial.median);
	for (guint i = 0; i < G_N_ELEMENTS(revision->trial.samples); i++)
	{
		gchar *sample = g_strdup_printf("sample-%u", i);
		g_key_file_set_int64(report, group, sample, revision->trial.samples[i]);
		g_free(sample);
	}
	GString *log = g_string_new(NULL);
	if (summary)
	{
		append_excerpt(log, summary, 8000);
		g_string_append(log, "\n\n");
	}
	append_excerpt(log, evidence, 18000);
	g_string_append(log, revision->trial.log->str);
	g_key_file_set_string(report, group, "log", log->str);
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
	g_key_file_set_string(report, "run", "benchmark", job->benchmark);
	g_key_file_set_string(report, "run", "executable", job->executable);
	g_key_file_set_string(report, "run", "arguments", job->argument_text);
	g_key_file_set_integer(report, "run", "timeout", job->timeout);
	g_key_file_set_integer(report, "run", "attempts", job->attempts);
}

/* EN: Build a fresh candidate n from parent in job and save answer. Return candidate or set error.
 * RU: Создаёт новую попытку n от parent из job и записывает answer. Возвращает её либо задаёт error. */
static Revision *save_candidate(const InsightAiAutomatic *job, const Revision *parent, guint n,
	const InsightAiAnswer *answer, GError **error)
{
	gchar *name = g_strdup_printf(insight_tr("Automatic AI · attempt %u"), n);
	Revision *candidate = new_revision(job->directory,
		insight_experiment_create_from(job->directory, name, parent->tip, job->base), parent->tip);
	g_free(name);
	if (!candidate)
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not create an automatic AI candidate.");
		return NULL;
	}
	gboolean ok = insight_ai_experiment_apply_background(job->directory, candidate->id, candidate->files,
		parent->tip, job->base, job->question, answer->explanation, answer->files, error);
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

/* EN: Execute job data through automatic checks and edits for task. cancel interrupts the current step.
 * object is unused. Return success when the journal was saved, including partial results on cancellation.
 * RU: Выполняет проверки и правки из data для task. cancel прерывает текущий этап; object не используется.
 * Возвращает успех сохранения журнала, включая частичный результат при отмене. */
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
	insight_ai_automatic_evaluate(job, baseline->tip, &baseline->trial, cancel);
	record_trial(report, baseline, 0, NULL, NULL);
	gint chosen = improves(job, baseline, NULL) ? 0 : -1;
	Revision *working = baseline;
	Revision *last = baseline;
	GError *error = NULL;
	gchar *message = NULL;
	for (guint n = 1; n <= job->attempts && !g_cancellable_is_cancelled(cancel); n++)
	{
		GString *evidence = g_string_new(NULL);
		InsightAiAnswer *answer = request_trial(job, working, last, evidence, cancel, &error);
		if (answer && answer->files && answer->files->len && !g_cancellable_is_cancelled(cancel))
		{
			Revision *candidate = save_candidate(job, working, n, answer, &error);
			if (candidate)
			{
				g_ptr_array_add(revisions, candidate);
				insight_ai_automatic_evaluate(job, candidate->tip, &candidate->trial, cancel);
				record_trial(report, candidate, n, evidence->str, answer->explanation);
				last = candidate;
				Revision *best = chosen >= 0 ? revisions->pdata[chosen] : NULL;
				if (!g_cancellable_is_cancelled(cancel) && improves(job, candidate, best))
					chosen = (gint)n;
				working = chosen >= 0 ? revisions->pdata[chosen] : candidate;
			}
		}
		else if (answer)
			message = g_strdup(answer->explanation);
		insight_ai_answer_free(answer);
		g_string_free(evidence, TRUE);
		if (error || message || (chosen == (gint)n && !*job->benchmark))
			break;
	}
	g_key_file_set_integer(report, "run", "count", revisions->len);
	g_key_file_set_integer(report, "run", "selected", chosen);
	g_key_file_set_boolean(report, "run", "cancelled", g_cancellable_is_cancelled(cancel));
	if (error || message)
		g_key_file_set_string(report, "run", "message", error ? error->message : message);
	gboolean saved = insight_experiment_store(job->directory, "automatic-runs", job->id, report);
	g_key_file_unref(report);
	g_ptr_array_unref(revisions);
	g_clear_error(&error);
	g_free(message);
	if (saved)
		g_task_return_boolean(task, TRUE);
	else
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not save the automatic AI report.");
}
