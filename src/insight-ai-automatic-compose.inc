/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Assemble selected text hunks from automatic trials and test a separate Git revision before merging.
 * RU: Собирает текстовые фрагменты попыток и проверяет отдельную Git-версию до переноса. */

typedef struct
{
	const gchar *original;
	gchar *path;
	gchar *replacement;
	gsize first, end;
} TrialHunk;

typedef struct
{
	InsightAiAutomatic *recipe;
	gchar *id, *tip, *regression_path, *regression_text;
	GtkWidget *dialog, *status, *output;
	InsightAiTrial result;
} Composition;

enum { COMPOSE_INCLUDED, COMPOSE_TRIAL, COMPOSE_PATH, COMPOSE_LINE, COMPOSE_INDEX, COMPOSE_COLUMNS };

/* EN: Free a hunk and its replacement. Original file text is owned by the caller's table.
 * RU: Освобождает data и его замену. Исходный текст принадлежит таблице вызывающего кода. */
static void free_trial_hunk(gpointer data)
{
	TrialHunk *hunk = data;
	g_free(hunk->replacement);
	g_free(hunk->path);
	g_free(hunk);
}

/* EN: Count the displayed line at offset in text, including files with CR-only endings.
 * RU: Считает номер строки у offset в text, включая файлы с окончаниями CR. */
static guint hunk_line(const gchar *text, gsize offset)
{
	guint line = 1;
	for (gsize n = 0; n < offset; n++)
		if (text[n] == '\n' || (text[n] == '\r' && text[n + 1] != '\n'))
			line++;
	return line;
}

/* EN: Return bounded UTF-8 text for entry at commit in directory, or NULL if unsuitable.
 * RU: Возвращает ограниченный UTF-8 текст entry из commit в directory либо NULL. */
static gchar *compose_read_text(const gchar *directory, const gchar *commit, const gchar *entry)
{
	gchar *object = g_strdup_printf("%s:%s", commit, entry);
	const gchar *args[] = {"cat-file", "-s", object, NULL};
	gchar *size = insight_private_git_run(directory, args, NULL);
	guint64 bytes = size ? g_ascii_strtoull(size, NULL, 10) : G_MAXUINT64;
	gchar *text = bytes <= 131072 ? insight_ai_change_git_show(directory, commit, entry) : NULL;
	if (text && (strlen(text) != bytes || !g_utf8_validate(text, -1, NULL)))
		g_clear_pointer(&text, g_free);
	g_free(size);
	g_free(object);
	return text;
}

/* EN: List UTF-8 files modified in tip compared with base and append their exact hunks to model/basket.
 * originals owns one baseline text per path in report. trial is the column label.
 * RU: Добавляет к model/basket точные фрагменты UTF-8 из разницы tip/base в report.
 * originals хранит исходный текст каждого пути. trial задаёт подпись. */
