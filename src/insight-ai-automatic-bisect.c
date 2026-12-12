/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Locate the first reproducibly bad revision using a private Git bisect worktree.
 * RU: Ищет первую воспроизводимо сбойную версию через git bisect в отдельной копии. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include "insight-ai-investigation.h"
#include "insight-ai-change-git.h"
#include "insight-ai-language-debug.h"
#include "insight-diff.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include <string.h>

typedef struct
{
	InsightAiAutomatic *recipe;
	gchar *good, *bad, *culprit, *regression_path, *regression_text;
	guint repeats, phase;
	GString *journal;
	gchar *source_log, *evidence;
	GtkWidget *dialog, *status, *details, *sources, *files;
	GKeyFile *record;
} Bisect;

enum { BISECT_PATCH = 1, BISECT_FIX = 2, BISECT_INVESTIGATE = 3 };
enum { SEARCH_BUILD, SEARCH_DEBUG, SEARCH_TEST, SEARCH_REGRESSION };

/* EN: Release data's immutable inputs, worker result and recipe.
 * RU: Освобождает исходные параметры, результаты и настройки data. */
static void free_bisect(gpointer data)
{
	Bisect *job = data;
	insight_ai_automatic_free(job->recipe);
	g_free(job->good);
	g_free(job->bad);
	g_free(job->culprit);
	g_free(job->regression_path);
	g_free(job->regression_text);
	g_free(job->source_log);
	g_free(job->evidence);
	g_string_free(job->journal, TRUE);
	g_key_file_unref(job->record);
	g_free(job);
}

/* EN: Get the chosen stage status from trial, classifying a failed prerequisite as untestable for phase.
 * RU: Читает код этапа phase из trial. Ошибка предыдущего обязательного этапа делает версию непроверяемой. */
static gint check_status(const InsightAiTrial *trial, guint phase)
{
	if (phase == SEARCH_BUILD)
		return trial->build;
	if (trial->build != 0 && trial->build != STEP_SKIPPED)
		return STEP_SKIPPED;
	if (phase == SEARCH_DEBUG)
		return trial->debug;
	if (phase == SEARCH_REGRESSION)
		return trial->regression == 3 ? 1 : trial->regression == 0 ? 0 : STEP_SKIPPED;
	return trial->test;
}

/* EN: Verify commit repeatedly under job. Return good/bad or skip when results disagree or cannot run.
 * RU: Повторно проверяет commit для job. Возвращает good/bad либо skip при противоречии или сбое запуска. */
static const gchar *classify(Bisect *job, const gchar *commit, GCancellable *cancel)
{
	gboolean seen_good = FALSE, seen_bad = FALSE, unknown = FALSE;
	InsightAiRegression regression = {job->regression_path, job->regression_text};
	for (guint n = 0; n < job->repeats && !g_cancellable_is_cancelled(cancel); n++)
	{
		InsightAiTrial trial = {0};
		insight_ai_automatic_evaluate(job->recipe, commit, &trial,
			job->phase == SEARCH_REGRESSION ? &regression : NULL, cancel);
		gint result = check_status(&trial, job->phase);
		seen_good |= result == 0;
		seen_bad |= result > 0 && result != 124 && result != 126 && result != 127;
		unknown |= result < 0 || result == 124 || result == 126 || result == 127;
		g_string_append_printf(job->journal, "%.12s · %u/%u · %d\n", commit, n + 1, job->repeats, result);
		gsize size = trial.log->len;
		if (result > 0 && !unknown && size)
		{
			g_free(job->source_log);
			g_free(job->evidence);
			job->source_log = g_strdup(trial.log->str);
			const gchar *tail = trial.log->str + (size > 6000 ? size - 6000 : 0);
			while ((*tail & 0xC0) == 0x80)
				tail++;
			job->evidence = g_strdup(tail);
		}
		insight_ai_automatic_remove_checkout(job->recipe->directory, &trial.copy);
		g_string_free(trial.log, TRUE);
	}
	const gchar *result = unknown || (seen_good == seen_bad) || g_cancellable_is_cancelled(cancel) ?
		"skip" : seen_good ? "good" : "bad";
	g_string_append_printf(job->journal, "%.12s · %s\n", commit, result);
	return result;
}

