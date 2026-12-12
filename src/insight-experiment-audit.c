/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Trace a project check from its output to source, an applied AI edit and a follow-up check.
 * RU: Связывает вывод проверки с исходником, применённой правкой ИИ и повторным запуском. */
#include "geany.h"
#include "../insight/desktop/glib_compat.h"
#include "document.h"
#include "editor.h"
#include "insight-ai-change-git.h"
#include "insight-ai-workspace.h"
#include "insight-diff.h"
#include "insight-editor-ai.h"
#include "insight-experiment-git.h"
#include "insight-experiment-advanced.h"
#include "insight-ai-language-debug.h"
#include "insight-experiment-environment.h"
#include "insight-experiment-run.h"
#include "insight-i18n.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include <string.h>

typedef struct
{
	gchar *directory, *id, *experiment;
} AuditTarget;

typedef struct
{
	gchar *directory, *experiment;
	gint64 first, last;
	GtkListStore *checks_model;
	GtkWidget *page, *checks, *locations, *log, *edits, *fix, *rerun;
	GtkListStore *diagnostics;
} AuditView;

enum { CHECK_TIME, CHECK_NAME, CHECK_STATUS, CHECK_COMMIT, CHECK_ID, CHECK_SORT, CHECK_COLUMNS };

/* EN: Free the run identity in data when its review window is closed.
 * RU: Освобождает сведения о проверке data при закрытии окна проверки. */
static void free_target(gpointer data)
{
	AuditTarget *target = data;
	g_free(target->directory);
	g_free(target->id);
	g_free(target->experiment);
	g_free(target);
}

/* EN: Save request and before/after for an AI application of review in doc, tied to the original run.
 * Return TRUE for normal documents too; error reports a failed audit write.
 * RU: Сохраняет request и before/after правки review в doc и связывает их с проверкой.
 * Для обычных документов возвращает TRUE, при сбое журнала заполняет error. */
gboolean insight_experiment_ai_record(GtkWidget *review, GeanyDocument *doc, const gchar *request, const gchar *before,
	const gchar *after, GError **error)
{
	AuditTarget *target = g_object_get_data(G_OBJECT(review), "insight-experiment-audit");
	if (!target)
		return TRUE;
	gchar *tree = insight_experiment_worktree(target->directory, target->experiment, FALSE);
	gchar *root = g_build_filename(tree, "files", NULL);
	gchar *relative = insight_ai_workspace_relative(root, doc->file_name);
	gchar *path = insight_experiment_source_path(root, relative, FALSE);
	GKeyFile *edit = g_key_file_new();
	g_key_file_set_string(edit, "edit", "run", target->id);
	g_key_file_set_string(edit, "edit", "path", relative ? relative : "");
	g_key_file_set_string(edit, "edit", "request", request ? request : "");
	g_key_file_set_string(edit, "edit", "before", before);
	g_key_file_set_string(edit, "edit", "after", after);
	gchar *id = g_uuid_string_random();
	gboolean ok = path && insight_experiment_store(target->directory, "check-edits", id, edit);
	if (!ok)
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not record the experiment AI edit.");
	g_free(id);
	g_key_file_unref(edit);
	g_free(path);
	g_free(relative);
	g_free(root);
	g_free(tree);
	return ok;
}

/* EN: Release data and its owned model. View widgets are owned by the page.
 * RU: Освобождает data и модель. Виджеты принадлежат странице. */
static void free_audit(gpointer data)
{
	AuditView *view = data;
	g_free(view->directory);
	g_free(view->experiment);
	g_object_unref(view->checks_model);
	g_object_unref(view->diagnostics);
	g_free(view);
}

/* EN: Return the allocated record id selected in view's checks table.
 * RU: Возвращает выделенный ID выбранной проверки в view. */
