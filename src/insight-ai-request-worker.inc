/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Request one or more AI source plans from a shared editor snapshot.
 * RU: Запрашивает один или несколько вариантов исходников по одному снимку редактора. */

/* EN: Release request p, including the credential and project manifest.
 * RU: Освобождает запрос p, включая ключ подключения и список проекта. */
static void request_free(gpointer p)
{
 Request *r=p;
 if(r->key)
  memset(r->key,0,strlen(r->key));
 g_free(r->endpoint);
 g_free(r->model);
 g_free(r->key);
 g_free(r->python);
 g_free(r->helper);
 g_free(r->question);
 g_free(r->context);
 g_free(r->base);
 g_free(r->history);
 g_free(r->location);
 g_free(r->attachments);
 g_free(r->workspace);
 insight_ai_answer_free(r->answer);
 g_clear_pointer(&r->variants,g_ptr_array_unref);
 g_free(r);
}
/* EN: Send data's request in task with cancel. object is unused. Alternative requests share the same workspace.
 * RU: Отправляет запрос data из task с отменой cancel. object не используется. Варианты используют один снимок. */
static void worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	Request *r = data;
	InsightAiRequest request = {r->endpoint, r->model, r->key, r->question, r->context, r->base,
		r->history, r->location ? r->location : "", r->attachments, r->source_files, r->workspace,
		r->provider, INSIGHT_AI_CHAT, r->include_editor_help, r->context_tokens};
	if (r->variant_count > 1)
	{
		r->variants = g_ptr_array_new_with_free_func((GDestroyNotify)insight_ai_answer_free);
		GError *first_error = NULL;
		gboolean answered = FALSE;
		for (guint n = 0; n < r->variant_count && !g_cancellable_is_cancelled(cancel); n++)
		{
			gchar *prompt = g_strdup_printf("%s\n\nIndependent implementation option %u of %u. "
				"Propose one complete source plan for the original task from the supplied snapshot.",
				r->question, n + 1, r->variant_count);
			request.question = prompt;
			GError *error = NULL;
			InsightAiAnswer *answer = insight_ai_request(r->python, r->helper, &request, cancel, &error);
			answered = answered || answer != NULL;
			if (!first_error)
				first_error = g_steal_pointer(&error);
			g_clear_error(&error);
			g_ptr_array_add(r->variants, answer);
			g_free(prompt);
		}
		if (!answered && first_error)
			g_task_return_error(task, first_error);
		else
		{
			g_clear_error(&first_error);
			g_task_return_boolean(task, TRUE);
		}
		return;
	}
	GError *error = NULL;
	r->answer = insight_ai_request(r->python, r->helper, &request, cancel, &error);
	if (r->answer)
		g_task_return_boolean(task, TRUE);
	else if (error)
		g_task_return_error(task, error);
	else
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "AI request failed");
}
