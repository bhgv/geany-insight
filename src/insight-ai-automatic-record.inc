/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Store and recover immutable automatic trial evidence.
 * RU: Сохраняет и восстанавливает неизменяемые результаты попыток автоматики. */

G_LOCK_DEFINE_STATIC(automatic_runs);
static GHashTable *running_automatic;

/* EN: Reserve job's run within this editor process. The caller must release the returned key.
 * RU: Резервирует запуск job в процессе редактора. Вызывающий код освобождает ключ. */
static gchar *reserve_run(const InsightAiAutomatic *job)
{
	gchar *key = g_build_filename(job->directory, job->id, NULL);
	G_LOCK(automatic_runs);
	if (!running_automatic)
		running_automatic = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	gboolean free_slot = !g_hash_table_contains(running_automatic, key);
	if (free_slot)
		g_hash_table_add(running_automatic, g_strdup(key));
	G_UNLOCK(automatic_runs);
	if (!free_slot)
		g_clear_pointer(&key, g_free);
	return key;
}

/* EN: Release the active run identified by key.
 * RU: Освобождает активный запуск по ключу key. */
static void release_run(gchar *key)
{
	G_LOCK(automatic_runs);
	g_hash_table_remove(running_automatic, key);
	G_UNLOCK(automatic_runs);
	g_free(key);
}

/* EN: Check whether job's checkpoint still matches the on-disk state.
 * RU: Проверяет, совпадает ли контрольная точка job с сохранённой записью. */
static gboolean checkpoint_current(const InsightAiAutomatic *job)
{
	if (!job->checkpoint)
		return TRUE;
	GKeyFile *current = insight_experiment_load(job->directory, "automatic-runs", job->id);
	gchar *text = current ? g_key_file_to_data(current, NULL, NULL) : NULL;
	gchar *expected = g_key_file_to_data(job->checkpoint, NULL, NULL);
	gboolean same = text && !strcmp(text, expected);
	g_free(text);
	g_free(expected);
	g_clear_pointer(&current, g_key_file_unref);
	return same;
}

/* EN: Save source markers and scenario outcomes from this trial, omitting prior model evidence.
 * RU: Сохраняет метки и результаты сценариев этого прогона без наблюдений прежних попыток. */
static void record_locations(GKeyFile *report, const gchar *group, const gchar *output)
{
	GString *locations = g_string_new(NULL);
	GString *cases = g_string_new(NULL);
	GString *matrix = g_string_new(NULL);
	gchar **rows = g_strsplit(output, "\n", -1);
	for (guint n = 0, count = 0; rows[n]; n++)
	{
		if (g_str_has_prefix(rows[n], "CASE-ENV\t") && matrix->len < 4096)
			g_string_append_printf(matrix, "%s\n", rows[n] + 9);
		if (g_str_has_prefix(rows[n], "BROWSER-CASE\t") && cases->len < 4096)
			g_string_append_printf(cases, "Browser\t%s\n", rows[n] + 13);
		else if (g_str_has_prefix(rows[n], "CASE\t") && cases->len < 4096)
			g_string_append_printf(cases, "Test\t%s\n", rows[n] + 5);
		if (count < 60 && g_str_has_prefix(rows[n], "SOURCE\t") && strlen(rows[n]) <= 1100)
		{
			g_string_append_printf(locations, "%s\n", rows[n]);
			count++;
		}
	}
	g_key_file_set_string(report, group, "locations", locations->str);
	g_key_file_set_string(report, group, "cases", cases->str);
	g_string_free(cases, TRUE);
	g_key_file_set_string(report, group, "matrix-environment", matrix->str);
	g_string_free(matrix, TRUE);
	g_strfreev(rows);
	g_string_free(locations, TRUE);
}

/* EN: Save revision as row n in report. The chosen row is recorded separately.
 * RU: Сохраняет revision в строку n отчёта report. Выбранная строка записывается отдельно. */
