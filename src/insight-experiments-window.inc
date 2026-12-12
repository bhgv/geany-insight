/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Assemble the native experiment browser, comparison and run commands.
 * RU: Собирает нативный просмотр экспериментов, сравнение и команды запуска. */

/* EN: Set the translated feedback message for view.
 * RU: Показывает переведённое сообщение message в view. */
static void experiment_status(ExperimentView *view, const gchar *message)
{
	gtk_label_set_text(GTK_LABEL(view->status), insight_tr(message));
}

/* EN: Free the project identity and file model owned by data.
 * RU: Освобождает сведения о проекте и модель файлов data. */
static void free_view(gpointer data)
{
	ExperimentView *view = data;
	g_free(view->project);
	g_free(view->root);
	g_free(view->directory);
	g_object_unref(view->rows);
	g_free(view);
}

/* EN: Return the allocated branch id currently selected in view.
 * RU: Возвращает выделенный ID ветки, выбранной в view. */
static gchar *selected_branch(ExperimentView *view)
{
	return g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->branches)));
}

/* EN: Return the allocated comparison branch in view, or NULL for the working project.
 * RU: Возвращает выделенный ID ветки для сравнения view либо NULL для рабочих файлов. */
static gchar *comparison_branch(ExperimentView *view)
{
	const gchar *id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->against));
	return insight_experiment_id_valid(id) ? g_strdup(id) : NULL;
}

/* EN: Collect the selected relative file names in view, in table order.
 * RU: Собирает выделенные относительные имена файлов view в порядке таблицы. */
static GPtrArray *selected_paths(ExperimentView *view)
{
	GtkTreeModel *model;
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->files));
	GList *rows = gtk_tree_selection_get_selected_rows(selection, &model);
	GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
	for (GList *item = rows; item; item = item->next)
	{
		GtkTreeIter row;
		if (gtk_tree_model_get_iter(model, &row, item->data))
		{
			gchar *path;
			gtk_tree_model_get(model, &row, 0, &path, -1);
			g_ptr_array_add(paths, path);
		}
	}
	g_list_free_full(rows, (GDestroyNotify)gtk_tree_path_free);
	return paths;
}

/* EN: Refresh data's comparison file list using Git and changed editor buffers. control is unused.
 * RU: Обновляет список сравнения data по Git и открытым правкам. control не используется. */
static void refresh_files(G_GNUC_UNUSED GtkWidget *control, gpointer data)
{
	ExperimentView *view = data;
	gchar *id = selected_branch(view);
	gchar *peer = comparison_branch(view);
	gtk_list_store_clear(view->rows);
	gtk_widget_set_sensitive(view->apply, id && !peer);
	gtk_button_set_label(GTK_BUTTON(view->compare), insight_tr(peer ? "Compare file…" : "Compare / apply blocks…"));
	if (!id)
	{
		g_free(peer);
		return;
	}
	gboolean changed = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(view->changed));
	GPtrArray *paths = insight_experiment_paths(view->directory, id, peer, changed);
	GHashTable *known = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	gchar *tree = insight_experiment_worktree(view->directory, id, FALSE);
	gchar *folder = g_build_filename(tree, "files", NULL);
	for (guint n = 0; n < paths->len; n++)
		g_hash_table_add(known, g_strdup(paths->pdata[n]));
	gchar *peer_tree = insight_experiment_worktree(view->directory, peer, FALSE);
	gchar *peer_folder = peer_tree ? g_build_filename(peer_tree, "files", NULL) : NULL;
	if (peer && g_strcmp0(id, peer))
	{
		GPtrArray *other = insight_experiment_paths(view->directory, peer, id, changed);
		for (guint n = 0; n < other->len; n++)
			g_hash_table_add(known, g_strdup(other->pdata[n]));
		g_ptr_array_unref(other);
	}
	guint i;
	foreach_document(i)
	{
		GeanyDocument *doc = documents[i];
		if (doc->changed && doc->file_name && g_path_is_absolute(doc->file_name))
		{
			gchar *name = insight_ai_workspace_relative(folder, doc->file_name);
			if (!name && peer_folder)
				name = insight_ai_workspace_relative(peer_folder, doc->file_name);
			if (!name && !peer && insight_workbench_path_in_project(doc->file_name))
				name = insight_ai_workspace_relative(view->root, doc->file_name);
			if (name)
				g_hash_table_add(known, name);
		}
	}
	GList *ordered = g_list_sort(g_hash_table_get_keys(known), (GCompareFunc)g_strcmp0);
	for (GList *item = ordered; item; item = item->next)
		gtk_list_store_insert_with_values(view->rows, NULL, -1, 0, item->data, -1);
	g_list_free(ordered);
	g_hash_table_unref(known);
	g_free(peer_folder);
	g_free(peer_tree);
	g_free(peer);
	g_free(folder);
	g_free(tree);
	g_ptr_array_unref(paths);
	g_free(id);
}

