/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Compare repetitions against saved locations and choose their search workspace.
 * RU: Сравнивает новый поиск с сохранёнными местами и выбирает область поиска. */

typedef struct
{
	gchar *path, *anchor, *digest;
	guint line;
	gboolean matched;
} SavedMatch;

/* EN: Release the match fields owned by data.
 * RU: Освобождает поля совпадения data. */
static void free_saved_match(gpointer data)
{
	SavedMatch *match = data;
	g_free(match->path);
	g_free(match->anchor);
	g_free(match->digest);
	g_free(match);
}

/* EN: Decode the bounded saved operation and return its source matches.
 * RU: Читает ограниченную запись operation и возвращает её совпадения. */
static GPtrArray *saved_matches(const gchar *operation)
{
	GPtrArray *matches = g_ptr_array_new_with_free_func(free_saved_match);
	GKeyFile *record = g_key_file_new();
	if (operation && strlen(operation) <= 65536 && g_key_file_load_from_data(record, operation, -1, 0, NULL))
	{
		gint count = CLAMP(g_key_file_get_integer(record, "action", "matches", NULL), 0, RESULT_LIMIT);
		for (gint n = 0; n < count; n++)
		{
			gchar *group = g_strdup_printf("match-%d", n);
			SavedMatch *match = g_new0(SavedMatch, 1);
			match->path = g_key_file_get_string(record, group, "path", NULL);
			match->anchor = g_key_file_get_string(record, group, "anchor", NULL);
			match->digest = g_key_file_get_string(record, group, "digest", NULL);
			match->line = MAX(0, g_key_file_get_integer(record, group, "line", NULL));
			if (match->path && match->line && valid_digest(match->digest))
				g_ptr_array_add(matches, match);
			else
				free_saved_match(match);
			g_free(group);
		}
	}
	g_key_file_unref(record);
	return matches;
}

/* EN: Match current against baseline in view's row. all disambiguates repeated anchors.
 * RU: Сопоставляет current с baseline в строке row дерева view. all отличает повторные совпадения. */
static void compare_match(SearchResults *view, GPtrArray *baseline, GPtrArray *all,
	const SavedMatch *current, GtkTreeIter *row)
{
	SavedMatch *exact = NULL, *near = NULL, *any = NULL;
	guint local = 0, global = 0, peers = 0;
	if (valid_digest(current->anchor))
		for (guint n = 0; n < all->len; n++)
		{
			SavedMatch *other = all->pdata[n];
			peers += !g_strcmp0(current->anchor, other->anchor);
		}
	for (guint n = 0; n < baseline->len; n++)
	{
		SavedMatch *old = baseline->pdata[n];
		if (old->matched)
			continue;
		gboolean same_path = !g_strcmp0(old->path, current->path);
		gboolean same_anchor = valid_digest(current->anchor) && !g_strcmp0(old->anchor, current->anchor);
		if (same_path && old->line == current->line &&
			(same_anchor || !g_strcmp0(old->digest, current->digest)))
			exact = old;
		if (same_anchor)
		{
			any = old;
			global++;
			if (same_path)
			{
				near = old;
				local++;
			}
		}
	}
	SavedMatch *old = exact ? exact : global == 1 && peers == 1 ? any : local == 1 && peers == 1 ? near : NULL;
	gchar *status;
	if (!old)
		status = g_strdup(insight_tr("New match"));
	else
	{
		old->matched = TRUE;
		status = exact ? NULL : g_strdup_printf(insight_tr("Moved from %s:%u"), old->path, old->line);
	}
	gtk_tree_store_set(view->rows, row, RESULT_CHANGE, status, -1);
	g_free(status);
}

/* EN: Mark new, removed and relocated locations in view using its saved baseline.
 * RU: Отмечает в view новые, исчезнувшие и перемещённые места по сохранённому поиску. */