static void compose_add_trial(Report *report, const gchar *base, const gchar *tip, const gchar *trial,
	GtkListStore *model, GPtrArray *basket, GHashTable *originals)
{
	const gchar *args[] = {"diff", "--diff-filter=M", "--no-renames", "--name-only", "-z", base, tip, "--", "files", NULL};
	InsightVersionOperation *child = insight_private_git_spawn(report->directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	GBytes *output = NULL;
	if (child && insight_version_communicate(child, NULL, NULL, &output, NULL, NULL) && insight_version_status(child) == 0)
	{
		gsize size;
		const gchar *bytes = g_bytes_get_data(output, &size);
		for (gsize offset = 0; offset < size && basket->len < 256;)
		{
			const gchar *path = bytes + offset;
			const gchar *end = memchr(path, 0, size - offset);
			if (!end)
				break;
			offset = end - bytes + 1;
			if (!g_str_has_prefix(path, "files/") || !insight_ai_language_relative(path + 6, FALSE))
				continue;
			const gchar *original = g_hash_table_lookup(originals, path);
			if (!original)
			{
				gchar *text = compose_read_text(report->directory, base, path);
				if (!text)
					continue;
				g_hash_table_insert(originals, g_strdup(path), text);
				original = text;
			}
			gchar *edited = compose_read_text(report->directory, tip, path);
			if (!edited)
				continue;
			InsightDiff diff = {0};
			if (!insight_diff_compute(original, edited, &diff))
			{
				for (gsize n = 0; n < diff.count && basket->len < 256; n++)
				{
					const InsightDiffHunk *part = &diff.hunks[n];
					TrialHunk *hunk = g_new0(TrialHunk, 1);
					hunk->path = g_strdup(path + 6);
					hunk->original = original;
					hunk->first = part->a_begin;
					hunk->end = part->a_end;
					hunk->replacement = g_strndup(edited + part->b_begin, part->b_end - part->b_begin);
					gtk_list_store_insert_with_values(model, NULL, -1, COMPOSE_INCLUDED, FALSE,
						COMPOSE_TRIAL, trial, COMPOSE_PATH, hunk->path, COMPOSE_LINE, hunk_line(original, hunk->first),
						COMPOSE_INDEX, basket->len, -1);
					g_ptr_array_add(basket, hunk);
				}
			}
			insight_diff_clear(&diff);
			g_free(edited);
		}
	}
	g_clear_pointer(&output, g_bytes_unref);
	g_clear_object(&child);
}

/* EN: Toggle the row at tree path in data's list store. renderer is unused.
 * RU: Переключает строку path списка data. renderer не используется. */
static void compose_toggle(G_GNUC_UNUSED GtkCellRendererToggle *renderer, gchar *path, gpointer data)
{
	GtkTreeModel *model = data;
	GtkTreeIter row;
	if (gtk_tree_model_get_iter_from_string(model, &row, path))
	{
		gboolean enabled;
		gtk_tree_model_get(model, &row, COMPOSE_INCLUDED, &enabled, -1);
		gtk_list_store_set(GTK_LIST_STORE(model), &row, COMPOSE_INCLUDED, !enabled, -1);
	}
}

/* EN: Show the selected hunk in selection using data's preview and original basket.
 * RU: Показывает выделенный фрагмент selection в предпросмотре data. */
static void compose_preview(GtkTreeSelection *selection, gpointer data)
{
	GtkWidget *preview = data;
	GtkTreeModel *model;
	GtkTreeIter row;
	if (!gtk_tree_selection_get_selected(selection, &model, &row))
		return;
	guint index;
	gtk_tree_model_get(model, &row, COMPOSE_INDEX, &index, -1);
	GPtrArray *basket = g_object_get_data(G_OBJECT(preview), "trial-hunks");
	TrialHunk *hunk = basket->pdata[index];
	gchar *text = g_strdup_printf("− %.*s\n+ %s", (gint)(hunk->end - hunk->first),
		hunk->original + hunk->first, hunk->replacement);
	report_text(preview, text);
	g_free(text);
}

/* EN: Sort hunk pointers a and b by path and original byte position.
 * RU: Сортирует указатели на фрагменты a и b по пути и исходному смещению. */
static gint compose_order(gconstpointer a, gconstpointer b)
{
	const TrialHunk *one = *(TrialHunk *const *)a, *two = *(TrialHunk *const *)b;
	gint file = strcmp(one->path, two->path);
	if (file)
		return file;
	if (one->first != two->first)
		return one->first < two->first ? -1 : 1;
	return (one->end > two->end) - (one->end < two->end);
}

/* EN: Materialize selected nonoverlapping hunks against their shared baseline. Return a validated edit plan.
 * RU: Накладывает выбранные фрагменты на общую базу. Возвращает допустимый план правок. */
static GPtrArray *compose_sources(GtkTreeModel *model, GPtrArray *basket, GError **error)
{
	GPtrArray *selection = g_ptr_array_new();
	GtkTreeIter row;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have; have = gtk_tree_model_iter_next(model, &row))
	{
		gboolean enabled;
		guint index;
		gtk_tree_model_get(model, &row, COMPOSE_INCLUDED, &enabled, COMPOSE_INDEX, &index, -1);
		if (enabled)
			g_ptr_array_add(selection, basket->pdata[index]);
	}
	g_ptr_array_sort(selection, compose_order);
	GPtrArray *files = g_ptr_array_new_with_free_func(insight_ai_file_free);
	for (guint n = 0; n < selection->len;)
	{
		TrialHunk *first = selection->pdata[n], *previous = NULL;
		GString *text = g_string_new(NULL);
		gsize cursor = 0;
		while (n < selection->len)
		{
			TrialHunk *part = selection->pdata[n];
			if (strcmp(part->path, first->path))
				break;
			n++;
			if (previous && part->first == previous->first && part->end == previous->end &&
				!strcmp(part->replacement, previous->replacement))
				continue;
			if (part->first < cursor || (previous && part->first == previous->first))
			{
				g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
					insight_tr("Selected fragments overlap in %s at line %u."), part->path,
					hunk_line(part->original, part->first));
				g_string_free(text, TRUE);
				g_ptr_array_unref(selection);
				g_ptr_array_unref(files);
				return NULL;
			}
			g_string_append_len(text, part->original + cursor, part->first - cursor);
			g_string_append(text, part->replacement);
			cursor = part->end;
			previous = part;
		}
		g_string_append(text, first->original + cursor);
		InsightAiFile *file = g_new0(InsightAiFile, 1);
		file->name = g_strdup(first->path);
		file->mime = g_strdup("text/plain");
		file->base_sha256 = g_compute_checksum_for_string(G_CHECKSUM_SHA256, first->original, -1);
		gsize size = text->len;
		file->data = g_bytes_new_take(g_string_free(text, FALSE), size);
		g_ptr_array_add(files, file);
	}
	g_ptr_array_unref(selection);
	if (!insight_ai_sources_validate(files, error))
		g_clear_pointer(&files, g_ptr_array_unref);
	return files;
}