/* EN: Check that good is on bad's first-parent chain inside directory, with no external Git access.
 * RU: Проверяет, что good лежит на цепочке первых родителей bad внутри directory. */
static gboolean on_first_parent(const gchar *directory, const gchar *good, const gchar *bad)
{
	const gchar *args[] = {"rev-list", "--first-parent", "--max-count=10000", bad, NULL};
	gchar *text = insight_private_git_run(directory, args, NULL);
	gchar **rows = g_strsplit(text ? text : "", "\n", -1);
	gboolean found = g_strv_contains((const gchar *const *)rows, good) && strcmp(good, bad);
	g_strfreev(rows);
	g_free(text);
	return found;
}

/* EN: Parse the first-bad record emitted in log by git bisect.
 * RU: Извлекает запись о первом сбойном коммите из журнала log git bisect. */
static gchar *first_bad(const gchar *log)
{
	gchar **lines = g_strsplit(log ? log : "", "\n", -1);
	gchar *result = NULL;
	for (guint n = 0; lines[n]; n++)
	{
		if (!g_str_has_prefix(lines[n], "# first "))
			continue;
		const gchar *left = strchr(lines[n], '['), *right = left ? strchr(left, ']') : NULL;
		gchar *candidate = right ? g_strndup(left + 1, right - left - 1) : NULL;
		if (insight_private_git_object_id(candidate))
		{
			result = candidate;
			break;
		}
		g_free(candidate);
	}
	g_strfreev(lines);
	return result;
}

/* EN: Run git bisect for data in one private worktree, preserving ambiguity and cancellation in the log.
 * RU: Запускает git bisect для data в отдельной копии и сохраняет неопределённость и отмену в журнале. */
static void bisect_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	Bisect *job = data;
	const gchar *directory = job->recipe->directory;
	gchar *id = g_uuid_string_random();
	gchar *tree = insight_experiment_worktree(directory, id, TRUE);
	gboolean checked = FALSE;
	if (!on_first_parent(directory, job->good, job->bad))
		g_string_append(job->journal, "The good revision must be on the bad revision's first-parent history.\n");
	else if (strcmp(classify(job, job->good, cancel), "good") || strcmp(classify(job, job->bad, cancel), "bad"))
		g_string_append(job->journal, "The selected good and bad endpoints did not reproduce consistently.\n");
	else
		checked = insight_experiment_checkout(directory, id, job->bad);
	if (checked)
	{
		const gchar *start[] = {"bisect", "start", "--first-parent", "--no-checkout", job->bad, job->good, NULL};
		const gchar *history[] = {"bisect", "log", NULL};
		gchar *started = insight_experiment_worktree_run(directory, tree, start);
		for (guint n = 0; started && n < 128 && !g_cancellable_is_cancelled(cancel); n++)
		{
			gchar *log = insight_experiment_worktree_run(directory, tree, history);
			job->culprit = first_bad(log);
			if (job->culprit)
			{
				g_string_append_printf(job->journal, "\n%s", log);
				g_free(log);
				break;
			}
			g_free(log);
			const gchar *where[] = {"rev-parse", "--verify", "BISECT_HEAD", NULL};
			gchar *commit = insight_experiment_worktree_run(directory, tree, where);
			if (!commit || !insight_private_git_object_id(g_strstrip(commit)))
			{
				g_free(commit);
				break;
			}
			const gchar *outcome = classify(job, commit, cancel);
			const gchar *mark[] = {"bisect", outcome, commit, NULL};
			g_free(started);
			started = !g_cancellable_is_cancelled(cancel) ? insight_experiment_worktree_run(directory, tree, mark) : NULL;
			g_free(commit);
		}
		g_free(started);
		if (!job->culprit)
		{
			gchar *log = insight_experiment_worktree_run(directory, tree, history);
			if (log)
				g_string_append_printf(job->journal, "\n%s", log);
			g_free(log);
		}
		if (job->culprit && strcmp(classify(job, job->culprit, cancel), "bad"))
			g_clear_pointer(&job->culprit, g_free);
		const gchar *end[] = {"bisect", "reset", NULL};
		g_free(insight_experiment_worktree_run(directory, tree, end));
		insight_experiment_remove_checkout(directory, id);
	}
	if (!job->culprit)
		g_string_append(job->journal, "\nNo unique reproducible first-bad revision was found.\n");
	if (job->evidence)
		g_string_append_printf(job->journal, "\n%s", job->evidence);
	GKeyFile *result = g_key_file_new();
	g_key_file_set_string(result, "search", "good", job->good);
	g_key_file_set_string(result, "search", "bad", job->bad);
	g_key_file_set_string(result, "search", "log", job->journal->str);
	if (job->culprit)
		g_key_file_set_string(result, "search", "commit", job->culprit);
	insight_experiment_store(directory, "automatic-bisect", id, result);
	g_key_file_unref(result);
	g_free(tree);
	g_free(id);
	g_task_return_boolean(task, job->culprit != NULL);
}