static gchar *selected_check(AuditView *view)
{
	GtkTreeModel *model;
	GtkTreeIter row;
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->checks));
	gchar *id = NULL;
	if (gtk_tree_selection_get_selected(selection, &model, &row))
		gtk_tree_model_get(model, &row, CHECK_ID, &id, -1);
	return id;
}

/* EN: Rebase absolute paths in output from run_root to work_root for diagnostic lookup.
 * RU: Заменяет абсолютный префикс run_root на work_root в output для поиска диагностик. */
static gchar *rebase_output(const gchar *output, const gchar *run_root, const gchar *work_root)
{
	gchar **parts = g_strsplit(output ? output : "", run_root, -1);
	gchar *mapped = g_strjoinv(work_root, parts);
	g_strfreev(parts);
	return mapped;
}

/* EN: Add a bounded list of links from output to experiment id for view; subdir is the build folder.
 * RU: Добавляет из output ограниченный список переходов к эксперименту id для view с каталогом subdir. */
static void populate_locations(AuditView *view, const gchar *check, const gchar *id, const gchar *subdir,
	const gchar *output)
{
	if (!insight_experiment_id_valid(id))
		return;
	gchar *worktree = insight_experiment_worktree(view->directory, id, FALSE);
	gchar *run_tree = insight_experiment_worktree(view->directory, check, TRUE);
	gchar *root = g_build_filename(worktree, "files", NULL);
	gchar *old = g_build_filename(run_tree, "files", NULL);
	gchar *cwd = g_build_filename(root, subdir ? subdir : "", NULL);
	gchar *mapped = rebase_output(output, old, root);
	gchar **lines = g_strsplit(mapped, "\n", -1);
	guint count = 0;
	for (guint n = 0; lines[n] && count < 100; n++)
	{
		gint number;
		gchar *file = insight_ai_diagnostics_anchor(lines[n], cwd, root, &number);
		gchar *relative = file ? insight_ai_workspace_relative(root, file) : NULL;
		gchar *safe = insight_experiment_source_path(root, relative, FALSE);
		if (safe)
		{
			gtk_list_store_insert_with_values(view->diagnostics, NULL, -1, 0, relative, 1, number, -1);
			count++;
		}
		g_free(safe);
		g_free(relative);
		g_free(file);
	}
	g_strfreev(lines);
	g_free(mapped);
	g_free(cwd);
	g_free(old);
	g_free(root);
	g_free(run_tree);
	g_free(worktree);
}

/* EN: Populate data for selection, including output, diagnostic links, and recorded AI corrections.
 * RU: Заполняет data по selection с выводом, ссылками диагностик и сохранёнными правками ИИ. */
static void select_check(G_GNUC_UNUSED GtkTreeSelection *selection, gpointer data)
{
	AuditView *view = data;
	gchar *id = selected_check(view);
	GKeyFile *record = insight_experiment_load(view->directory, "checks", id);
	gtk_list_store_clear(view->diagnostics);
	gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(view->edits));
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view->log));
	gtk_text_buffer_set_text(buffer, "", -1);
	gtk_widget_set_sensitive(view->fix, FALSE);
	gtk_widget_set_sensitive(view->rerun, record != NULL);
	if (!record)
	{
		g_free(id);
		return;
	}
	gchar *output = g_key_file_get_string(record, "run", "output", NULL);
	gchar *command = g_key_file_get_string(record, "run", "command", NULL);
	gchar *experiment = g_key_file_get_string(record, "run", "experiment", NULL);
	gchar *subdir = g_key_file_get_string(record, "run", "subdir", NULL);
	gchar *previous = g_key_file_get_string(record, "run", "previous", NULL);
	gchar *text = g_strdup_printf("%s\n%s%s\n\n%s", command ? command : "",
		previous ? "Previous check: " : "", previous ? previous : "", output ? output : "");
	gtk_text_buffer_set_text(buffer, text, -1);
	populate_locations(view, id, experiment, subdir, output);
	GtkTreeIter first;
	if (gtk_tree_model_get_iter_first(GTK_TREE_MODEL(view->diagnostics), &first))
		gtk_tree_selection_select_iter(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->locations)), &first);
	GPtrArray *edits = insight_experiment_records(view->directory, "check-edits");
	for (guint n = 0; n < edits->len; n++)
	{
		const gchar *key = edits->pdata[n];
		GKeyFile *edit = insight_experiment_load(view->directory, "check-edits", key);
		if (!edit)
			continue;
		gchar *owner = g_key_file_get_string(edit, "edit", "run", NULL);
		gchar *path = g_key_file_get_string(edit, "edit", "path", NULL);
		if (path && !g_strcmp0(owner, id))
			gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->edits), key, path);
		g_free(path);
		g_free(owner);
		g_key_file_unref(edit);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(view->edits), 0);
	g_ptr_array_unref(edits);
	g_free(text);
	g_free(previous);
	g_free(subdir);
	g_free(experiment);
	g_free(command);
	g_free(output);
	g_key_file_unref(record);
	g_free(id);
}