/* EN: Return an owned run value for key, defaulting to empty text for older reports.
 * RU: Возвращает значение key из запуска record, либо пустой текст для старых отчётов. */
static gchar *compose_value(GKeyFile *record, const gchar *key)
{
	gchar *value = g_key_file_get_string(record, "run", key, NULL);
	return value ? value : g_strdup("");
}

/* EN: Release data's verification inputs and its local output after the task completes.
 * RU: Освобождает настройки и локальный вывод data после завершения проверки. */
static void compose_free(gpointer data)
{
	Composition *job = data;
	insight_ai_automatic_free(job->recipe);
	g_free(job->id);
	g_free(job->tip);
	g_free(job->regression_path);
	g_free(job->regression_text);
	if (job->result.log)
		g_string_free(job->result.log, TRUE);
	g_free(job);
}

/* EN: Check data's exact composed commit in task. object is unused; cancel stops local work.
 * RU: Проверяет точный собранный коммит data в task. object не используется, cancel отменяет проверку. */
static void compose_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	Composition *job = data;
	InsightAiRegression regression = {job->regression_path, job->regression_text};
	insight_ai_automatic_evaluate(job->recipe, job->tip, &job->result,
		regression.path && regression.text ? &regression : NULL, cancel);
	insight_ai_automatic_remove_checkout(job->recipe->directory, &job->result.copy);
	GKeyFile *record = g_key_file_new();
	g_key_file_set_boolean(record, "check", "passed", job->result.passed && !g_cancellable_is_cancelled(cancel));
	g_key_file_set_string(record, "check", "commit", job->tip);
	g_key_file_set_string(record, "check", "output", job->result.log->str);
	gboolean saved = insight_experiment_store(job->recipe->directory, "composition-checks", job->id, record);
	g_key_file_unref(record);
	if (!saved)
		g_string_append(job->result.log, "\nCould not save the variant verification result.\n");
	g_task_return_boolean(task, job->result.passed && saved);
}

/* EN: Show result in object unless the verification dialog closed. data is unused.
 * RU: Показывает result в object, пока диалог проверки открыт. data не используется. */
static void compose_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	Composition *job = g_task_get_task_data(G_TASK(result));
	gboolean passed = g_task_propagate_boolean(G_TASK(result), NULL);
	if (!g_object_get_data(object, "composition-closed"))
	{
		gtk_label_set_text(GTK_LABEL(job->status), insight_tr(passed ?
			"The assembled variant passed its checks." : "The assembled variant failed or stopped."));
		report_text(job->output, job->result.log->str);
		gtk_dialog_set_response_sensitive(GTK_DIALOG(job->dialog), GTK_RESPONSE_ACCEPT, passed);
	}
}

/* EN: Stop the verification associated with dialog when it closes.
 * RU: Останавливает проверку dialog при закрытии. */
static void compose_closed(GtkWidget *dialog, gpointer data)
{
	g_object_set_data(G_OBJECT(dialog), "composition-closed", GINT_TO_POINTER(1));
	g_cancellable_cancel(data);
}