static void compare_search_results(SearchResults *view)
{
	GPtrArray *baseline = saved_matches(view->baseline);
	GPtrArray *current = saved_matches(view->operation);
	GtkTreeModel *model = GTK_TREE_MODEL(view->rows);
	GtkTreeIter parent, row;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &parent); have;
		have = gtk_tree_model_iter_next(model, &parent))
	{
		for (gboolean child = gtk_tree_model_iter_children(model, &row, &parent); child;
			child = gtk_tree_model_iter_next(model, &row))
		{
			SavedMatch item = {0};
			gtk_tree_model_get(model, &row, RESULT_PATH, &item.path, RESULT_ANCHOR, &item.anchor,
				RESULT_DIGEST, &item.digest, RESULT_LINE, &item.line, -1);
			compare_match(view, baseline, current, &item, &row);
			g_free(item.path);
			g_free(item.anchor);
			g_free(item.digest);
		}
	}
	for (guint n = 0; n < baseline->len; n++)
	{
		SavedMatch *item = baseline->pdata[n];
		if (!item->matched)
		{
			gchar *location = g_strdup_printf("%s:%u", item->path, item->line);
			gtk_tree_store_insert_with_values(view->rows, NULL, NULL, -1, RESULT_PATH, location,
				RESULT_CHANGE, insight_tr("Removed match"), -1);
			g_free(location);
		}
	}
	g_ptr_array_unref(baseline);
	g_ptr_array_unref(current);
}

/* EN: Set panel's workspace root, optional experiment id and optional comparison baseline.
 * RU: Задаёт panel корень root, необязательный эксперимент experiment и базу сравнения baseline. */
void insight_ai_search_results_scope(GtkWidget *panel, const gchar *root, const gchar *experiment,
	const gchar *baseline)
{
	SearchResults *view = g_object_get_data(G_OBJECT(panel), "insight-search-results");
	g_free(view->root);
	g_free(view->experiment);
	g_free(view->baseline);
	view->root = g_strdup(root);
	view->experiment = g_strdup(experiment);
	view->baseline = g_strdup(baseline);
	GtkTreeView *tree = g_object_get_data(G_OBJECT(panel), "search-results-tree");
	gtk_tree_view_column_set_visible(gtk_tree_view_get_column(tree, 4), baseline != NULL);
}

/* EN: Open the pin chosen in data for a repeat against the project or a named experiment.
 * button is unused. The assistant's prompt remains editable before submission.
 * RU: Открывает закреплённый поиск из data для повтора по проекту или эксперименту.
 * button не используется. Запрос можно изменить перед отправкой. */
static void repeat_pinned(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	PinnedView *view = data;
	if (!app->project || g_strcmp0(app->project->file_name, view->project))
		return;
	GKeyFile *record = insight_experiment_load(view->directory, "pinned-searches",
		gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->combo)));
	if (!record)
		return;
	gchar *question = g_key_file_get_string(record, "search", "question", NULL);
	gchar *baseline = g_key_file_get_string(record, "search", "operation", NULL);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Repeat pinned search…"),
		GTK_WINDOW(main_widgets.window), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Open AI assistant"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-pinned-search-repeat-dialog");
	GtkWidget *combo = gtk_combo_box_text_new();
	gtk_widget_set_name(combo, "insight-pinned-search-scope");
	gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo), "project", insight_tr("Working project"));
	GPtrArray *ids = insight_experiment_records(view->directory, "experiment-records");
	for (guint n = 0; n < ids->len; n++)
	{
		const gchar *id = ids->pdata[n];
		GKeyFile *branch = insight_experiment_load(view->directory, "experiment-records", id);
		gchar *name = branch ? g_key_file_get_string(branch, "experiment", "name", NULL) : NULL;
		if (name)
			gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo), id, name);
		g_free(name);
		g_clear_pointer(&branch, g_key_file_unref);
	}
	g_ptr_array_unref(ids);
	gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
	gchar *saved_scope = g_key_file_get_string(record, "search", "experiment", NULL);
	if (saved_scope)
		gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo), saved_scope);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), combo, FALSE, FALSE, 12);
	gtk_widget_show_all(dialog);
	gint response = gtk_dialog_run(GTK_DIALOG(dialog));
	gchar *scope = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo)));
	gtk_widget_destroy(dialog);
	if (response == GTK_RESPONSE_ACCEPT && question && baseline)
		insight_ai_open_search_repeat(question, baseline, insight_experiment_id_valid(scope) ? scope : NULL);
	g_free(scope);
	g_free(saved_scope);
	g_free(question);
	g_free(baseline);
	g_key_file_unref(record);
}