/* EN: Open the selected diagnostic in data's experiment, optionally requesting AI with that output.
 * RU: Открывает выбранную диагностику эксперимента data и при ask передаёт её вывод в ИИ. */
static void open_diagnostic(AuditView *view, gboolean ask)
{
	GtkTreeModel *model;
	GtkTreeIter row;
	if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(view->locations)), &model, &row))
		return;
	gchar *check = selected_check(view);
	GKeyFile *record = insight_experiment_load(view->directory, "checks", check);
	if (!record)
	{
		g_free(check);
		return;
	}
	gchar *id = g_key_file_get_string(record, "run", "experiment", NULL);
	gchar *tree = insight_experiment_worktree(view->directory, id, FALSE);
	gchar *root = tree ? g_build_filename(tree, "files", NULL) : NULL;
	gchar *relative;
	gint number;
	gtk_tree_model_get(model, &row, 0, &relative, 1, &number, -1);
	gchar *path = insight_experiment_source_path(root, relative, FALSE);
	gchar *native = path ? g_filename_from_utf8(path, -1, NULL, NULL, NULL) : NULL;
	GeanyDocument *doc = native ? document_open_file(native, FALSE, NULL, NULL) : NULL;
	if (DOC_VALID(doc) && number > 0 && number <= sci_get_line_count(doc->editor->sci))
	{
		editor_goto_pos(doc->editor, sci_get_position_from_line(doc->editor->sci, number - 1), TRUE);
		gtk_window_present(GTK_WINDOW(main_widgets.window));
		if (ask)
		{
			AuditTarget *target = g_new0(AuditTarget, 1);
			target->directory = g_strdup(view->directory);
			target->id = g_strdup(check);
			target->experiment = g_strdup(id);
			gchar *log = g_key_file_get_string(record, "run", "output", NULL);
			const gchar *context = log ? log : "";
			if (strlen(context) > 16000)
			{
				context += strlen(context) - 16000;
				while (((guchar)*context & 0xc0) == 0x80)
					context++;
			}
			GtkWidget *review = insight_editor_ai_open_diagnostics(path, number, context,
				insight_tr("Explain this experiment build error and propose a correction in the selected file."));
			if (review)
				g_object_set_data_full(G_OBJECT(review), "insight-experiment-audit", target, free_target);
			else
				free_target(target);
			g_free(log);
		}
	}
	g_free(native);
	g_free(path);
	g_free(relative);
	g_free(root);
	g_free(tree);
	g_free(id);
	g_key_file_unref(record);
	g_free(check);
}

/* EN: Activate a diagnostic row in tree from data. path and column are handled by the selection.
 * RU: Активирует строку диагностики в tree из data. path и column обработаны выбором. */
static void activate_diagnostic(G_GNUC_UNUSED GtkTreeView *tree, G_GNUC_UNUSED GtkTreePath *path,
	G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer data)
{
	open_diagnostic(data, FALSE);
}

