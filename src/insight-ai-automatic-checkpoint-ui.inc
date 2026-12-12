/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Reopen the automatic assistant with a durable run checkpoint.
 * RU: Открывает автоматического помощника с сохранённой контрольной точкой. */

/* EN: Prepare a continuation window for project/root at id in directory with report's saved question.
 * RU: Готовит окно продолжения project/root для id из directory с запросом из report. */
void insight_ai_automatic_resume_checkpoint(const gchar *project, const gchar *root,
	const gchar *directory, const gchar *id, GKeyFile *report)
{
	gchar *current = app->project ? project_get_base_path() : NULL;
	gchar *history = app->project ? insight_project_db_history_path(app->configdir, app->project->file_name) : NULL;
	gboolean matches = app->project && !g_strcmp0(app->project->file_name, project) &&
		!g_strcmp0(current, root) && !g_strcmp0(history, directory);
	g_free(current);
	g_free(history);
	if (!matches || !insight_experiment_id_valid(id))
		return;
	gchar *question = g_key_file_get_string(report, "run", "question", NULL);
	GtkWidget *window = open_project_assistant(INSIGHT_AI_EDIT_PROJECT, NULL, question, NULL);
	g_free(question);
	if (!window)
		return;
	Assistant *a = g_object_get_data(G_OBJECT(window), STATE);
	gtk_combo_box_set_active_id(GTK_COMBO_BOX(a->run_mode), "automatic");
	g_object_set_data_full(G_OBJECT(window), "insight-automatic-checkpoint", g_strdup(id), g_free);
	status(a, "Send the saved request to resume at the next unfinished check.");
}


/* EN: Open the AI console at commit with record's frozen checks and evidence for a new repair branch.
 * RU: Открывает консоль ИИ на commit с проверками record и evidence для новой ветки исправления. */
void insight_ai_automatic_resume_recipe(const gchar *project, const gchar *root,
	const gchar *commit, GKeyFile *record, const gchar *evidence)
{
	gchar *current = app->project ? project_get_base_path() : NULL;
	gboolean matches = app->project && !g_strcmp0(app->project->file_name, project) && !g_strcmp0(current, root);
	g_free(current);
	if (!matches || !insight_private_git_object_id(commit))
		return;
	GtkWidget *window = open_project_assistant(INSIGHT_AI_EDIT_PROJECT, evidence,
		insight_tr("Fix the reproduced regression and preserve the saved check."), NULL);
	if (!window)
		return;
	Assistant *a = g_object_get_data(G_OBJECT(window), STATE);
	gtk_combo_box_set_active_id(GTK_COMBO_BOX(a->run_mode), "automatic");
	g_object_set_data_full(G_OBJECT(window), "insight-automatic-resume", g_strdup(commit), g_free);
	g_object_set_data_full(G_OBJECT(window), "insight-automatic-saved-recipe", g_key_file_ref(record),
		(GDestroyNotify)g_key_file_unref);
	status(a, "Send the request to start a repair branch with the same checks.");
}