/* EN: Compare relative between id and peer in view as a read-only diff.
 * RU: Сравнивает relative между id и peer из view в режиме просмотра. */
static void compare_experiment_branches(ExperimentView *view, const gchar *id, const gchar *peer, const gchar *relative)
{
	const gchar *ids[] = {peer, id};
	gchar *texts[2] = {NULL, NULL};
	gboolean valid = TRUE;
	for (guint n = 0; n < G_N_ELEMENTS(ids); n++)
	{
		gchar *tree = insight_experiment_worktree(view->directory, ids[n], FALSE);
		gchar *root = g_build_filename(tree, "files", NULL);
		gchar *path = insight_experiment_source_path(root, relative, TRUE);
		gboolean exists = FALSE;
		texts[n] = path ? file_text(path, &exists) : NULL;
		valid &= path && (!exists || texts[n]);
		g_free(path);
		g_free(root);
		g_free(tree);
	}
	if (valid && (texts[0] || texts[1]))
	{
		gchar *left = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(view->against));
		gchar *right = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(view->branches));
		gchar *scope = g_strdup_printf("%s → %s", left, right);
		insight_diff_show_project_history(view->window, relative, texts[0], texts[1], scope);
		g_free(scope);
		g_free(left);
		g_free(right);
	}
	else
		experiment_status(view, "Select a comparable UTF-8 experiment file (up to 1 MiB).");
	g_free(texts[0]);
	g_free(texts[1]);
}

/* EN: Compare view's selected file with the working source; button is unused.
 * RU: Сравнивает выбранный в view файл с рабочим исходником. button не используется. */
static void compare_file(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	ExperimentView *view = data;
	gchar *id = selected_branch(view);
	GPtrArray *paths = selected_paths(view);
	gchar *peer = comparison_branch(view);
	if (peer && id && paths->len)
	{
		compare_experiment_branches(view, id, peer, paths->pdata[0]);
		g_ptr_array_unref(paths);
		g_free(peer);
		g_free(id);
		return;
	}
	g_free(peer);
	ExperimentEdit *edit = id && paths->len ? capture_edit(view, id, paths->pdata[0]) : NULL;
	if (!edit)
		experiment_status(view, "Select a comparable UTF-8 experiment file (up to 1 MiB).");
	else if (!edit->after)
	{
		insight_diff_show_project_history(view->window, edit->relative, edit->before, NULL,
			insight_tr("File removed in the experiment"));
		free_edit(edit);
	}
	else
	{
		GtkWidget *dialog = insight_diff_review_create(view->window, edit->before ? edit->before : "", edit->after,
			insight_tr("Left: working project. Right: experiment. Choose blocks in Diff / Merge, then apply Result."),
			apply_blocks, NULL, edit, free_edit);
		if (dialog)
		{
			gtk_widget_set_name(dialog, "insight-experiment-diff");
			gtk_window_set_title(GTK_WINDOW(dialog), insight_tr("Experiment file comparison"));
			insight_diff_review_language(dialog, paths->pdata[0]);
		}
	}
	g_ptr_array_unref(paths);
	g_free(id);
}

/* EN: Apply the selected complete file texts in data after validating and backing up every selected target.
 * button is unused. Removed files can be reviewed in the comparison.
 * RU: Переносит выбранные файлы data после проверки и резервного копирования всех назначений.
 * button не используется. Удалённые файлы доступны для сравнения. */