/* EN: Start a source AI review from the diagnostic selected in data. button is unused.
 * RU: Запускает проверку ИИ для выбранной диагностики data. button не используется. */
static void fix_diagnostic(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	open_diagnostic(data, TRUE);
}

/* EN: Update the AI command for selection in data.
 * RU: Обновляет команду ИИ для selection в data. */
static void select_diagnostic(GtkTreeSelection *selection, gpointer data)
{
	AuditView *view = data;
	gtk_widget_set_sensitive(view->fix, gtk_tree_selection_count_selected_rows(selection) > 0);
}

/* EN: Reuse the selected run command in data from the current branch tip, or at the original commit for the exact-repeat button.
 * RU: Повторяет выбранную команду data на вершине ветки либо на исходном коммите по кнопке точного повтора. */
static void rerun_check(GtkButton *button, gpointer data)
{
	AuditView *view = data;
	gchar *id = selected_check(view);
	GKeyFile *record = insight_experiment_load(view->directory, "checks", id);
	if (record)
	{
		gchar *experiment = g_key_file_get_string(record, "run", "experiment", NULL);
		gchar *command = g_key_file_get_string(record, "run", "command", NULL);
		gchar *subdir = g_key_file_get_string(record, "run", "subdir", NULL);
		gboolean exact = g_object_get_data(G_OBJECT(button), "check-repeat-exact") != NULL;
		gchar *commit = exact ? g_key_file_get_string(record, "run", "commit", NULL) : NULL;
		if (commit)
			insight_experiment_run_commit_start(gtk_widget_get_toplevel(view->page), view->directory, experiment,
				commit, command, subdir, id);
		else if (!exact && insight_experiment_id_valid(experiment))
			insight_experiment_run_start(gtk_widget_get_toplevel(view->page), view->directory, experiment,
				command, subdir, id);
		g_free(commit);
		g_free(subdir);
		g_free(command);
		g_free(experiment);
		g_key_file_unref(record);
	}
	g_free(id);
}

static void fill_checks(GtkListStore *table, const gchar *directory, gint64 first, gint64 last,
	const gchar *experiment);

/* EN: Reload checks in data, retaining the selected run when it is still visible. button is unused.
 * RU: Перечитывает проверки в data и сохраняет выбор, если проверка ещё видна. button не используется. */
static void refresh_check(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AuditView *view = data;
	gchar *selected = selected_check(view);
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->checks));
	g_signal_handlers_block_by_func(selection, G_CALLBACK(select_check), view);
	gtk_list_store_clear(view->checks_model);
	fill_checks(view->checks_model, view->directory, view->first, view->last, view->experiment);
	GtkTreeModel *model = GTK_TREE_MODEL(view->checks_model);
	GtkTreeIter row;
	gboolean matched = FALSE;
	for (gboolean have = selected && gtk_tree_model_get_iter_first(model, &row); have;
		have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *id;
		gtk_tree_model_get(model, &row, CHECK_ID, &id, -1);
		matched = !g_strcmp0(id, selected);
		g_free(id);
		if (matched)
		{
			gtk_tree_selection_select_iter(selection, &row);
			break;
		}
	}
	if (!matched && gtk_tree_model_get_iter_first(model, &row))
		gtk_tree_selection_select_iter(selection, &row);
	g_signal_handlers_unblock_by_func(selection, G_CALLBACK(select_check), view);
	select_check(selection, view);
	g_free(selected);
}

/* EN: Display the saved AI correction selected in data, including its original request. button is unused.
 * RU: Показывает сохранённую правку ИИ из data вместе с её запросом. button не используется. */