/* EN: Fill the result's path list with files changed from the culprit's first parent.
 * RU: Заполняет список путями, изменёнными относительно первого родителя сбойного коммита. */
static void bisect_files(Bisect *job)
{
	gchar *parent = g_strconcat(job->culprit, "^1", NULL);
	const gchar *args[] = {"diff", "--name-only", "-z", parent, job->culprit, "--", "files", NULL};
	GSubprocess *child = insight_private_git_spawn(job->recipe->directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	GBytes *output = NULL;
	if (child && g_subprocess_communicate(child, NULL, NULL, &output, NULL, NULL) && g_subprocess_get_successful(child))
	{
		gsize size;
		const gchar *data = g_bytes_get_data(output, &size);
		for (gsize offset = 0, count = 0; offset < size && count < 256; count++)
		{
			const gchar *name = data + offset;
			const gchar *end = memchr(name, 0, size - offset);
			if (!end)
				break;
			if (g_str_has_prefix(name, "files/") && insight_ai_language_relative(name + 6, FALSE))
				gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(job->files), name, name + 6);
			offset = end - data + 1;
		}
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(job->files), 0);
	g_clear_pointer(&output, g_bytes_unref);
	g_clear_object(&child);
	g_free(parent);
}

/* EN: Display task result and source links in object if its dialog is still open. data is unused.
 * RU: Показывает result и ссылки на исходники в object, пока диалог открыт. data не используется. */
static void bisect_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	Bisect *job = g_task_get_task_data(G_TASK(result));
	gboolean found = g_task_propagate_boolean(G_TASK(result), NULL);
	if (g_object_get_data(object, "bisect-closed"))
		return;
	gtk_label_set_text(GTK_LABEL(job->status), found ? job->culprit : insight_tr("No unique first-bad revision"));
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(job->details)), job->journal->str, -1);
	if (found)
	{
		bisect_files(job);
		insight_ai_debug_sources_update(job->sources, job->culprit, job->source_log);
		gtk_dialog_set_response_sensitive(GTK_DIALOG(job->dialog), BISECT_FIX, TRUE);
		gtk_dialog_set_response_sensitive(GTK_DIALOG(job->dialog), BISECT_INVESTIGATE, TRUE);
		gtk_dialog_set_response_sensitive(GTK_DIALOG(job->dialog), BISECT_PATCH,
			gtk_combo_box_get_active(GTK_COMBO_BOX(job->files)) >= 0);
	}
}

/* EN: Cancel the task held by data if dialog closes before it finishes.
 * RU: Отменяет задачу data, если диалог dialog закрыт до завершения. */
static void bisect_closed(GtkWidget *dialog, gpointer data)
{
	g_object_set_data(G_OBJECT(dialog), "bisect-closed", GINT_TO_POINTER(1));
	g_cancellable_cancel(data);
}

/* EN: Open both immutable versions of job's chosen source file in a child diff window.
 * RU: Показывает обе сохранённые версии выбранного файла job в дочернем окне диффа. */
