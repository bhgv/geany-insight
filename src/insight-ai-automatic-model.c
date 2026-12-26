/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Request bounded debugger steps, a reproducer and guarded source changes from the selected model.
 * RU: Запрашивает ограниченные шаги отладки, воспроизведение и правки у выбранной модели. */
#include "geany.h"
#include "insight-ai-automatic-model.h"
#include "insight-ai-workspace.h"
#include <string.h>

/* EN: Append at most limit bytes of UTF-8 value to text without splitting a character.
 * RU: Добавляет к text до limit байт UTF-8 value, сохраняя целые символы. */
void insight_ai_automatic_excerpt(GString *text, const gchar *value, gsize limit)
{
	if (!value)
		return;
	const gchar *end = value + MIN(strlen(value), limit);
	while ((*end & 0xC0) == 0x80)
		end--;
	g_string_append_len(text, value, end - value);
}

/* EN: Return a short, validated model observation from operation. first requires a source breakpoint.
 * RU: Возвращает допустимое наблюдение модели из operation. first требует исходную точку останова. */
static InsightAiObservation *decode_observation(const gchar *operation, gboolean first)
{
	GKeyFile *action = g_key_file_new();
	InsightAiObservation *point = NULL;
	if (g_key_file_load_from_data(action, operation, -1, G_KEY_FILE_NONE, NULL))
	{
		gchar *kind = g_key_file_get_string(action, "action", "kind", NULL);
		gchar *path = g_key_file_get_string(action, "action", "path", NULL);
		gchar *step = g_key_file_get_string(action, "action", "step", NULL);
		gint line = g_key_file_get_integer(action, "action", "line", NULL);
		gint thread = g_key_file_get_integer(action, "action", "thread", NULL);
		gint frame = g_key_file_get_integer(action, "action", "frame", NULL);
		gchar *variable = g_key_file_get_string(action, "action", "variable", NULL);
		gboolean location = path && *path ? line > 0 && line <= 2000000 : !first && line == 0;
		gboolean valid_step = !g_strcmp0(step, "inspect") || !g_strcmp0(step, "next") ||
			!g_strcmp0(step, "step") || !g_strcmp0(step, "finish") || !g_strcmp0(step, "continue");
		gboolean valid_variable = !variable || g_regex_match_simple(
			"^(?:[a-zA-Z_][a-zA-Z0-9_]{0,62})?$", variable, 0, 0);
		if (!g_strcmp0(kind, "debugger-probe") && location && valid_step && valid_variable &&
			thread >= 0 && thread <= 65535 && frame >= 0 && frame <= 64)
		{
			point = g_new0(InsightAiObservation, 1);
			point->path = path && *path ? g_steal_pointer(&path) : NULL;
			point->step = g_steal_pointer(&step);
			point->variable = g_steal_pointer(&variable);
			point->line = (guint)line;
			point->thread = (guint)thread;
			point->frame = (guint)frame;
		}
		g_free(variable);
		g_free(step);
		g_free(path);
		g_free(kind);
	}
	g_key_file_unref(action);
	return point;
}

/* EN: Create the model request for job using its workspace and evidence context.
 * RU: Создаёт запрос модели job по workspace и контексту context. */
static InsightAiRequest request_for(const InsightAiAutomatic *job, const gchar *workspace, const gchar *context)
{
	return (InsightAiRequest){.endpoint = job->endpoint, .model = job->model, .key = job->key,
		.question = job->question, .context = context, .location = job->location,
		.attachments = job->attachments, .source_files = TRUE, .workspace = workspace,
		.provider = job->provider, .context_tokens = job->context_tokens};
}

/* EN: Ask the model for one minimal Python test file at path on the saved root/id in job.
 * initial supplies prior output; cancel stops the request. Return test text or set error.
 * RU: Просит у модели один минимальный тест Python в path на снимке root/id из job.
 * initial содержит прежний вывод; cancel отменяет запрос. Возвращает текст либо error. */
gchar *insight_ai_automatic_ask_regression(const InsightAiAutomatic *job, const gchar *root,
	const gchar *id, const gchar *path, const InsightAiTrial *initial, GCancellable *cancel, GError **error)
{
	gchar *workspace = insight_ai_workspace_experiment_disk(root, job->directory, id, error);
	if (!workspace)
		return NULL;
	GString *context = g_string_new("Generate only a minimal regression test before changing any production source. ");
	g_string_append_printf(context, "Return one Python file at %s. Define a function check() (no parameters) using only "
		"the Python standard library. The failure must be an AssertionError, with a meaningful message. "
		"The runner will call check() from the configured working directory before and after the fix. "
		"For an executable behavior use subprocess with a fixed argv. Preserve task semantics.\n"
		"Configured build: %s\nConfigured test: %s\nEntry: %s\nArguments: %s\n",
		path, job->build, job->test, job->executable, job->argument_text);
	insight_ai_automatic_excerpt(context, job->context, 8000);
	insight_ai_automatic_excerpt(context, initial->log->str, 40000);
	InsightAiRequest request = request_for(job, workspace, context->str);
	InsightAiAnswer *answer = insight_ai_request(job->python, job->helper, &request, cancel, error);
	gchar *text = NULL;
	if (answer)
	{
		if (answer->files && answer->files->len == 1)
		{
			const InsightAiFile *file = answer->files->pdata[0];
			gsize bytes;
			const gchar *body = g_bytes_get_data(file->data, &bytes);
			if (!g_strcmp0(file->name, path) && !file->base_sha256 && body && bytes > 0 && bytes <= 32 * 1024)
				text = g_strndup(body, bytes);
		}
		if (!text)
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
				"The model did not return the requested regression test.");
	}
	insight_ai_answer_free(answer);
	g_string_free(context, TRUE);
	g_free(workspace);
	return text;
}