/* EN: Save sources on baseline of report and run its frozen checks before offering review.
 * RU: Сохраняет sources на базе baseline отчёта report и выполняет проверки перед просмотром. */
static gboolean compose_verify(Report *report, const gchar *baseline, GPtrArray *sources, GError **error)
{
	InsightAiAutomatic *recipe = g_new0(InsightAiAutomatic, 1);
	recipe->directory = g_strdup(report->directory);
	recipe->control = insight_ai_control_new();
	recipe->cwd = compose_value(report->record, "cwd");
	recipe->build = compose_value(report->record, "build");
	recipe->test = compose_value(report->record, "test");
	recipe->test_suite = g_key_file_get_string(report->record, "run", "test-suite", NULL);
	recipe->benchmark = g_strdup("");
	recipe->executable = compose_value(report->record, "executable");
	recipe->language = compose_value(report->record, "language");
	if (!*recipe->language)
	{
		g_free(recipe->language);
		recipe->language = g_strdup("gdb");
	}
	recipe->argument_text = compose_value(report->record, "arguments");
	recipe->question = compose_value(report->record, "question");
	recipe->python = g_find_program_in_path("python3");
	if (!recipe->python)
		recipe->python = g_strdup("python");
	recipe->debug_helper = g_build_filename(app->datadir, "insight", "tools", "ai_automatic_debug.py", NULL);
	recipe->regression_helper = g_build_filename(app->datadir, "insight", "tools", "ai_automatic_regression.py", NULL);
	recipe->timeout = CLAMP(g_key_file_get_integer(report->record, "run", "timeout", NULL), 5, 1800);
	if (*recipe->argument_text && !g_shell_parse_argv(recipe->argument_text, NULL, &recipe->arguments, error))
	{
		insight_ai_automatic_free(recipe);
		return FALSE;
	}
	gchar *id = insight_experiment_create_at(report->directory, insight_tr("Assembled AI fragments"), baseline);
	gchar *tree = id ? insight_experiment_worktree(report->directory, id, FALSE) : NULL;
	gchar *files = tree ? g_build_filename(tree, "files", NULL) : NULL;
	GKeyFile *settings = insight_ai_language_settings(recipe);
	if (!settings)
	{
		settings = g_key_file_new();
		g_key_file_set_string(settings, "checks", "command-0", recipe->build);
		if (!recipe->test_suite)
			g_key_file_set_string(settings, "checks", "command-1", recipe->test);
		g_key_file_set_string(settings, "checks", "subdir-0", recipe->cwd);
		g_key_file_set_string(settings, "checks", "subdir-1", recipe->cwd);
	}
	gboolean saved = files && insight_ai_experiment_apply_background(report->directory, id, files, baseline,
		baseline, recipe->question, insight_tr("Selected text fragments from saved automatic attempts."),
		sources, settings, error);
	g_key_file_unref(settings);
	g_free(files);
	g_free(tree);
	gchar *tip = saved ? insight_experiment_tip(report->directory, id) : NULL;
	if (!tip)
	{
		if (!error || !*error)
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not save the assembled experiment.");
		g_free(id);
		insight_ai_automatic_free(recipe);
		return FALSE;
	}
	Composition *job = g_new0(Composition, 1);
	job->recipe = recipe;
	job->id = g_strdup(id);
	job->tip = tip;
	job->regression_path = g_key_file_get_string(report->record, "run", "regression-path", NULL);
	job->regression_text = g_key_file_get_string(report->record, "run", "regression-source", NULL);
	job->dialog = gtk_dialog_new_with_buttons(insight_tr("Verify assembled variant"), GTK_WINDOW(report->window),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE,
		insight_tr("Review and transfer…"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(job->dialog, "insight-ai-composition-check");
	gtk_window_set_default_size(GTK_WINDOW(job->dialog), 860, 480);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(job->dialog), GTK_RESPONSE_ACCEPT, FALSE);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(job->dialog));
	job->status = gtk_label_new(insight_tr("Checking the assembled Git revision…"));
	gtk_box_pack_start(GTK_BOX(box), job->status, FALSE, FALSE, 8);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	job->output = gtk_text_view_new();
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(job->output), TRUE);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(job->output), FALSE);
	gtk_container_add(GTK_CONTAINER(scroll), job->output);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GCancellable *cancel = g_cancellable_new();
	g_signal_connect(job->dialog, "destroy", G_CALLBACK(compose_closed), cancel);
	GTask *task = g_task_new(job->dialog, cancel, compose_ready, NULL);
	g_task_set_task_data(task, job, compose_free);
	g_task_run_in_thread(task, compose_worker);
	GtkWidget *dialog = job->dialog;
	gtk_widget_show_all(dialog);
	gint response = gtk_dialog_run(GTK_DIALOG(dialog));
	gtk_widget_destroy(dialog);
	if (response == GTK_RESPONSE_ACCEPT)
		insight_ai_experiment_show(report->window, report->project, report->root, report->directory, id, FALSE);
	g_object_unref(task);
	g_object_unref(cancel);
	g_free(id);
	return TRUE;
}