static void record_trial(GKeyFile *report, const Revision *revision, guint n, const gchar *evidence,
	const gchar *summary)
{
	gchar *group = g_strdup_printf("trial-%u", n);
	g_key_file_set_string(report, group, "id", revision->id);
	g_key_file_set_string(report, group, "commit", revision->tip);
	g_key_file_set_boolean(report, group, "review", revision->review);
	g_key_file_set_boolean(report, group, "passed", revision->trial.passed);
	g_key_file_set_integer(report, group, "build", revision->trial.build);
	g_key_file_set_integer(report, group, "gdb", revision->trial.debug);
	g_key_file_set_integer(report, group, "test", revision->trial.test);
	g_key_file_set_integer(report, group, "benchmark", revision->trial.benchmark);
	g_key_file_set_integer(report, group, "regression", revision->trial.regression);
	g_key_file_set_int64(report, group, "reference-median", revision->trial.reference_median);
	if (revision->reference && revision->trial.reference_median > 0)
		g_key_file_set_string(report, group, "reference-commit", revision->reference);
	if (revision->trial.profile)
	{
		g_key_file_set_string(report, group, "profile", revision->trial.profile);
		const gchar *peak = g_strstr_len(revision->trial.profile, -1, "PEAK-HEAP\t");
		if (peak)
			g_key_file_set_uint64(report, group, "peak-heap", g_ascii_strtoull(peak + 10, NULL, 10));
	}
	g_key_file_set_int64(report, group, "median", revision->trial.median);
	for (guint i = 0; i < G_N_ELEMENTS(revision->trial.samples); i++)
	{
		gchar *sample = g_strdup_printf("sample-%u", i);
		g_key_file_set_int64(report, group, sample, revision->trial.samples[i]);
		g_free(sample);
		sample = g_strdup_printf("reference-%u", i);
		g_key_file_set_int64(report, group, sample, revision->trial.reference[i]);
		g_free(sample);
	}
	GString *log = g_string_new(NULL);
	if (summary)
	{
		insight_ai_automatic_excerpt(log, summary, 8000);
		g_string_append(log, "\n\n");
	}
	insight_ai_automatic_excerpt(log, evidence, 18000);
	g_string_append(log, revision->trial.log->str);
	g_key_file_set_string(report, group, "log", log->str);
	record_locations(report, group, revision->trial.log->str);
	g_string_free(log, TRUE);
	g_free(group);
}

/* EN: Save run inputs from job to report so logs can be interpreted later.
 * RU: Записывает параметры job в report для последующего разбора результата. */
static void record_inputs(const InsightAiAutomatic *job, GKeyFile *report)
{
	g_key_file_set_string(report, "run", "question", job->question);
	g_key_file_set_string(report, "run", "base", job->base);
	g_key_file_set_string(report, "run", "id", job->id);
	g_key_file_set_int64(report, "run", "started", g_get_real_time());
	g_key_file_set_boolean(report, "run", "generate-regression", job->regression);
	g_key_file_set_boolean(report, "run", "collect-profile", job->profile);
	if (job->fixed_regression_path && job->fixed_regression_text)
	{
		g_key_file_set_string(report, "run", "regression-path", job->fixed_regression_path);
		g_key_file_set_string(report, "run", "regression-source", job->fixed_regression_text);
	}
	if (job->rules)
		g_key_file_set_string(report, "run", "rules", job->rules);
	g_key_file_set_string(report, "run", "cwd", job->cwd);
	g_key_file_set_string(report, "run", "build", job->build);
	g_key_file_set_string(report, "run", "test", job->test);
	if (job->test_suite)
		g_key_file_set_string(report, "run", "test-suite", job->test_suite);
	g_key_file_set_string(report, "run", "benchmark", job->benchmark);
	g_key_file_set_string(report, "run", "executable", job->executable);
	g_key_file_set_string(report, "run", "language", job->language);
	g_key_file_set_string(report, "run", "arguments", job->frozen_arguments ? job->frozen_arguments : job->argument_text);
	g_key_file_set_integer(report, "run", "timeout", job->timeout);
	g_key_file_set_integer(report, "run", "attempts", job->attempts);
}


/* EN: Save a recipe fingerprint that includes the frozen inputs and separately recorded environment.
 * RU: Сохраняет отпечаток настроек с закреплёнными входами и отдельный отпечаток окружения. */