static void apply_files(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	ExperimentView *view = data;
	gchar *id = selected_branch(view);
	GPtrArray *paths = selected_paths(view);
	GPtrArray *edits = g_ptr_array_new_with_free_func(free_edit);
	gboolean ok = id && paths->len && paths->len <= 64;
	for (guint n = 0; ok && n < paths->len; n++)
	{
		ExperimentEdit *edit = capture_edit(view, id, paths->pdata[n]);
		ok = edit && edit->after && validate_edit(edit, edit->after);
		if (edit)
			g_ptr_array_add(edits, edit);
	}
	for (guint n = 0; ok && n < edits->len; n++)
	{
		ExperimentEdit *edit = edits->pdata[n];
		if (g_strcmp0(edit->before, edit->after))
			ok = back_up(edit);
	}
	if (ok)
		for (guint n = 0; n < edits->len; n++)
		{
			ExperimentEdit *edit = edits->pdata[n];
			if (g_strcmp0(edit->before, edit->after))
				apply_edit(edit, edit->after);
		}
	experiment_status(view, ok ? "Selected experiment files applied in editor buffers." :
		"Select up to 64 available text files. Check current sources and backups before applying.");
	g_ptr_array_unref(edits);
	g_ptr_array_unref(paths);
	g_free(id);
}

/* EN: Open the selected files in data's experiment without changing the project's working buffers.
 * RU: Открывает выбранные файлы эксперимента data без правок рабочих буферов проекта. */
static void open_files(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	ExperimentView *view = data;
	gchar *id = selected_branch(view);
	gchar *tree = insight_experiment_worktree(view->directory, id, FALSE);
	gchar *root = tree ? g_build_filename(tree, "files", NULL) : NULL;
	GPtrArray *paths = selected_paths(view);
	for (guint n = 0; root && n < paths->len; n++)
	{
		gchar *path = insight_experiment_source_path(root, paths->pdata[n], FALSE);
		gchar *native = path ? g_filename_from_utf8(path, -1, NULL, NULL, NULL) : NULL;
		if (native)
			document_open_file(native, FALSE, NULL, NULL);
		g_free(native);
		g_free(path);
	}
	if (paths->len)
		gtk_window_present(GTK_WINDOW(main_widgets.window));
	g_ptr_array_unref(paths);
	g_free(root);
	g_free(tree);
	g_free(id);
}

/* EN: Prompt under view's window for a single text line with title and initial value. Return owned text or NULL.
 * RU: Запрашивает строку с title и initial в окне view. Возвращает выделенный текст либо NULL. */
static gchar *experiment_entry(ExperimentView *view, const gchar *title, const gchar *initial)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr(title), GTK_WINDOW(view->window),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("OK"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_window_set_default_size(GTK_WINDOW(dialog), 540, -1);
	GtkWidget *entry = gtk_entry_new();
	gtk_widget_set_name(entry, "insight-experiment-entry");
	gtk_entry_set_text(GTK_ENTRY(entry), initial);
	gtk_entry_set_max_length(GTK_ENTRY(entry), 4096);
	gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
	gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), entry, TRUE, TRUE, 8);
	gtk_widget_show_all(dialog);
	gchar *value = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT ?
		g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(entry)))) : NULL;
	gtk_widget_destroy(dialog);
	return value;
}

/* EN: Create a named branch for data from the private project history. button is unused.
 * RU: Создаёт именованную ветку data из внутренней истории проекта. button не используется. */
static void new_experiment(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	ExperimentView *view = data;
	gchar *name = experiment_entry(view, "Name the project experiment", "");
	if (name && *name)
	{
		gchar *id = insight_experiment_create(view->directory, name);
		if (id)
		{
			gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->branches), id, name);
			gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->against), id, name);
			gtk_combo_box_set_active_id(GTK_COMBO_BOX(view->branches), id);
		}
		experiment_status(view, id ? "Experiment created from the latest saved project snapshot." :
			"Could not create an experiment. Wait for project history to record a snapshot.");
		g_free(id);
	}
	g_free(name);
}

/* EN: Open a new relative file in data's experiment. Saving it writes to the experiment checkout.
 * RU: Открывает новый файл по относительному пути в data. Сохранение пишет в копию эксперимента. */
static void new_experiment_file(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	ExperimentView *view = data;
	gchar *id = selected_branch(view);
	if (!id)
		return;
	gchar *relative = experiment_entry(view, "New experiment file (relative path)", "");
	gchar *tree = insight_experiment_worktree(view->directory, id, FALSE);
	gchar *root = g_build_filename(tree, "files", NULL);
	gchar *path = insight_experiment_source_path(root, relative, TRUE);
	gboolean exists = FALSE;
	gchar *text = path ? file_text(path, &exists) : NULL;
	if (path && !exists)
	{
		insight_ai_drafts_document(root, path, "");
		gtk_window_present(GTK_WINDOW(main_widgets.window));
		refresh_files(NULL, view);
	}
	else if (relative)
		experiment_status(view, "Choose an unused path inside the experiment.");
	g_free(text);
	g_free(path);
	g_free(root);
	g_free(tree);
	g_free(relative);
	g_free(id);
}

