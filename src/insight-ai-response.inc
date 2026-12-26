/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Publish a completed assistant turn and route experiment answers to their isolated branch.
 * RU: Публикует завершённый ответ помощника и направляет правки эксперимента в отдельную ветку. */

/* EN: Display the reply delivered in result for object, applying a source plan only in experiment mode.
 * data is unused. Failed replies restore the visible request when the input is empty.
 * RU: Показывает ответ result для object, автоматически применяя исходники только в режиме эксперимента.
 * data не используется. При сбое возвращает запрос в пустое поле ввода. */
static void done(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	Assistant *a = g_object_get_data(object, STATE);
	Request *request = g_task_get_task_data(G_TASK(result));
	GError *error = NULL;
	gboolean ok = g_task_propagate_boolean(G_TASK(result), &error);
	if (a->closed)
	{
		g_clear_error(&error);
		return;
	}
	a->busy = FALSE;
	g_clear_object(&a->cancel);
	if (!ok)
	{
		gchar *draft = insight_ai_console_prompt(a->question);
		if (!*draft)
			insight_ai_console_set_prompt(a->question, request->question);
		g_free(draft);
		status(a, error->message);
		g_clear_error(&error);
		controls(a);
		return;
	}

	if (request->variants && commit_ai_variants(a, request))
		return;
	insight_ai_answer_free(a->response);
	a->response = g_steal_pointer(&request->answer);
	AiTurn *turn = g_new0(AiTurn, 1);
	turn->question = g_strdup(request->question);
	turn->answer = answer_copy(a->response);
	if (a->turns->len >= 32)
	{
		gtk_combo_box_text_remove(GTK_COMBO_BOX_TEXT(a->turn_list), 0);
		g_ptr_array_remove_index(a->turns, 0);
	}
	g_ptr_array_add(a->turns, turn);
	gchar *short_question = g_utf8_substring(request->question, 0,
		MIN(80, g_utf8_strlen(request->question, -1)));
	gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(a->turn_list), short_question);
	g_free(short_question);
	gtk_combo_box_set_active(GTK_COMBO_BOX(a->turn_list), a->turns->len - 1);
	display_answer(a);
	if (!g_strcmp0(a->scope, "program-help"))
		insight_help_answer(request->question, a->response->explanation);
	g_string_append_printf(a->history, "\nUSER: %s\nASSISTANT: %s\n", request->question, a->response->explanation);
	if (a->history->len > 65536)
		g_string_truncate(a->history, 0);

	const gchar *message = "Answer ready. Review commands and code changes before using them.";
	if (request->location && *request->location && !a->response->has_replacement)
		message = "The model returned an explanation without a code replacement.";
	if (a->source_mode)
		message = a->response->files && a->response->files->len ? "Source files ready for review." :
			a->response->operation ? "Project analysis ready." :
			"The assistant returned an explanation without generated files.";
	status(a, message);
	controls(a);
	if (a->ai_experiment)
		commit_ai_experiment(a);
	else if (!a->search_only && a->response->operation && *a->response->operation)
		insight_ai_project_action(a->project_file, a->project_root, a->response->operation);
}
