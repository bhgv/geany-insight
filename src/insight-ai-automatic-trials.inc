/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Execute and record isolated AI candidate trials, including resume and sibling candidates.
 * RU: Выполняет и сохраняет отдельные проверки кандидатов ИИ с возобновлением и соседними ветками. */

/* EN: Save work checkpoints after each finished trial and before checking a newly committed candidate.
 * RU: Сохраняет контрольные точки после завершённых попыток и перед проверкой нового коммита кандидата. */
static gboolean execute_trials(const InsightAiAutomatic *job, GKeyFile *report, GPtrArray *revisions,
	gint *chosen, InsightAiRegression *regression, GCancellable *cancel, GError **error, gchar **message)
{
	Revision *last = revisions->pdata[revisions->len - 1];
	Revision *working = job->independent_candidates ? revisions->pdata[0] :
		(*chosen >= 0 ? revisions->pdata[*chosen] : last);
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
				if (!job->independent_candidates)
					working = *chosen >= 0 ? revisions->pdata[*chosen] : candidate;
				const gchar *keys[] = {"pending-id", "pending-tip", "pending-summary"};
				for (guint k = 0; k < G_N_ELEMENTS(keys); k++)
					g_key_file_remove_key(report, "run", keys[k], NULL);
				save_checkpoint(job, report, revisions->len, *chosen, FALSE, cancel, NULL);
			}
		}
		g_free(summary);
		g_string_free(evidence, TRUE);
		if (!candidate || (!job->independent_candidates && *chosen == (gint)n && !*job->benchmark))
			break;
	}
	return !g_cancellable_is_cancelled(cancel) && !*error;
}
