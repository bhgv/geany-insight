/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Compare generated browser scenarios and relate observed functions to changed project symbols.
 * RU: Сравнивает варианты браузерных сценариев и связывает выполненные функции с изменёнными символами. */
#include "geany.h"
#include "insight-ai-investigation.h"
#include "insight-ai-automatic.h"
#include "insight-experiment-graph-data.h"
#include "insight-i18n.h"
#include <glib/gstdio.h>
#include <string.h>

/* EN: Add the observed function entries matching snapshot's changed functions to output for commit's run.
 * Source markers are included only for the candidate side. Shorter excerpts retain the case and function names.
 * RU: Добавляет к output выполненные функции, совпадающие с изменениями snapshot.
 * Для сравниваемой версии добавляет метки исходника. Сохраняет имена сценариев и функций. */
static void record_coverage(GString *output, const gchar *log, GArray *impact, guint side)
{
	gchar **rows = g_strsplit(log, "\n", -1);
	for (guint n = 0; rows[n]; n++)
	{
		if (g_str_has_prefix(rows[n], "BROWSER-CASE\t") || g_str_has_prefix(rows[n], "BROWSER-FAIL\t") ||
			g_str_has_prefix(rows[n], "BROWSER-TOOL\t"))
			g_string_append_printf(output, "%s\n", rows[n]);
		if (!g_str_has_prefix(rows[n], "BROWSER-COVERAGE\t"))
			continue;
		gchar **fields = g_strsplit(rows[n], "\t", 5);
		if (g_strv_length(fields) == 5)
		{
			guint64 line = g_ascii_strtoull(fields[3], NULL, 10);
			for (guint i = 0; i < impact->len; i++)
			{
				const InsightGraphImpact *mark = &g_array_index(impact, InsightGraphImpact, i);
				if (mark->kind != GRAPH_FUNCTION || mark->side != side || strcmp(mark->path, fields[2]) ||
					strcmp(mark->label, fields[4]))
					continue;
				g_string_append_printf(output, "%s · %s · %s:%" G_GUINT64_FORMAT " · %s\n",
					insight_tr("Executed changed function"), fields[1], fields[2], line, fields[4]);
				if (side)
					g_string_append_printf(output, "SOURCE\t%s\t%" G_GUINT64_FORMAT "\n", fields[2], line);
				break;
			}
		}
		g_strfreev(fields);
	}
	g_strfreev(rows);
}

/* EN: Generate the suite at file using job's frozen scenario and selected case. cancel terminates the helper.
 * RU: Создаёт набор в file из закреплённого сценария job. cancel прерывает помощника. */
static gboolean generate_suite(Investigation *job, const gchar *scenario, const gchar *file, GCancellable *cancel)
{
	InsightAiAutomatic *recipe = job->recipe;
	gchar *folder = g_path_get_dirname(recipe->debug_helper);
	gchar *helper = g_build_filename(folder, "ai_reduce_browser_scenario.py", NULL);
	const gchar *args[] = {recipe->python, "-I", helper, scenario, job->scenario_case, "--variants", file, NULL};
	gint status;
	gchar *output = insight_ai_automatic_process(recipe->directory, NULL, args, 10, cancel, &status, NULL);
	if (status)
		insight_ai_automatic_append_log(job->log, "Browser scenarios", status, output);
	g_free(output);
	g_free(helper);
	g_free(folder);
	return status == 0;
}

/* EN: Run the identical suite and report per-case outcomes, observing the saved revisions' graph.
 * RU: Выполняет одинаковый набор и пишет исходы сценариев, сопоставляя их с графом сохранённых версий. */
