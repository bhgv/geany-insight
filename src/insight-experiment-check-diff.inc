/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Compare diagnostic occurrences from two immutable check records.
 * RU: Сравнивает диагностики из двух неизменяемых записей проверок. */

typedef struct
{
	gchar *path, *message;
	gint line;
	gboolean matched;
} CheckDiagnostic;

enum { DIFF_KIND, DIFF_PATH, DIFF_OLD, DIFF_NEW, DIFF_MESSAGE, DIFF_COLUMNS };

/* EN: Release the path and message owned by diagnostic data.
 * RU: Освобождает путь и сообщение диагностики data. */
static void free_check_diagnostic(gpointer data)
{
	CheckDiagnostic *diagnostic = data;
	g_free(diagnostic->path);
	g_free(diagnostic->message);
	g_free(diagnostic);
}

/* EN: Read diagnostic occurrences from record using id's original run root in directory.
 * Paths and line numbers refer to the committed checkout, which may have been removed.
 * RU: Извлекает диагностики из record с исходным корнем запуска id в directory.
 * Пути и строки относятся к коммиту. Рабочая копия могла быть удалена. */
static GPtrArray *check_diagnostics(const gchar *directory, const gchar *id, GKeyFile *record)
{
	GPtrArray *items = g_ptr_array_new_with_free_func(free_check_diagnostic);
	gchar *tree = insight_experiment_worktree(directory, id, TRUE);
	gchar *root = g_build_filename(tree, "files", NULL);
	gchar *subdir = g_key_file_get_string(record, "run", "subdir", NULL);
	gchar *cwd = g_build_filename(root, subdir ? subdir : "", NULL);
	gchar *output = g_key_file_get_string(record, "run", "output", NULL);
	GRegex *regex = g_regex_new("^\\h*(?:(.+?):([1-9][0-9]*)(?::[0-9]+)?:|"
		"(.+?)\\(([1-9][0-9]*)(?:,[0-9]+)?\\):|File \"([^\"]+)\", line ([1-9][0-9]*),?)(.*)$",
		G_REGEX_OPTIMIZE, 0, NULL);
	gchar **lines = g_strsplit(output ? output : "", "\n", -1);
	for (guint n = 0; lines[n] && items->len < 1000; n++)
	{
		GMatchInfo *match = NULL;
		if (g_regex_match(regex, lines[n], 0, &match))
		{
			for (guint field = 1; field <= 5; field += 2)
			{
				gchar *path = g_match_info_fetch(match, field);
				gchar *number = g_match_info_fetch(match, field + 1);
				gint64 line = g_ascii_strtoll(number ? number : "", NULL, 10);
				gchar *absolute = path && *path ? insight_canonicalize_filename(path, cwd) : NULL;
				gchar *relative = absolute ? insight_ai_workspace_relative(root, absolute) : NULL;
				if (relative && line > 0 && line <= G_MAXINT)
				{
					CheckDiagnostic *item = g_new0(CheckDiagnostic, 1);
					item->path = g_steal_pointer(&relative);
					item->line = (gint)line;
					item->message = g_match_info_fetch(match, 7);
					g_strstrip(item->message);
					g_ptr_array_add(items, item);
				}
				g_free(relative);
				g_free(absolute);
				g_free(number);
				g_free(path);
			}
		}
		g_match_info_free(match);
	}
	g_strfreev(lines);
	g_regex_unref(regex);
	g_free(output);
	g_free(cwd);
	g_free(subdir);
	g_free(root);
	g_free(tree);
	return items;
}

/* EN: Count candidate diagnostics missing from baseline, using the saved records in directory.
 * RU: Считает диагностики candidate, которых нет в baseline, по записям из directory. */
guint insight_experiment_new_diagnostics(const gchar *directory, const gchar *baseline, const gchar *candidate)
{
	GKeyFile *before = insight_experiment_load(directory, "checks", baseline);
	GKeyFile *after = insight_experiment_load(directory, "checks", candidate);
	guint count = 0;
	if (before && after)
	{
		GPtrArray *old = check_diagnostics(directory, baseline, before);
		GPtrArray *current = check_diagnostics(directory, candidate, after);
		for (guint n = 0; n < current->len; n++)
		{
			CheckDiagnostic *item = current->pdata[n];
			gboolean matched = FALSE;
			for (guint k = 0; k < old->len; k++)
			{
				CheckDiagnostic *peer = old->pdata[k];
				if (!peer->matched && !g_strcmp0(item->path, peer->path) && !g_strcmp0(item->message, peer->message))
				{
					peer->matched = TRUE;
					matched = TRUE;
					break;
				}
			}
			count += !matched;
		}
		g_ptr_array_unref(old);
		g_ptr_array_unref(current);
	}
	g_clear_pointer(&before, g_key_file_unref);
	g_clear_pointer(&after, g_key_file_unref);
	return count;
}

