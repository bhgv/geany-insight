/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Compare saved automatic trials, profile hotspots and immutable source differences.
 * RU: Сравнивает сохранённые попытки, горячие места профиля и снимки исходников. */

enum { PAIR_GROUP, PAIR_LABEL, PAIR_COLUMNS };
enum { PAIR_DIFF = 1, PAIR_LEFT, PAIR_RIGHT };

/* EN: Append summary, samples and profile weights for group in record to text.
 * RU: Добавляет к text итоги, замеры и веса профиля группы group из record. */
static void pair_evidence(GString *text, GKeyFile *record, const gchar *group)
{
	gchar *commit = g_key_file_get_string(record, group, "commit", NULL);
	g_string_append_printf(text, "%s · %s\n", insight_tr("Commit"), commit ? commit : "");
	g_free(commit);
	const gchar *keys[] = {"build", "gdb", "test", "regression", "benchmark"};
	const gchar *labels[] = {"Build", "Debugger", "Test", "Regression", "Benchmark"};
	for (guint n = 0; n < G_N_ELEMENTS(keys); n++)
	{
		const gchar *result = stage_result(record, group, keys[n]);
		if (!g_key_file_has_key(record, group, keys[n], NULL))
			result = insight_tr("Not run");
		else if (n == 3 && !strcmp(group, "trial-0") &&
			g_key_file_get_integer(record, group, keys[n], NULL) == 3)
			result = insight_tr("Reproduced");
		g_string_append_printf(text, "%s · %s\n", insight_tr(labels[n]), result);
	}
	gint64 median = g_key_file_get_int64(record, group, "median", NULL);
	if (median > 0)
		g_string_append_printf(text, "%s · %.1f ms\n", insight_tr("Median time"), median / 1000.0);
	show_samples(text, record, group, "sample");
	show_samples(text, record, group, "reference");
}

/* EN: Summarize timing when the trial was directly paired with peer. Return NULL for unrelated series.
 * RU: Сводит замеры trial при парном прогоне с peer. Возвращает NULL для независимых серий. */
static gchar *paired_delta(GKeyFile *record, const gchar *trial, const gchar *peer)
{
	gchar *reference = g_key_file_get_string(record, trial, "reference-commit", NULL);
	gchar *commit = g_key_file_get_string(record, peer, "commit", NULL);
	gint64 measured = g_key_file_get_int64(record, trial, "median", NULL);
	gint64 compared = g_key_file_get_int64(record, trial, "reference-median", NULL);
	gchar *result = NULL;
	if (reference && !g_strcmp0(reference, commit) && measured > 0 && compared > 0)
	{
		gchar *tip = g_key_file_get_string(record, trial, "commit", NULL);
		result = g_strdup_printf("%s · %.12s %.1f ms → %.12s %.1f ms (%+.1f%%)", insight_tr("Paired median"),
			reference, compared / 1000.0, tip ? tip : "", measured / 1000.0, (measured - compared) * 100.0 / compared);
		g_free(tip);
	}
	g_free(reference);
	g_free(commit);
	return result;
}

/* EN: Collect profile entries from group, storing each function and file's recorded weight in table.
 * RU: Собирает из group записанный вес каждой функции и файла в table. */
static void pair_profile(GKeyFile *record, const gchar *group, GHashTable *table, GHashTable *keys)
{
	gchar *profile = g_key_file_get_string(record, group, "profile", NULL);
	gchar **rows = g_strsplit(profile ? profile : "", "\n", -1);
	for (guint n = 0, count = 0; rows[n] && count < 40; n++)
	{
		gchar **fields = g_strsplit(rows[n], "\t", 6);
		if (g_strv_length(fields) == 6 && !strcmp(fields[0], "HOT"))
		{
			gchar *key = g_strdup_printf("%s · %s · %s", insight_tr(fields[1]), fields[3], fields[4]);
			const gchar *previous = g_hash_table_lookup(table, key);
			gchar *weight = previous ? g_strdup_printf("%s / %s", previous, fields[2]) : g_strdup(fields[2]);
			g_hash_table_add(keys, g_strdup(key));
			g_hash_table_replace(table, key, weight);
			count++;
		}
		g_strfreev(fields);
	}
	g_strfreev(rows);
	g_free(profile);
}

/* EN: Show the profiles of left and right groups together in box. Weights retain their profiler's units.
 * RU: Показывает профили групп left и right в box. Веса остаются в единицах профилировщика. */
