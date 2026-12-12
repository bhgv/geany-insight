/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Read project-defined command suggestions for the automatic and manual assistant dialogs.
 * RU: Считывает команды проекта для окон автоматического и ручного помощника. */

/* EN: Read npm defaults for suggested from the local project at root using python; return an owned keyfile or NULL.
 * RU: Считывает команды npm для suggested из проекта root с помощью python. Возвращает настройки или NULL. */
static GKeyFile *npm_recipe(const gchar *python, const gchar *root, const gchar *suggested)
{
	if (!python || !*python)
		return NULL;
	gchar *helper = g_build_filename(app->datadir, "insight", "tools", "ai_project_recipe.py", NULL);
	const gchar *argv[] = {python, "-I", helper, root, suggested ? suggested : "", NULL};
	gint status = 0;
	GCancellable *cancel = g_cancellable_new();
	gchar *output = insight_ai_automatic_process(root, NULL, argv, 2, cancel, &status, NULL);
	g_object_unref(cancel);
	GKeyFile *recipe = g_key_file_new();
	if (status || !g_key_file_load_from_data(recipe, output, -1, G_KEY_FILE_NONE, NULL) ||
		!g_key_file_has_group(recipe, "recipe"))
		g_clear_pointer(&recipe, g_key_file_unref);
	g_free(output);
	g_free(helper);
	return recipe;
}