/* EN: Add a comparison row to model with label and one or both diagnostics old and current.
 * RU: Добавляет в model строку с label и одной или обеими диагностиками old и current. */
static void add_check_difference(GtkListStore *model, const gchar *label,
	const CheckDiagnostic *old, const CheckDiagnostic *current)
{
	const CheckDiagnostic *display = current ? current : old;
	gchar *from = old ? g_strdup_printf("%d", old->line) : NULL;
	gchar *to = current ? g_strdup_printf("%d", current->line) : NULL;
	gtk_list_store_insert_with_values(model, NULL, -1, DIFF_KIND, insight_tr(label), DIFF_PATH, display->path,
		DIFF_OLD, from, DIFF_NEW, to, DIFF_MESSAGE, display->message, -1);
	g_free(from);
	g_free(to);
}

/* EN: Show the selected row of table at its line in commit from directory's private Git history.
 * column chooses baseline or current. The snapshot is read-only and never opens a live worktree.
 * RU: Показывает строку table из commit в закрытом Git directory.
 * column выбирает прежний или новый запуск. Снимок доступен только для чтения. */
static void show_committed_diagnostic(GtkWidget *parent, GtkTreeView *table, gint column,
	const gchar *directory, const gchar *commit)
{
	GtkTreeModel *model;
	GtkTreeIter row;
	if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(table), &model, &row))
		return;
	gchar *path, *number;
	gtk_tree_model_get(model, &row, DIFF_PATH, &path, column, &number, -1);
	if (number && commit)
	{
		gchar *entry = g_strconcat("files/", path, NULL);
		gchar *source = insight_ai_change_git_show(directory, commit, entry);
		if (source)
		{
			gchar *title = g_strdup_printf("%.12s · %s:%s", commit, path, number);
			GtkWidget *dialog = gtk_dialog_new_with_buttons(title, GTK_WINDOW(parent),
				GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
			gtk_widget_set_name(dialog, "insight-check-committed-source");
			gtk_window_set_default_size(GTK_WINDOW(dialog), 820, 540);
			GtkWidget *text = gtk_text_view_new();
			gtk_widget_set_name(text, "insight-check-source-text");
			gtk_text_view_set_monospace(GTK_TEXT_VIEW(text), TRUE);
			gtk_text_view_set_editable(GTK_TEXT_VIEW(text), FALSE);
			GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(text));
			gtk_text_buffer_set_text(buffer, source, -1);
			gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))),
				audit_scroll(text, 200), TRUE, TRUE, 0);
			GtkTextIter position;
			gint line = (gint)g_ascii_strtoll(number, NULL, 10);
			gtk_text_buffer_get_iter_at_line(buffer, &position, line - 1);
			GtkTextIter end = position;
			gtk_text_iter_forward_to_line_end(&end);
			gtk_text_buffer_select_range(buffer, &position, &end);
			gtk_widget_show_all(dialog);
			gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(text), gtk_text_buffer_get_insert(buffer), 0.1, TRUE, 0, 0.3);
			gtk_dialog_run(GTK_DIALOG(dialog));
			gtk_widget_destroy(dialog);
			g_free(title);
		}
		else
			ui_set_statusbar(TRUE, "%s", insight_tr("The committed source is unavailable."));
		g_free(entry);
		g_free(source);
	}
	g_free(path);
	g_free(number);
}

/* EN: Display diagnostic differences between baseline id/record and current id/record in view.
 * RU: Показывает в view различия диагностик между записями old_id/old_record и new_id/new_record. */