static gboolean compare_suite(Investigation *job, const gchar *file, GCancellable *cancel)
{
	InsightAiAutomatic recipe = *job->recipe;
	GPtrArray *argv = g_ptr_array_new();
	for (guint n = 0; recipe.arguments && recipe.arguments[n]; n++)
	{
		if (!strcmp(recipe.arguments[n], "--scenario"))
		{
			n++;
			continue;
		}
		if (strcmp(recipe.arguments[n], "--coverage"))
			g_ptr_array_add(argv, recipe.arguments[n]);
	}
	g_ptr_array_add(argv, "--scenario");
	g_ptr_array_add(argv, (gpointer)file);
	g_ptr_array_add(argv, "--coverage");
	g_ptr_array_add(argv, NULL);
	recipe.arguments = (gchar **)argv->pdata;
	const gchar *commits[] = {job->base, job->tip};
	GHashTable *changed = insight_graph_changed_paths(recipe.directory, job->base, job->tip, cancel);
	InsightGraphSnapshot *snapshots[2] = {NULL, NULL};
	if (changed)
		for (guint side = 0; side < 2; side++)
		{
			snapshots[side] = insight_graph_snapshot_load(recipe.directory, commits[side], changed, cancel);
			if (snapshots[side])
				insight_graph_collect(snapshots[side], cancel);
		}
	GArray *impact = snapshots[0] && snapshots[1] ? insight_graph_impact(snapshots[0], snapshots[1]) :
		g_array_new(FALSE, FALSE, sizeof(InsightGraphImpact));
	for (guint n = 0; n < impact->len && n < 180; n++)
	{
		const InsightGraphImpact *row = &g_array_index(impact, InsightGraphImpact, n);
		if (row->kind == GRAPH_TEST || row->kind == GRAPH_CALLER || row->kind == GRAPH_FILE)
		{
			g_string_append_printf(job->log, "%s · %s:%u · %s\n", insight_tr(row->kind == GRAPH_TEST ?
				"Related test from graph" : row->kind == GRAPH_CALLER ? "Affected caller" : "Changed file"),
				row->path, row->line, row->label);
			if (row->side)
				g_string_append_printf(job->log, "SOURCE\t%s\t%u\n", row->path, row->line);
		}
	}
	gboolean available = TRUE;
	for (guint side = 0; side < 2 && !g_cancellable_is_cancelled(cancel); side++)
	{
		InsightAiTrial trial = {0};
		insight_ai_automatic_evaluate(&recipe, commits[side], &trial, NULL, cancel);
		g_string_append_printf(job->log, "\n%s %s\n", insight_tr(side ? "Candidate revision" : "Base revision"), commits[side]);
		record_coverage(job->log, trial.log->str, impact, side);
		if (trial.debug != 0 && trial.debug != 1)
		{
			available = FALSE;
			insight_ai_automatic_append_log(job->log, "Browser", trial.debug, trial.log->str);
		}
		insight_ai_automatic_remove_checkout(recipe.directory, &trial.copy);
		g_string_free(trial.log, TRUE);
	}
	g_array_unref(impact);
	for (guint side = 0; side < 2; side++)
		if (snapshots[side])
			insight_graph_snapshot_free(snapshots[side]);
	g_clear_pointer(&changed, g_hash_table_unref);
	g_ptr_array_unref(argv);
	return available && !g_cancellable_is_cancelled(cancel);
}

/* EN: Compare mutations of the selected saved browser case without altering inputs or project branches.
 * RU: Сравнивает варианты выбранного сценария браузера без изменения исходных данных или веток проекта. */
void insight_ai_assurance_browser(Investigation *job, GCancellable *cancel)
{
	const gchar *source = NULL;
	for (guint n = 1; job->recipe->arguments && job->recipe->arguments[n]; n++)
		if (!strcmp(job->recipe->arguments[n - 1], "--scenario"))
		{
			source = job->recipe->arguments[n];
			break;
		}
	gchar *folder = source ? g_dir_make_tmp("geany-browser-variants-XXXXXX", NULL) : NULL;
	if (folder)
	{
		gchar *file = g_build_filename(folder, "variants.json", NULL);
		job->success = generate_suite(job, source, file, cancel) && compare_suite(job, file, cancel) &&
			g_file_get_contents(file, &job->scenario, NULL, NULL);
		g_unlink(file);
		g_free(file);
		g_rmdir(folder);
	}
	else
		g_string_append(job->log, "Choose a Chromium report with a saved --scenario.\n");
	g_free(folder);
}