static void culprit_diff(Bisect *job)
{
	const gchar *entry = gtk_combo_box_get_active_id(GTK_COMBO_BOX(job->files));
	if (!entry)
		return;
	gchar *parent = g_strconcat(job->culprit, "^1", NULL);
	const gchar *args[] = {"rev-parse", "--verify", parent, NULL};
	gchar *base = insight_private_git_run(job->recipe->directory, args, NULL);
	gchar *before = base ? insight_ai_change_git_show(job->recipe->directory, g_strstrip(base), entry) : NULL;
	gchar *after = insight_ai_change_git_show(job->recipe->directory, job->culprit, entry);
	if (before || after)
	{
		GtkWidget *window = insight_diff_show_project_history(job->dialog, entry + 6, before, after, job->culprit);
		if (window)
		{
			gtk_window_set_modal(GTK_WINDOW(window), TRUE);
			gtk_window_set_destroy_with_parent(GTK_WINDOW(window), TRUE);
		}
	}
	g_free(before);
	g_free(after);
	g_free(base);
	g_free(parent);
}

/* EN: Start job in a progress dialog under parent. It owns job after the worker starts.
 * RU: Запускает job в диалоге parent. После старта потока диалог владеет job. */
static void run_bisect(GtkWidget *parent, Bisect *job)
{
	job->dialog = gtk_dialog_new_with_buttons(insight_tr("Regression search"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE,
		insight_tr("Show source diff"), BISECT_PATCH, insight_tr("Fix in a new AI experiment…"), BISECT_FIX,
		insight_tr("Investigate saved revisions…"), BISECT_INVESTIGATE, NULL);
	gtk_widget_set_name(job->dialog, "insight-ai-bisect-result");
	gtk_widget_set_name(gtk_dialog_get_widget_for_response(GTK_DIALOG(job->dialog), BISECT_FIX),
		"insight-ai-bisect-fix");
	gtk_window_set_default_size(GTK_WINDOW(job->dialog), 860, 500);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(job->dialog), BISECT_PATCH, FALSE);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(job->dialog), BISECT_FIX, FALSE);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(job->dialog), BISECT_INVESTIGATE, FALSE);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(job->dialog));
	job->status = gtk_label_new(insight_tr("Checking saved revisions…"));
	gtk_widget_set_name(job->status, "insight-ai-bisect-status");
	gtk_box_pack_start(GTK_BOX(box), job->status, FALSE, FALSE, 8);
	job->details = gtk_text_view_new();
	gtk_widget_set_name(job->details, "insight-ai-bisect-log");
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(job->details), TRUE);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(job->details), FALSE);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), job->details);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	job->sources = insight_ai_debug_sources(GTK_WINDOW(job->dialog), job->recipe->directory);
	gtk_box_pack_start(GTK_BOX(box), job->sources, FALSE, TRUE, 0);
	job->files = gtk_combo_box_text_new();
	gtk_box_pack_start(GTK_BOX(box), job->files, FALSE, TRUE, 6);
	GCancellable *cancel = g_cancellable_new();
	g_signal_connect(job->dialog, "destroy", G_CALLBACK(bisect_closed), cancel);
	GTask *task = g_task_new(job->dialog, cancel, bisect_ready, NULL);
	g_task_set_task_data(task, job, free_bisect);
	g_task_run_in_thread(task, bisect_worker);
	gtk_widget_show_all(job->dialog);
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(job->dialog))) == BISECT_PATCH)
		culprit_diff(job);
	gtk_widget_destroy(job->dialog);
	if (response == BISECT_INVESTIGATE && job->culprit)
	{
		gchar *first_parent = g_strconcat(job->culprit, "^1", NULL);
		const gchar *args[] = {"rev-parse", "--verify", first_parent, NULL};
		gchar *base = insight_private_git_run(job->recipe->directory, args, NULL);
		insight_ai_investigation_show(parent, job->recipe->project, job->recipe->root, job->recipe->directory,
			job->record, base ? g_strstrip(base) : job->good, job->culprit, job->phase);
		g_free(base);
		g_free(first_parent);
	}
	if (response == BISECT_FIX && job->culprit)
		insight_ai_automatic_resume_recipe(job->recipe->project, job->recipe->root,
			job->culprit, job->record, job->evidence);
	g_object_unref(task);
	g_object_unref(cancel);
}

/* EN: Select two commits and a check from record to search in project/root using directory's private Git history.
 * RU: Выбирает два коммита и проверку из record для project/root в закрытой истории directory. */