static void pair_hotspots(GtkWidget *box, GKeyFile *record, const gchar *left, const gchar *right)
{
	GHashTable *keys = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	GHashTable *weights[2];
	for (guint n = 0; n < G_N_ELEMENTS(weights); n++)
	{
		weights[n] = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
		pair_profile(record, n ? right : left, weights[n], keys);
	}
	GtkListStore *rows = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
	GList *names = g_list_sort(g_hash_table_get_keys(keys), (GCompareFunc)g_strcmp0);
	for (GList *item = names; item; item = item->next)
	{
		const gchar *old = g_hash_table_lookup(weights[0], item->data);
		const gchar *now = g_hash_table_lookup(weights[1], item->data);
		gtk_list_store_insert_with_values(rows, NULL, -1, 0, item->data, 1, old ? old : "—",
			2, now ? now : "—", -1);
	}
	GtkWidget *view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(rows));
	gtk_widget_set_name(view, "insight-ai-trial-profile-comparison");
	const gchar *headers[] = {"Profile · Function · File", "First revision", "Second revision"};
	for (guint n = 0; n < G_N_ELEMENTS(headers); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view), -1, insight_tr(headers[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
	GtkWidget *label = gtk_label_new(insight_tr(names ?
		"Hotspot weights from the recorded profiles" : "No function measurements were recorded for these trials."));
	gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 4);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_size_request(scroll, -1, 140);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	g_object_unref(rows);
	g_list_free(names);
	g_hash_table_unref(weights[0]);
	g_hash_table_unref(weights[1]);
	g_hash_table_unref(keys);
}

/* EN: Add paths differing between left and right commits in report to combo. Limit the list to text candidates.
 * RU: Добавляет в combo пути между коммитами left/right из report. Ограничивает список кандидатов. */
static void pair_paths(Report *report, GtkComboBoxText *combo, const gchar *left, const gchar *right)
{
	if (!insight_private_git_object_id(left) || !insight_private_git_object_id(right))
		return;
	const gchar *argv[] = {"diff", "--no-renames", "--name-only", "-z", left, right, "--", "files", NULL};
	InsightVersionOperation *child = insight_private_git_spawn(report->directory, argv,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	GBytes *output = NULL;
	if (child && insight_version_communicate(child, NULL, NULL, &output, NULL, NULL) &&
		insight_version_status(child) == 0)
	{
		gsize size;
		const gchar *bytes = g_bytes_get_data(output, &size);
		for (gsize offset = 0, count = 0; offset < size && count < 1000; count++)
		{
			const gchar *name = bytes + offset;
			const gchar *end = memchr(name, 0, size - offset);
			if (!end)
				break;
			if (g_str_has_prefix(name, "files/") && g_utf8_validate(name, end - name, NULL))
				gtk_combo_box_text_append(combo, name, name + 6);
			offset = end - bytes + 1;
		}
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
	g_clear_pointer(&output, g_bytes_unref);
	g_clear_object(&child);
}

/* EN: Open immutable path versions from commits in report. parent owns the side-by-side diff.
 * RU: Открывает версии path из commits в report. parent владеет окном сравнения. */
static void pair_diff(Report *report, GtkWidget *parent, const gchar *path, gchar **commits)
{
	if (!path)
		return;
	gchar *left = insight_ai_change_git_show(report->directory, commits[0], path);
	gchar *right = insight_ai_change_git_show(report->directory, commits[1], path);
	if (left || right)
	{
		gchar *title = g_strdup_printf("%.12s → %.12s", commits[0], commits[1]);
		GtkWidget *window = insight_diff_show_project_history(parent, path + 6, left, right, title);
		if (window)
		{
			gtk_window_set_modal(GTK_WINDOW(window), TRUE);
			gtk_window_set_destroy_with_parent(GTK_WINDOW(window), TRUE);
		}
		g_free(title);
	}
	g_free(left);
	g_free(right);
}

/* EN: Show two groups from report using their supplied labels, with actions for either saved revision.
 * RU: Показывает две группы report с подписями labels и действиями для обеих сохранённых версий. */
static void present_pair(Report *report, const gchar **groups, gchar **labels)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Compare automatic trials"), GTK_WINDOW(report->window),
		GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_MODAL, insight_tr("Close"), GTK_RESPONSE_CLOSE,
		insight_tr("Show source diff"), PAIR_DIFF, insight_tr("Continue from first"), PAIR_LEFT,
		insight_tr("Continue from second"), PAIR_RIGHT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-automatic-pair");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 900, 520);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkWidget *columns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_box_pack_start(GTK_BOX(box), columns, FALSE, TRUE, 0);
	gchar *commits[2];
	for (guint n = 0; n < G_N_ELEMENTS(commits); n++)
	{
		commits[n] = g_key_file_get_string(report->record, groups[n], "commit", NULL);
		GString *text = g_string_new(labels[n]);
		g_string_append_c(text, '\n');
		pair_evidence(text, report->record, groups[n]);
		GtkWidget *summary = gtk_label_new(text->str);
		gtk_label_set_selectable(GTK_LABEL(summary), TRUE);
		gtk_label_set_xalign(GTK_LABEL(summary), 0);
		gtk_label_set_line_wrap(GTK_LABEL(summary), TRUE);
		gtk_box_pack_start(GTK_BOX(columns), summary, TRUE, TRUE, 8);
		g_string_free(text, TRUE);
		gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), PAIR_LEFT + n, insight_private_git_object_id(commits[n]));
	}
	gchar *delta = paired_delta(report->record, groups[1], groups[0]);
	if (!delta)
		delta = paired_delta(report->record, groups[0], groups[1]);
	GtkWidget *timing = gtk_label_new(delta ? delta : insight_tr("These revisions have no recorded head-to-head timing."));
	gtk_widget_set_name(timing, "insight-ai-automatic-pair-timing");
	gtk_box_pack_start(GTK_BOX(box), timing, FALSE, FALSE, 4);
	g_free(delta);
	pair_cases(box, report->record, groups);
	pair_hotspots(box, report->record, groups[0], groups[1]);
	GtkWidget *files = gtk_combo_box_text_new();
	gtk_box_pack_start(GTK_BOX(box), files, FALSE, FALSE, 6);
	pair_paths(report, GTK_COMBO_BOX_TEXT(files), commits[0], commits[1]);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), PAIR_DIFF, gtk_combo_box_get_active(GTK_COMBO_BOX(files)) >= 0);
	gtk_widget_show_all(dialog);
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(dialog))) == PAIR_DIFF)
		pair_diff(report, dialog, gtk_combo_box_get_active_id(GTK_COMBO_BOX(files)), commits);
	gtk_widget_destroy(dialog);
	if (response == PAIR_LEFT || response == PAIR_RIGHT)
	{
		gchar *question = g_key_file_get_string(report->record, "run", "question", NULL);
		insight_ai_automatic_resume(report->window, report->project, report->root, commits[response - PAIR_LEFT], question);
		g_free(question);
	}
	g_free(commits[0]);
	g_free(commits[1]);
}