/* EN: Record the saved files of data's selected experiment in its own branch. button is unused.
 * RU: Записывает сохранённые файлы эксперимента data в его ветку. button не используется. */
static void commit_experiment(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	ExperimentView *view = data;
	gchar *id = selected_branch(view);
	if (id)
	{
		gboolean ok = insight_experiment_commit(view->directory, id);
		experiment_status(view, ok ? "Saved experiment files recorded in Git." : "Could not commit the experiment.");
		refresh_files(NULL, view);
	}
	g_free(id);
}

/* EN: Confirm a configured build or test command and start it on data's committed experiment.
 * RU: Подтверждает настроенную команду сборки или тестов и запускает её на коммите эксперимента data. */
static void run_experiment(GtkWidget *button, gpointer data)
{
	ExperimentView *view = data;
	gchar *id = selected_branch(view);
	if (!id || !current_project(view->project, view->root))
	{
		g_free(id);
		return;
	}
	guint slot = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "experiment-command-slot"));
	gchar *subdir = NULL;
	gchar *expanded = insight_experiment_configured_command(slot, view->root, &subdir);
	gchar *command = expanded ? experiment_entry(view, "Command to run in the committed experiment",
		*expanded ? expanded : slot == 0 ? "make" : "make test") : NULL;
	if (!expanded)
		gtk_label_set_text(GTK_LABEL(view->status), insight_tr("The configured build directory is outside the project."));
	if (command && *command)
		insight_experiment_run_start(view->window, view->directory, id, command, subdir, NULL);
	g_free(command);
	g_free(expanded);
	g_free(subdir);
	g_free(id);
}

/* EN: Append a visible command to bar and connect callback to data.
 * RU: Добавляет видимую команду в bar и подключает callback к data. */
static GtkWidget *experiment_button(GtkWidget *bar, const gchar *name, const gchar *label, GCallback callback,
	gpointer data)
{
	GtkWidget *button = gtk_button_new_with_label(insight_tr(label));
	gtk_widget_set_name(button, name);
	gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
	g_signal_connect(button, "clicked", callback, data);
	return button;
}

/* EN: Open multi-file experiments for the active project, retaining its identity while browsing.
 * RU: Открывает многофайловые эксперименты с сохранением идентификатора активного проекта. */