static void record_environment(const InsightAiAutomatic *job, GKeyFile *report, GCancellable *cancel)
{
	GKeyFile *environment = insight_check_environment_capture(job->directory, cancel);
	gchar *profile = g_key_file_to_data(environment, NULL, NULL);
	gchar *stamp = g_compute_checksum_for_string(G_CHECKSUM_SHA256, profile, -1);
	g_key_file_set_string(report, "run", "environment", profile);
	g_key_file_set_string(report, "run", "environment-sha", stamp);
	const gchar *parts[] = {job->cwd, job->build, job->test_suite ? job->test_suite : job->test,
		job->executable, job->language, job->frozen_arguments ? job->frozen_arguments : job->argument_text,
		job->benchmark, job->rules ? job->rules : ""};
	GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
	for (guint n = 0; n < G_N_ELEMENTS(parts); n++)
		g_checksum_update(sum, (const guchar *)parts[n], strlen(parts[n]) + 1);
	for (guint n = 0; job->input_paths && job->input_paths[n]; n++)
	{
		gchar *object = g_strdup_printf("%s:files/%s", job->base, job->input_paths[n]);
		const gchar *args[] = {"rev-parse", "--verify", object, NULL};
		gchar *hash = insight_private_git_run(job->directory, args, NULL);
		if (hash)
			g_strstrip(hash);
		const gchar *state = hash ? hash : "(missing)";
		gchar *path_key = g_strdup_printf("path-%u", n);
		gchar *hash_key = g_strdup_printf("blob-%u", n);
		g_key_file_set_string(report, "inputs", path_key, job->input_paths[n]);
		g_key_file_set_string(report, "inputs", hash_key, state);
		g_free(path_key);
		g_free(hash_key);
		g_checksum_update(sum, (const guchar *)state, strlen(state) + 1);
		g_free(hash);
		g_free(object);
	}
	g_key_file_set_string(report, "run", "recipe-sha", g_checksum_get_string(sum));
	g_checksum_free(sum);
	g_free(stamp);
	g_free(profile);
	g_key_file_unref(environment);
}

/* EN: Record a comparability warning if job resumes in a different captured environment.
 * RU: Сохраняет отметку о сопоставимости, если job продолжен в другом окружении. */
static void check_resumed_environment(const InsightAiAutomatic *job, GKeyFile *report, GCancellable *cancel)
{
	GKeyFile *environment = insight_check_environment_capture(job->directory, cancel);
	gchar *profile = g_key_file_to_data(environment, NULL, NULL);
	gchar *before = g_key_file_get_string(report, "run", "environment", NULL);
	if (!g_cancellable_is_cancelled(cancel) && g_strcmp0(before, profile))
	{
		g_key_file_set_boolean(report, "run", "environment-changed", TRUE);
		insight_ai_control_event(job->control, "The recorded environment changed since the checkpoint", NULL);
	}
	g_free(before);
	g_free(profile);
	g_key_file_unref(environment);
}

/* EN: Reopen saved row n from report, requiring its branch tip still match the immutable result.
 * RU: Открывает сохранённую строку n отчёта report и проверяет, что вершина ветки совпадает с коммитом. */
static Revision *read_trial(const InsightAiAutomatic *job, GKeyFile *report, guint n)
{
	gchar *group = g_strdup_printf("trial-%u", n);
	gchar *id = g_key_file_get_string(report, group, "id", NULL);
	gchar *tip = g_key_file_get_string(report, group, "commit", NULL);
	gchar *current = insight_experiment_id_valid(id) ? insight_experiment_tip(job->directory, id) : NULL;
	Revision *revision = current && !g_strcmp0(current, tip) ? new_revision(job->directory, g_strdup(id), tip) : NULL;
	if (revision)
	{
		revision->review = g_key_file_get_boolean(report, group, "review", NULL);
		revision->trial.passed = g_key_file_get_boolean(report, group, "passed", NULL);
		revision->trial.build = g_key_file_get_integer(report, group, "build", NULL);
		revision->trial.debug = g_key_file_get_integer(report, group, "gdb", NULL);
		revision->trial.test = g_key_file_get_integer(report, group, "test", NULL);
		revision->trial.regression = g_key_file_get_integer(report, group, "regression", NULL);
		revision->trial.median = g_key_file_get_int64(report, group, "median", NULL);
		revision->trial.profile = g_key_file_get_string(report, group, "profile", NULL);
		gchar *log = g_key_file_get_string(report, group, "log", NULL);
		revision->trial.log = g_string_new(log);
		g_free(log);
	}
	g_free(current);
	g_free(id);
	g_free(tip);
	g_free(group);
	return revision;
}

/* EN: Restore finished trial rows from report into revisions, filling chosen or returning failure.
 * RU: Восстанавливает завершённые строки report в revisions, заполняет chosen либо сообщает о сбое. */
static gboolean restore_trials(const InsightAiAutomatic *job, GKeyFile *report, GPtrArray *revisions, gint *chosen)
{
	guint count = CLAMP(g_key_file_get_integer(report, "run", "count", NULL), 0, (gint)job->attempts + 1);
	for (guint n = 0; n < count; n++)
	{
		Revision *trial = read_trial(job, report, n);
		if (!trial)
			return FALSE;
		g_ptr_array_add(revisions, trial);
	}
	*chosen = CLAMP(g_key_file_get_integer(report, "run", "selected", NULL), -1, (gint)count - 1);
	return TRUE;
}