/* EN: Open the fragment selection dialog for data's automatic report. button is unused.
 * RU: Открывает выбор фрагментов для отчёта data. button не используется. */
static void compose_trials(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	Report *report = data;
	gchar *baseline = g_key_file_get_string(report->record, "trial-0", "commit", NULL);
	if (!insight_private_git_object_id(baseline))
	{
		g_free(baseline);
		return;
	}
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Assemble trial fragments…"), GTK_WINDOW(report->window),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Build and check variant"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-compose-trials");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 860, 580);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkListStore *model = gtk_list_store_new(COMPOSE_COLUMNS, G_TYPE_BOOLEAN, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_UINT, G_TYPE_UINT);
	GPtrArray *basket = g_ptr_array_new_with_free_func(free_trial_hunk);
	GHashTable *originals = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
	guint count = CLAMP(g_key_file_get_integer(report->record, "run", "count", NULL), 1, 4);
	for (guint n = 1; n < count; n++)
	{
		gchar *group = g_strdup_printf("trial-%u", n);
		gchar *tip = g_key_file_get_string(report->record, group, "commit", NULL);
		gchar *label = g_strdup_printf(insight_tr("Attempt %u"), n);
		if (insight_private_git_object_id(tip))
			compose_add_trial(report, baseline, tip, label, model, basket, originals);
		g_free(label);
		g_free(tip);
		g_free(group);
	}
	GtkWidget *table = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
	gtk_widget_set_name(table, "insight-ai-compose-hunks");
	GtkCellRenderer *check = gtk_cell_renderer_toggle_new();
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(table), -1, insight_tr("Include"), check,
		"active", COMPOSE_INCLUDED, NULL);
	g_signal_connect(check, "toggled", G_CALLBACK(compose_toggle), model);
	const gchar *headings[] = {"Revision", "File", "Baseline line"};
	for (guint n = 0; n < G_N_ELEMENTS(headings); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(table), -1, insight_tr(headings[n]),
			gtk_cell_renderer_text_new(), "text", COMPOSE_TRIAL + n, NULL);
	GtkWidget *list = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(list), table);
	gtk_box_pack_start(GTK_BOX(box), list, TRUE, TRUE, 0);
	GtkWidget *preview = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(preview), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(preview), TRUE);
	g_object_set_data(G_OBJECT(preview), "trial-hunks", basket);
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(table)), "changed", G_CALLBACK(compose_preview), preview);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), preview);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GtkWidget *notice = gtk_label_new(insight_tr("Choose nonoverlapping fragments to check against the same baseline."));
	gtk_label_set_line_wrap(GTK_LABEL(notice), TRUE);
	gtk_box_pack_start(GTK_BOX(box), notice, FALSE, FALSE, 6);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT, basket->len > 0);
	gtk_widget_show_all(dialog);
	while (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		GError *error = NULL;
		GPtrArray *sources = compose_sources(GTK_TREE_MODEL(model), basket, &error);
		if (sources && compose_verify(report, baseline, sources, &error))
		{
			g_ptr_array_unref(sources);
			break;
		}
		gtk_label_set_text(GTK_LABEL(notice), error ? error->message : insight_tr("Choose at least one fragment."));
		g_clear_pointer(&sources, g_ptr_array_unref);
		g_clear_error(&error);
	}
	gtk_widget_destroy(dialog);
	g_object_unref(model);
	g_ptr_array_unref(basket);
	g_hash_table_unref(originals);
	g_free(baseline);
}