void insight_ai_automatic_bisect(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, GKeyFile *record, const gchar *suggested)
{
	Bisect *job = g_new0(Bisect, 1);
	job->recipe = g_new0(InsightAiAutomatic, 1);
	job->recipe->project = g_strdup(project);
	job->recipe->root = g_strdup(root);
	job->recipe->directory = g_strdup(directory);
	job->record = g_key_file_ref(record);
	job->journal = g_string_new(NULL);
	if (!insight_ai_automatic_restore_recipe(job->recipe, record, NULL))
	{
		free_bisect(job);
		return;
	}
	insight_ai_automatic_local_recipe(job->recipe);
	job->recipe->profile = FALSE;
	job->regression_path = g_key_file_get_string(record, "run", "regression-path", NULL);
	job->regression_text = g_key_file_get_string(record, "run", "regression-source", NULL);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Find the first bad commit…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Search"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-bisect-options");
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkWidget *good = gtk_combo_box_text_new_with_entry(), *bad = gtk_combo_box_text_new_with_entry();
	GtkWidget *picked = gtk_combo_box_text_new();
	gtk_widget_set_name(good, "insight-ai-bisect-good");
	gtk_widget_set_name(bad, "insight-ai-bisect-bad");
	const gchar *checks[] = {"Build", "Debugger", "Test", "Regression"};
	const gboolean present[] = {*job->recipe->build != 0, *job->recipe->executable != 0, *job->recipe->test != 0,
		job->regression_path && job->regression_text};
	for (guint n = 0; n < G_N_ELEMENTS(checks); n++)
	{
		if (present[n])
		{
			gchar id[] = {(gchar)('0' + n), 0};
			gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(picked), id, insight_tr(checks[n]));
			gtk_combo_box_set_active_id(GTK_COMBO_BOX(picked), id);
		}
	}
	gchar *tip = suggested ? g_strdup(suggested) : insight_experiment_tip(directory, NULL);
	if (insight_private_git_object_id(tip))
	{
		const gchar *args[] = {"log", "--first-parent", "-100", "--format=%H%x09%s", tip, NULL};
		gchar *history = insight_private_git_run(directory, args, NULL);
		gchar **rows = g_strsplit(history ? history : "", "\n", -1);
		for (guint n = 0; rows[n] && *rows[n]; n++)
		{
			gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(good), rows[n]);
			gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(bad), rows[n]);
		}
		g_strfreev(rows);
		g_free(history);
		gtk_combo_box_set_active(GTK_COMBO_BOX(bad), 0);
	}
	g_free(tip);
	GtkWidget *repeat = gtk_spin_button_new_with_range(2, 5, 1);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(repeat), 3);
	GtkWidget *widgets[] = {good, bad, picked, repeat};
	const gchar *labels[] = {"Known good revision", "Known bad revision", "Check to reproduce", "Checks per revision"};
	for (guint n = 0; n < G_N_ELEMENTS(widgets); n++)
	{
		gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr(labels[n])), FALSE, FALSE, 4);
		gtk_box_pack_start(GTK_BOX(box), widgets[n], FALSE, FALSE, 4);
	}
	gtk_widget_set_name(picked, "insight-ai-bisect-check");
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT,
		gtk_combo_box_get_active_id(GTK_COMBO_BOX(picked)) != NULL);
	gtk_widget_show_all(dialog);
	gboolean accepted = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT;
	if (accepted)
	{
		job->good = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(good));
		job->bad = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(bad));
		gchar *ids[] = {job->good, job->bad};
		for (guint n = 0; n < G_N_ELEMENTS(ids); n++)
		{
			gchar *tab = ids[n] ? strchr(ids[n], '\t') : NULL;
			if (tab)
				*tab = '\0';
			accepted &= insight_private_git_object_id(ids[n]);
		}
		job->phase = (guint)(gtk_combo_box_get_active_id(GTK_COMBO_BOX(picked))[0] - '0');
		job->repeats = (guint)gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(repeat));
	}
	gtk_widget_destroy(dialog);
	if (accepted)
		run_bisect(parent, job);
	else
		free_bisect(job);
}