static void show_check_diff(AuditView *view, const gchar *old_id, GKeyFile *old_record,
	const gchar *new_id, GKeyFile *new_record)
{
	GPtrArray *old = check_diagnostics(view->directory, old_id, old_record);
	GPtrArray *current = check_diagnostics(view->directory, new_id, new_record);
	GtkListStore *model = gtk_list_store_new(DIFF_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING);
	guint added = 0, resolved = 0;
	for (guint n = 0; n < current->len; n++)
	{
		CheckDiagnostic *item = current->pdata[n], *peer = NULL;
		for (guint k = 0; k < old->len; k++)
		{
			CheckDiagnostic *candidate = old->pdata[k];
			if (!candidate->matched && !strcmp(candidate->path, item->path) &&
				!strcmp(candidate->message, item->message) &&
				(!peer || ABS(candidate->line - item->line) < ABS(peer->line - item->line)))
				peer = candidate;
		}
		if (peer)
			peer->matched = TRUE;
		else
			added++;
		add_check_difference(model, peer ? "Remaining diagnostic" : "New diagnostic", peer, item);
	}
	for (guint n = 0; n < old->len; n++)
	{
		CheckDiagnostic *item = old->pdata[n];
		if (!item->matched)
		{
			add_check_difference(model, "Resolved diagnostic", item, NULL);
			resolved++;
		}
	}
	gchar *commits[] = {g_key_file_get_string(old_record, "run", "commit", NULL),
		g_key_file_get_string(new_record, "run", "commit", NULL)};
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Compare check runs…"),
		GTK_WINDOW(gtk_widget_get_toplevel(view->page)), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		insight_tr("Close"), GTK_RESPONSE_CLOSE, insight_tr("Open baseline source"), 1,
		insight_tr("Open current source"), 2, NULL);
	gtk_widget_set_name(dialog, "insight-check-comparison");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 860, 450);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gchar *summary = g_strdup_printf(insight_tr("%u new · %u resolved · %u remaining"), added, resolved,
		current->len - added);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(summary), FALSE, FALSE, 6);
	GtkWidget *table = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
	gtk_widget_set_name(table, "insight-check-diff");
	const gchar *columns[] = {"Status", "File", "Baseline line", "Current line", "Diagnostic"};
	for (guint n = 0; n < G_N_ELEMENTS(columns); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(table), -1, insight_tr(columns[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
	gtk_box_pack_start(GTK_BOX(box), audit_scroll(table, 200), TRUE, TRUE, 0);
	gtk_widget_show_all(dialog);
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(dialog))) == 1 || response == 2)
		show_committed_diagnostic(dialog, GTK_TREE_VIEW(table), response == 1 ? DIFF_OLD : DIFF_NEW,
			view->directory, commits[response - 1]);
	gtk_widget_destroy(dialog);
	g_free(commits[0]);
	g_free(commits[1]);
	g_free(summary);
	g_object_unref(model);
	g_ptr_array_unref(old);
	g_ptr_array_unref(current);
}

/* EN: Let the user select a baseline for the currently selected run in data. button is unused.
 * RU: Позволяет выбрать исходный запуск для выделенной проверки в data. button не используется. */
static void compare_checks(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AuditView *view = data;
	gchar *current = selected_check(view);
	GKeyFile *record = insight_experiment_load(view->directory, "checks", current);
	if (!record)
	{
		g_free(current);
		return;
	}
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Choose a baseline check"),
		GTK_WINDOW(gtk_widget_get_toplevel(view->page)), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Compare"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-check-baseline-dialog");
	GtkWidget *combo = gtk_combo_box_text_new();
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), combo, FALSE, FALSE, 12);
	GtkTreeModel *model = GTK_TREE_MODEL(view->checks_model);
	GtkTreeIter row;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *id, *time, *branch, *commit, *status;
		gtk_tree_model_get(model, &row, CHECK_ID, &id, CHECK_TIME, &time, CHECK_NAME, &branch,
			CHECK_COMMIT, &commit, CHECK_STATUS, &status, -1);
		if (g_strcmp0(current, id))
		{
			gchar *label = g_strdup_printf("%s · %s · %s · %s", time, branch, commit, status);
			gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo), id, label);
			g_free(label);
		}
		g_free(id);
		g_free(time);
		g_free(branch);
		g_free(commit);
		g_free(status);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
	gchar *previous = g_key_file_get_string(record, "run", "previous", NULL);
	if (previous)
		gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo), previous);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT,
		gtk_combo_box_get_active(GTK_COMBO_BOX(combo)) >= 0);
	g_object_ref(view->page);
	gtk_widget_show_all(dialog);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		const gchar *baseline = gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo));
		GKeyFile *before = insight_experiment_load(view->directory, "checks", baseline);
		if (before)
		{
			show_check_diff(view, baseline, before, current, record);
			g_key_file_unref(before);
		}
	}
	gtk_widget_destroy(dialog);
	g_object_unref(view->page);
	g_key_file_unref(record);
	g_free(previous);
	g_free(current);
}