/* EN: Compare the selected trial from data with a different saved trial chosen through button.
 * RU: Сравнивает выделенную попытку из data с другой сохранённой попыткой, выбранной через button. */
static void compare_trials(GtkButton *button, gpointer data)
{
	Report *report = data;
	GtkTreeSelection *selection = g_object_get_data(G_OBJECT(button), "trial-selection");
	GtkTreeModel *model;
	GtkTreeIter selected;
	if (!gtk_tree_selection_get_selected(selection, &model, &selected))
		return;
	gchar *label = NULL;
	gtk_tree_model_get(model, &selected, TRIAL_NAME, &label, -1);
	gchar *group = selected_trial(selection);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Choose another automatic trial"), GTK_WINDOW(report->window),
		GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_MODAL, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Compare"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-automatic-pair-chooser");
	GtkWidget *combo = gtk_combo_box_text_new();
	gtk_widget_set_name(combo, "insight-ai-automatic-pair-choices");
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), combo, FALSE, FALSE, 10);
	GtkTreeIter row;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have; have = gtk_tree_model_iter_next(model, &row))
	{
		guint index;
		gchar *name;
		gtk_tree_model_get(model, &row, TRIAL_INDEX, &index, TRIAL_NAME, &name, -1);
		gchar *other = g_strdup_printf("trial-%u", index);
		if (strcmp(other, group))
			gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo), other, name);
		g_free(other);
		g_free(name);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
	gtk_widget_show_all(dialog);
	gint response = gtk_dialog_run(GTK_DIALOG(dialog));
	gchar *other = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo)));
	gchar *other_label = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(combo));
	gtk_widget_destroy(dialog);
	if (response == GTK_RESPONSE_ACCEPT && other)
	{
		const gchar *groups[] = {other, group};
		gchar *labels[] = {other_label, label};
		present_pair(report, groups, labels);
	}
	g_free(group);
	g_free(label);
	g_free(other);
	g_free(other_label);
}