void insight_experiments_show(void)
{
	gchar *root = project_get_base_path();
	if (!app->project || !root)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Open a project to use experiments."));
		g_free(root);
		return;
	}
	ExperimentView *view = g_new0(ExperimentView, 1);
	view->project = g_strdup(app->project->file_name);
	view->root = root;
	view->directory = insight_project_db_history_path(app->configdir, view->project);
	view->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(view->window, "insight-project-experiments");
	gtk_window_set_title(GTK_WINDOW(view->window), insight_tr("Project experiments"));
	gtk_window_set_transient_for(GTK_WINDOW(view->window), GTK_WINDOW(main_widgets.window));
	gtk_window_set_destroy_with_parent(GTK_WINDOW(view->window), TRUE);
	gtk_window_set_default_size(GTK_WINDOW(view->window), 900, 580);
	g_object_set_data_full(G_OBJECT(view->window), "project-experiments", view, free_view);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	gtk_container_add(GTK_CONTAINER(view->window), box);
	GtkWidget *branches = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(box), branches, FALSE, FALSE, 0);
	view->branches = gtk_combo_box_text_new();
	gtk_widget_set_name(view->branches, "insight-experiment-branches");
	gtk_box_pack_start(GTK_BOX(branches), view->branches, TRUE, TRUE, 0);
	experiment_button(branches, "insight-experiment-new", "New experiment…", G_CALLBACK(new_experiment), view);
	view->against = gtk_combo_box_text_new();
	gtk_widget_set_name(view->against, "insight-experiment-compare-with");
	gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->against), "working", insight_tr("Working project"));
	gtk_box_pack_start(GTK_BOX(branches), gtk_label_new(insight_tr("Compare with")), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(branches), view->against, TRUE, TRUE, 0);
	gtk_combo_box_set_active(GTK_COMBO_BOX(view->against), 0);
	GPtrArray *ids = insight_experiment_records(view->directory, "experiment-records");
	for (guint n = 0; n < ids->len; n++)
	{
		const gchar *id = ids->pdata[n];
		GKeyFile *metadata = insight_experiment_load(view->directory, "experiment-records", id);
		gchar *name = metadata ? g_key_file_get_string(metadata, "experiment", "name", NULL) : NULL;
		if (name)
		{
			gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->branches), id, name);
			gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->against), id, name);
		}
		g_free(name);
		g_clear_pointer(&metadata, g_key_file_unref);
	}
	g_ptr_array_unref(ids);

	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
	view->changed = gtk_check_button_new_with_label(insight_tr("Changed files only"));
	gtk_widget_set_name(view->changed, "insight-experiment-differences");
	gtk_box_pack_start(GTK_BOX(bar), view->changed, FALSE, FALSE, 0);
	experiment_button(bar, "insight-experiment-refresh", "Refresh", G_CALLBACK(refresh_files), view);
	experiment_button(bar, "insight-experiment-open", "Open experiment files", G_CALLBACK(open_files), view);
	experiment_button(bar, "insight-experiment-add", "New experiment file…", G_CALLBACK(new_experiment_file), view);
	experiment_button(bar, "insight-experiment-commit", "Commit saved files", G_CALLBACK(commit_experiment), view);

	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	view->rows = gtk_list_store_new(1, G_TYPE_STRING);
	view->files = gtk_tree_view_new_with_model(GTK_TREE_MODEL(view->rows));
	gtk_widget_set_name(view->files, "insight-experiment-files");
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view->files), -1,
		insight_tr("Project file"), gtk_cell_renderer_text_new(), "text", 0, NULL);
	gtk_tree_selection_set_mode(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->files)), GTK_SELECTION_MULTIPLE);
	gtk_container_add(GTK_CONTAINER(scroll), view->files);

	bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
	view->compare = experiment_button(bar, "insight-experiment-compare", "Compare / apply blocks…", G_CALLBACK(compare_file), view);
	view->apply = experiment_button(bar, "insight-experiment-apply", "Apply selected files", G_CALLBACK(apply_files), view);
	experiment_button(bar, "insight-experiment-build", "Run experiment build…", G_CALLBACK(run_experiment), view);
	GtkWidget *test = experiment_button(bar, "insight-experiment-test", "Run experiment tests…",
		G_CALLBACK(run_experiment), view);
	g_object_set_data(G_OBJECT(test), "experiment-command-slot", GUINT_TO_POINTER(1));
	experiment_button(bar, "insight-experiment-merge", "Merge experiment…", G_CALLBACK(merge_experiment), view);
	experiment_button(bar, "insight-experiment-restore", "Restore experiment transfer…", G_CALLBACK(restore_experiment), view);
	GtkWidget *workflow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(box), workflow, FALSE, FALSE, 0);
	experiment_button(workflow, "insight-experiment-ai-review", "AI experiment review", G_CALLBACK(show_experiment_ai), view);
	experiment_button(workflow, "insight-experiment-graph-button", "Compare committed graphs…",
		G_CALLBACK(compare_experiment_graphs), view);
	experiment_button(workflow, "insight-experiment-export", "Export experiment patch…", G_CALLBACK(export_experiment), view);
	experiment_button(workflow, "insight-experiment-import", "Import experiment patch…", G_CALLBACK(import_experiment), view);
	experiment_button(workflow, "insight-experiment-automatic-report", "Automatic AI report",
		G_CALLBACK(show_experiment_automatic), view);
	view->status = gtk_label_new(insight_tr("Select an experiment and open its files. Save edited tabs before committing."));
	gtk_label_set_line_wrap(GTK_LABEL(view->status), TRUE);
	gtk_widget_set_name(view->status, "insight-experiment-status");
	gtk_box_pack_start(GTK_BOX(box), view->status, FALSE, FALSE, 0);
	g_signal_connect(view->branches, "changed", G_CALLBACK(refresh_files), view);
	g_signal_connect(view->changed, "toggled", G_CALLBACK(refresh_files), view);
	g_signal_connect(view->against, "changed", G_CALLBACK(refresh_files), view);
	gtk_combo_box_set_active(GTK_COMBO_BOX(view->branches), 0);
	gtk_widget_show_all(view->window);
}