static void open_correction(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AuditView *view = data;
	const gchar *id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->edits));
	GKeyFile *record = insight_experiment_load(view->directory, "check-edits", id);
	if (!record)
		return;
	gchar *path = g_key_file_get_string(record, "edit", "path", NULL);
	gchar *before = g_key_file_get_string(record, "edit", "before", NULL);
	gchar *after = g_key_file_get_string(record, "edit", "after", NULL);
	gchar *request = g_key_file_get_string(record, "edit", "request", NULL);
	if (path && before && after)
		insight_diff_show_ai_change(gtk_widget_get_toplevel(view->page), path, before, after, request);
	g_free(path);
	g_free(before);
	g_free(after);
	g_free(request);
	g_key_file_unref(record);
}

static GtkWidget *audit_scroll(GtkWidget *child, gint height);
#include "insight-experiment-check-diff.inc"
/* EN: Find the first failing revision from the check selected in data. button is unused.
 * RU: Ищет первый сбой для проверки, выбранной в data. button не используется. */
static void locate_regression(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AuditView *view = data;
	gchar *id = selected_check(view);
	g_object_ref(view->page);
	insight_experiment_regression_start(gtk_widget_get_toplevel(view->page), view->directory, id);
	g_free(id);
	g_object_unref(view->page);
}

/* EN: Show the environment captured for the selected run in data. button is unused.
 * RU: Показывает окружение выбранной проверки data. button не используется. */
static void check_environment(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AuditView *view = data;
	gchar *id = selected_check(view);
	insight_check_environment_show(gtk_widget_get_toplevel(view->page), view->directory, id);
	g_free(id);
}

/* EN: Choose which environment values to record for future checks in data. button is unused.
 * RU: Выбирает значения окружения для будущих проверок data. button не используется. */
static void configure_environment(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AuditView *view = data;
	insight_check_environment_configure(gtk_widget_get_toplevel(view->page), view->directory);
}

/* EN: Open the selected saved check in GDB from data. button is unused.
 * RU: Открывает выбранную проверку data в GDB. button не используется. */
static void debug_saved_check(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AuditView *view = data;
	gchar *id = selected_check(view);
	insight_experiment_debug_check(gtk_widget_get_toplevel(view->page), view->directory, id);
	g_free(id);
}

/* EN: Replay data's selected check in the Swift or Node debugger. button is unused.
 * RU: Повторяет выбранную проверку data в отладчике Swift или Node. button не используется. */
static void debug_language_check(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AuditView *view = data;
	gchar *id = selected_check(view);
	GKeyFile *record = insight_experiment_load(view->directory, "checks", id);
	if (record)
	{
		gchar *commit = g_key_file_get_string(record, "run", "commit", NULL);
		gchar *cwd = g_key_file_get_string(record, "run", "subdir", NULL);
		gchar *experiment = g_key_file_get_string(record, "run", "experiment", NULL);
		GKeyFile *settings = insight_experiment_load(view->directory, "ai-experiments", experiment);
		InsightAiAutomatic recipe = {0};
		if (settings)
		{
			recipe.language = g_key_file_get_string(settings, "language-debug", "backend", NULL);
			recipe.executable = g_key_file_get_string(settings, "language-debug", "entry", NULL);
			recipe.argument_text = g_key_file_get_string(settings, "language-debug", "arguments", NULL);
			recipe.build = g_key_file_get_string(settings, "checks", "command-0", NULL);
			recipe.cwd = g_key_file_get_string(settings, "checks", "subdir-0", NULL);
			g_key_file_unref(settings);
		}
		insight_ai_language_debug(gtk_widget_get_toplevel(view->page), view->directory, commit,
			NULL, recipe.build, recipe.cwd ? recipe.cwd : cwd, recipe.language ? &recipe : NULL);
		g_free(recipe.language);
		g_free(recipe.executable);
		g_free(recipe.argument_text);
		g_free(recipe.build);
		g_free(recipe.cwd);
		g_free(experiment);
		g_free(cwd);
		g_free(commit);
		g_key_file_unref(record);
	}
	g_free(id);
}

#include "insight-experiment-audit-page.inc"