/* EN: Ask for a patch from root/id at commit using trial and latest rejected evidence in job.
 * regression_path is frozen for the run, evidence captures observations, cancel stops work.
 * RU: Запрашивает правку root/id на commit по trial и последней отклонённой версии.
 * regression_path зафиксирован; evidence хранит наблюдения. cancel останавливает работу. */
InsightAiAnswer *insight_ai_automatic_ask_patch(const InsightAiAutomatic *job, const gchar *root, const gchar *id,
	const gchar *commit, const InsightAiTrial *trial, const InsightAiTrial *rejected, const gchar *regression_path,
	GString *evidence, GCancellable *cancel, GError **error)
{
	gchar *workspace = insight_ai_workspace_experiment_disk(root, job->directory, id, error);
	if (!workspace)
		return NULL;
	GString *context = g_string_new("Task runs in a private local development experiment. Propose one source plan. "
		"Preserve behavior checked by existing tests and keep measurements representative.\n\n");
	if (regression_path)
		g_string_append_printf(context, "Do not replace %s. It is the fixed regression test for this run. "
			"Return no more than 15 production files.\n", regression_path);
	insight_ai_automatic_excerpt(context, job->context, 5000);
	g_string_append_printf(context, "\nCurrent source revision %s. Build %d, debugger %d, tests %d, regression %d.\n",
		commit, trial->build, trial->debug, trial->test, trial->regression);
	if (trial->median)
		g_string_append_printf(context, "Current benchmark median: %" G_GINT64_FORMAT " microseconds.\n", trial->median);
	insight_ai_automatic_excerpt(context, trial->log->str, 16000);
	if (trial->profile)
	{
		g_string_append(context, "\nCPU and peak allocation profile of the same workload:\n");
		insight_ai_automatic_excerpt(context, trial->profile, 7000);
	}
	if (rejected && rejected != trial)
	{
		g_string_append_printf(context, "\nPrevious candidate was rejected. Its median: %" G_GINT64_FORMAT
			" microseconds.\n", rejected->median);
		insight_ai_automatic_excerpt(context, rejected->log->str, 4000);
	}
	if (job->rules)
	{
		g_string_append(context, "\nProject owner rules for this task:\n");
		insight_ai_automatic_excerpt(context, job->rules, 8000);
	}
	gsize original = context->len;
	GPtrArray *points = g_ptr_array_new_with_free_func(insight_ai_observation_free);
	InsightAiRequest request = request_for(job, workspace, context->str);
	InsightAiAnswer *answer = NULL;
	while (insight_ai_control_checkpoint(job->control, commit, cancel))
	{
		gboolean probe = *job->executable && trial->debug != STEP_SKIPPED && trial->debug != STEP_STOPPED &&
			points->len < INSIGHT_AI_MAX_OBSERVATIONS;
		insight_ai_control_event(job->control, "Asking the model to analyze the evidence", NULL);
		answer = insight_ai_request_with_probe(job->python, job->helper, &request, probe, cancel, error);
		if (!answer || !answer->operation || !probe)
			break;

		InsightAiObservation *point = decode_observation(answer->operation, points->len == 0);
		if (point)
			insight_ai_control_event(job->control, "The model requested a debugger observation", answer->explanation);
		insight_ai_answer_free(answer);
		answer = NULL;
		if (!point)
		{
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid debugger observation.");
			break;
		}
		gchar *description = point->path ? g_strdup_printf("%s:%u · %s", point->path, point->line, point->step) :
			g_strdup_printf("%s · frame %u", point->step, point->frame);
		insight_ai_control_event(job->control, "Observing the saved revision in the debugger", description);
		g_free(description);
		g_ptr_array_add(points, point);
		gchar *log = insight_ai_automatic_probe(job, commit, points, cancel);
		g_string_truncate(context, original);
		g_string_append(context, "\nDebugger output from the ordered observation sequence:\n");
		insight_ai_automatic_excerpt(context, log, 21000);
		g_string_truncate(evidence, 0);
		insight_ai_automatic_excerpt(evidence, log, 23000);
		g_free(log);
		request.context = context->str;
	}
	g_ptr_array_unref(points);
	g_string_free(context, TRUE);
	g_free(workspace);
	return answer;
}
