/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Review a three-way merge and restore its full batch from private Git.
 * RU: Показывает трёхстороннее слияние и восстанавливает его целиком из закрытого Git. */
#include "geany.h"
#include "app.h"
#include "insight-ai-change-git.h"
#include "insight-ai-changes.h"
#include "insight-experiment-git.h"
#include "insight-experiment-advanced.h"
#include "insight-experiment-graph.h"
#include "insight-experiment-transfer.h"
#include "insight-experiment-transfer-data.h"
#include "insight-i18n.h"
#include "insight-project-git.h"
#include "project.h"
#include "ui_utils.h"
#include <string.h>

enum { MERGE_INCLUDE, MERGE_PATH, MERGE_STATUS, MERGE_CHANGE, MERGE_COLUMNS };

/* EN: Check that project and root still identify the current workspace.
 * RU: Проверяет, что project и root по-прежнему относятся к открытому проекту. */
static gboolean transfer_current(const gchar *project, const gchar *root)
{
	gchar *active = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(project, app->project->file_name) && !g_strcmp0(root, active);
	g_free(active);
	return same;
}

/* EN: Return the local ancestor shared by experiment tip and the saved project in directory.
 * RU: Возвращает общего предка tip эксперимента и сохранённого проекта из directory. */
static gchar *transfer_base(const gchar *directory, const gchar *tip)
{
	gchar *working = insight_experiment_tip(directory, NULL);
	const gchar *args[] = {"merge-base", working, tip, NULL};
	gchar *base = working ? insight_private_git_run(directory, args, NULL) : NULL;
	g_free(working);
	return base ? g_strstrip(base) : NULL;
}

/* EN: Return a scroll container for child with a minimum height.
 * RU: Возвращает контейнер прокрутки для child с минимальной высотой height. */
static GtkWidget *transfer_scroll(GtkWidget *child, gint height)
{
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_size_request(scroll, -1, height);
	gtk_container_add(GTK_CONTAINER(scroll), child);
	return scroll;
}

/* EN: Add a read-only or editable monospace text pane to box, headed by label with body text.
 * RU: Добавляет в box панель с моноширинным text и заголовком label, editable разрешает правку. */
static GtkTextBuffer *transfer_pane(GtkWidget *box, const gchar *label, const gchar *text, gboolean editable)
{
	GtkWidget *pane = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_box_pack_start(GTK_BOX(box), pane, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(pane), gtk_label_new(insight_tr(label)), FALSE, FALSE, 0);
	GtkWidget *editor = gtk_text_view_new();
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(editor), TRUE);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(editor), editable);
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(editor));
	gtk_text_buffer_set_text(buffer, text ? text : "", -1);
	gtk_box_pack_start(GTK_BOX(pane), transfer_scroll(editor, 210), TRUE, TRUE, 0);
	return buffer;
}

/* EN: Return a localized status for the current merge change.
 * RU: Возвращает локализованное состояние правки change. */
static const gchar *change_status(const TransferChange *change)
{
	if (change->unavailable)
		return insight_tr("Unavailable or destination occupied");
	if (change->conflict)
		return insight_tr("Resolve conflict…");
	return insight_tr(change->kind == 'R' ? "Rename" : change->kind == 'A' ? "Add" :
		change->kind == 'D' ? "Delete" : "Modify");
}

/* EN: Toggle the reviewed change at row_name in model. cell is unused.
 * RU: Переключает просмотренную правку row_name из model. cell не используется. */
static void toggle_change(G_GNUC_UNUSED GtkCellRendererToggle *cell, gchar *row_name, gpointer model)
{
	GtkTreeIter row;
	if (!gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(model), &row, row_name))
		return;
	TransferChange *change;
	gtk_tree_model_get(GTK_TREE_MODEL(model), &row, MERGE_CHANGE, &change, -1);
	if (!change->conflict && !change->unavailable)
		gtk_list_store_set(GTK_LIST_STORE(model), &row, MERGE_INCLUDE, (change->enabled = !change->enabled), -1);
}

/* EN: Preview row_path in tree before applying it, or let the user resolve its conflict in parent.
 * column is unused. Resolved text replaces the provisional merge result.
 * RU: Показывает row_path в tree до применения или разрешает конфликт в parent.
 * column не используется. Исправленный текст заменяет предварительный результат слияния. */
static void preview_change(GtkTreeView *tree, GtkTreePath *row_path, G_GNUC_UNUSED GtkTreeViewColumn *column,
	gpointer parent)
{
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter row;
	if (!gtk_tree_model_get_iter(model, &row, row_path))
		return;
	TransferChange *change;
	gchar *label;
	gtk_tree_model_get(model, &row, MERGE_CHANGE, &change, MERGE_PATH, &label, -1);
	if (change->unavailable)
	{
		g_free(label);
		return;
	}
	TransferFile *from = change->primary;
	TransferFile *to = change->destination ? change->destination : from;
	GtkWidget *dialog = gtk_dialog_new_with_buttons(label, GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	if (change->conflict)
		gtk_dialog_add_button(GTK_DIALOG(dialog),
			insight_tr(change->kind == 'D' ? "Confirm deletion" : "Use resolved text"), GTK_RESPONSE_ACCEPT);
	gtk_widget_set_name(dialog, "insight-experiment-merge-conflict");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 900, 520);
	GtkWidget *area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	if (change->conflict)
	{
		const gchar *message = change->kind == 'D' ? "The experiment deletes a file changed in the working project." :
			"Review the conflicting sections or the source removed in the working project.";
		gtk_box_pack_start(GTK_BOX(area), gtk_label_new(insight_tr(message)), FALSE, FALSE, 6);
	}
	GtkWidget *box = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
	gtk_box_pack_start(GTK_BOX(area), box, TRUE, TRUE, 0);
	GtkWidget *left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	GtkWidget *right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_paned_pack1(GTK_PANED(box), left, TRUE, FALSE);
	gtk_paned_pack2(GTK_PANED(box), right, TRUE, FALSE);
	transfer_pane(left, "Working project", from->before.text, FALSE);
	GtkTextBuffer *result = transfer_pane(right, "Merge result", to->after.text,
		change->conflict && change->kind != 'D');
	if (change->conflict && to->after.text)
	{
		GtkTextTag *marker = gtk_text_buffer_create_tag(result, NULL, "weight", PANGO_WEIGHT_BOLD, NULL);
		GtkTextIter start, end;
		gtk_text_buffer_get_start_iter(result, &start);
		do
		{
			end = start;
			if (!gtk_text_iter_ends_line(&end))
				gtk_text_iter_forward_to_line_end(&end);
			gchar *line = gtk_text_buffer_get_text(result, &start, &end, FALSE);
			if (g_str_has_prefix(line, "<<<<<<< ") || g_str_has_prefix(line, "||||||| ") ||
				!strcmp(line, "=======") || g_str_has_prefix(line, ">>>>>>> "))
				gtk_text_buffer_apply_tag(result, marker, &start, &end);
			g_free(line);
		}
		while (gtk_text_iter_forward_line(&start));
	}
	gtk_widget_show_all(dialog);
	while (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		GtkTextIter start, end;
		gtk_text_buffer_get_bounds(result, &start, &end);
		gchar *text = gtk_text_buffer_get_text(result, &start, &end, FALSE);
		gboolean resolved = strlen(text) <= TRANSFER_FILE_LIMIT && !g_str_has_prefix(text, "<<<<<<< Working project") &&
			!strstr(text, "\n<<<<<<< Working project") && !strstr(text, ">>>>>>> Experiment");
		if (resolved)
		{
			if (change->kind != 'D')
			{
				g_free(to->after.text);
				to->after.text = g_steal_pointer(&text);
			}
			change->conflict = FALSE;
			change->enabled = TRUE;
			gtk_list_store_set(GTK_LIST_STORE(model), &row, MERGE_INCLUDE, TRUE,
				MERGE_STATUS, change_status(change), -1);
		}
		g_free(text);
		if (resolved)
			break;
		GtkWidget *warning = gtk_message_dialog_new(GTK_WINDOW(dialog), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO,
			GTK_BUTTONS_OK, "%s", insight_tr("Resolve each marked block and keep the result within 1 MiB."));
		gtk_dialog_run(GTK_DIALOG(warning));
		gtk_widget_destroy(warning);
	}
	gtk_widget_destroy(dialog);
	g_free(label);
}

/* EN: Build a native table for plan with path operations, review state and inclusion toggles.
 * parent owns preview dialogs.
 * RU: Создаёт таблицу plan с операциями над путями, состоянием и переключателями.
 * parent — родитель окон просмотра. */
static GtkWidget *merge_table(GPtrArray *plan, GtkWidget *parent)
{
	GtkListStore *model = gtk_list_store_new(MERGE_COLUMNS, G_TYPE_BOOLEAN, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_POINTER);
	for (guint n = 0; n < plan->len; n++)
	{
		TransferChange *change = plan->pdata[n];
		gchar *primary = g_utf8_make_valid(change->primary->relative, -1);
		gchar *secondary = change->destination ? g_utf8_make_valid(change->destination->relative, -1) : NULL;
		gchar *path = secondary ? g_strdup_printf("%s → %s", primary, secondary) : g_strdup(primary);
		g_free(primary);
		g_free(secondary);
		gtk_list_store_insert_with_values(model, NULL, -1, MERGE_INCLUDE, change->enabled,
			MERGE_PATH, path, MERGE_STATUS, change_status(change), MERGE_CHANGE, change, -1);
		g_free(path);
	}
	GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
	gtk_widget_set_name(tree, "insight-experiment-merge-plan");
	GtkCellRenderer *check = gtk_cell_renderer_toggle_new();
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Include"), check,
		"active", MERGE_INCLUDE, NULL);
	g_signal_connect(check, "toggled", G_CALLBACK(toggle_change), model);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("File"),
		gtk_cell_renderer_text_new(), "text", MERGE_PATH, NULL);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Status"),
		gtk_cell_renderer_text_new(), "text", MERGE_STATUS, NULL);
	g_signal_connect(tree, "row-activated", G_CALLBACK(preview_change), parent);
	g_object_unref(model);
	return tree;
}

/* EN: Collect selected file operations from plan and validate the aggregate snapshot before saving.
 * RU: Собирает включённые операции plan и проверяет общий размер снимков перед сохранением. */
GPtrArray *insight_transfer_selection(GPtrArray *plan)
{
	GPtrArray *files = g_ptr_array_new();
	GHashTable *paths = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	gsize bytes = 0;
	for (guint n = 0; n < plan->len; n++)
	{
		TransferChange *change = plan->pdata[n];
		if (!change->enabled || change->conflict || change->unavailable)
			continue;
		if (change->destination)
			g_ptr_array_add(files, change->destination);
		g_ptr_array_add(files, change->primary);
	}
	for (guint n = 0; n < files->len; n++)
	{
		TransferFile *file = files->pdata[n];
		gsize before = file->before.text ? strlen(file->before.text) : 0;
		gsize after = file->after.text ? strlen(file->after.text) : 0;
		bytes += before + after;
		if (!g_hash_table_add(paths, g_utf8_casefold(file->relative, -1)) ||
			after > TRANSFER_FILE_LIMIT || bytes > 32 * 1024 * 1024)
		{
			g_ptr_array_set_size(files, 0);
			break;
		}
	}
	g_hash_table_unref(paths);
	return files;
}

/* EN: Stage the exact files with their AI request for project/root. Return an owned pending record or set error.
 * RU: Сохраняет точные files с запросом ИИ для project/root. Возвращает подготовленную запись либо заполняет error. */
GFile *insight_transfer_stage_ai(const gchar *project, const gchar *root, const gchar *request,
	const GPtrArray *files, GError **error)
{
	if (!request || !*request)
		return NULL;
	GKeyFile *batch = g_key_file_new();
	for (guint n = 0; n < files->len; n++)
	{
		TransferFile *file = files->pdata[n];
		gchar *path = g_build_filename(root, file->relative, NULL);
		insight_ai_changes_add(batch, path, file->before.text ? file->before.text : "",
			file->after.text ? file->after.text : "", !file->before.text);
		g_free(path);
	}
	GFile *pending = g_key_file_has_group(batch, "change") ? insight_ai_changes_stage(project, request, batch, error) : NULL;
	g_key_file_unref(batch);
	return pending;
}

/* EN: Stage the actual transferred AI edit with its request from experiment/tip in directory.
 * project/root identify the destination. files hold the merged texts; return NULL with error on failure.
 * RU: Подготавливает фактически переносимую правку ИИ с запросом из experiment/tip в directory.
 * project/root задают назначение, files содержит итог слияния. При сбое возвращает NULL с error. */
static GFile *stage_transferred_ai(const gchar *project, const gchar *root, const gchar *directory,
	const gchar *experiment, const gchar *tip, GPtrArray *files, GError **error)
{
	GKeyFile *workflow = insight_experiment_load(directory, "ai-experiments", experiment);
	if (!workflow)
		return NULL;
	gchar *commit = g_key_file_get_string(workflow, "workflow", "commit", NULL);
	gchar *request = g_key_file_get_string(workflow, "workflow", "request", NULL);
	GFile *pending = !g_strcmp0(commit, tip) ? insight_transfer_stage_ai(project, root, request, files, error) : NULL;
	g_free(commit);
	g_free(request);
	g_key_file_unref(workflow);
	return pending;
}

/* EN: Show plan under parent using title/summary and apply its selected files in project/root.
 * Save base/tip provenance in directory before writing. experiment enables impact review; return whether applied.
 * RU: Показывает plan в parent с title/summary и применяет выбранные файлы в project/root.
 * До записи сохраняет base/tip в directory. experiment включает оценку влияния. Возвращает результат применения. */
gboolean insight_transfer_review(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, const gchar *title, const gchar *summary, const gchar *base, const gchar *tip,
	const gchar *experiment, GPtrArray *plan)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr(title), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Transfer to disk"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-experiment-merge-dialog");
	if (experiment)
	{
		gtk_dialog_add_button(GTK_DIALOG(dialog), insight_tr("Review impact…"), GTK_RESPONSE_HELP);
		gtk_dialog_add_button(GTK_DIALOG(dialog), insight_tr("Check rehearsed merge…"), GTK_RESPONSE_APPLY);
	}
	gtk_window_set_default_size(GTK_WINDOW(dialog), 800, 480);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(summary), FALSE, FALSE, 6);
	gtk_box_pack_start(GTK_BOX(box),
		gtk_label_new(insight_tr("Double-click a file to preview it or resolve conflicting blocks.")), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), transfer_scroll(merge_table(plan, dialog), 220), TRUE, TRUE, 0);
	GtkWidget *notice = gtk_label_new("");
	gtk_label_set_line_wrap(GTK_LABEL(notice), TRUE);
	gtk_box_pack_start(GTK_BOX(box), notice, FALSE, FALSE, 6);
	gtk_widget_show_all(dialog);
	gboolean applied = FALSE;
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(dialog))) != GTK_RESPONSE_CANCEL && transfer_current(project, root))
	{
		if (response == GTK_RESPONSE_HELP && experiment)
		{
			insight_experiment_graph_show(dialog, directory, base, tip, experiment, root, TRUE);
			continue;
		}
		if (response == GTK_RESPONSE_APPLY && experiment)
		{
			GPtrArray *selected = insight_transfer_selection(plan);
			if (selected->len)
				insight_experiment_preview_check(dialog, directory, experiment, root, selected);
			else
				gtk_label_set_text(GTK_LABEL(notice), insight_tr("Select mergeable files before running the check."));
			g_ptr_array_unref(selected);
			continue;
		}
		if (response != GTK_RESPONSE_ACCEPT)
			break;
		GPtrArray *files = insight_transfer_selection(plan);
		GError *error = NULL;
		GFile *pending = files->len ? stage_transferred_ai(project, root, directory, experiment, tip, files, &error) : NULL;
		gchar *id = files->len && !error ? insight_transfer_save(directory, base, tip, files) : NULL;
		if (id && insight_transfer_files(root, files, FALSE, &error))
		{
			insight_transfer_publish(files, root, FALSE);
			ui_set_statusbar(FALSE, "%s", insight_tr("Changes transferred. A restore point is available."));
			applied = TRUE;
		}
		else
			gtk_label_set_text(GTK_LABEL(notice), error ? error->message : insight_tr(files->len ?
				"Could not save the transfer restore point." : "Select mergeable files within the 32 MiB transfer limit."));
		insight_ai_changes_finish(pending, applied);
		g_free(id);
		g_clear_error(&error);
		g_ptr_array_unref(files);
		if (applied)
			break;
	}
	gtk_widget_destroy(dialog);
	return applied;
}

/* EN: Review the committed experiment from directory against the active project and root under parent.
 * The file batch is explicitly written to disk and its full restore point is saved before any write.
 * RU: Показывает коммит experiment из directory относительно активных project и root в окне parent.
 * Подтверждённый пакет записывается на диск после сохранения полной точки восстановления. */
void insight_experiment_transfer_show(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, const gchar *experiment)
{
	if (!experiment || !transfer_current(project, root))
		return;
	insight_project_git_flush();
	gchar *tip = insight_experiment_tip(directory, experiment);
	gchar *base = tip ? transfer_base(directory, tip) : NULL;
	GPtrArray *plan = base ? insight_transfer_plan(directory, root, base, tip) : NULL;
	if (plan && plan->len)
	{
		gchar *summary = g_strdup_printf(insight_tr("Common ancestor %.12s · Experiment %.12s"), base, tip);
		insight_transfer_review(parent, project, root, directory, "Merge experiment…", summary, base, tip, experiment, plan);
		g_free(summary);
	}
	else
		ui_set_statusbar(TRUE, "%s", insight_tr(plan ? "The experiment has no changes from the common ancestor." :
			"Could not prepare the experiment merge. Review up to 128 changes at a time."));
	g_clear_pointer(&plan, g_ptr_array_unref);
	g_free(base);
	g_free(tip);
}

/* EN: List saved transfer refs from directory in combo, newest first by Git commit time.
 * RU: Загружает в combo точки переноса из directory, начиная с последних по времени Git. */
static void restore_points(const gchar *directory, GtkComboBoxText *combo)
{
	const gchar *args[] = {"for-each-ref", "--sort=-committerdate", "--count=200",
		"--format=%(objectname)%09%(refname:short)%09%(committerdate:short)",
		"refs/heads/experiment-transfers/", NULL};
	gchar *output = insight_private_git_run(directory, args, NULL);
	gchar **lines = g_strsplit(output ? output : "", "\n", -1);
	for (guint n = 0; lines[n] && *lines[n]; n++)
	{
		gchar **parts = g_strsplit(lines[n], "\t", 3);
		if (g_strv_length(parts) == 3)
		{
			gchar *label = g_strdup_printf("%s · %.12s", parts[2], parts[0]);
			gtk_combo_box_text_append(combo, parts[0], label);
			g_free(label);
		}
		g_strfreev(parts);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
	g_strfreev(lines);
	g_free(output);
}

/* EN: Confirm which files from snapshots will be restored under parent before changing the project.
 * RU: Подтверждает в parent перечень snapshots перед восстановлением файлов проекта. */
static gboolean confirm_restore(GtkWidget *parent, GPtrArray *snapshots)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Restore experiment transfer…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Restore files"), GTK_RESPONSE_ACCEPT, NULL);
	GtkWidget *area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gtk_widget_set_name(dialog, "insight-experiment-restore-preview");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 640, 380);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(area), box, TRUE, TRUE, 0);
	GString *list = g_string_new(NULL);
	for (guint n = 0; n < snapshots->len; n++)
	{
		TransferFile *file = snapshots->pdata[n];
		g_string_append_printf(list, "%s · %s\n", insight_tr(!file->before.text ? "Delete" :
			!file->after.text ? "Add" : "Modify"), file->relative);
	}
	transfer_pane(box, "Files to restore", list->str, FALSE);
	g_string_free(list, TRUE);
	gtk_widget_show_all(dialog);
	gboolean accepted = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT;
	gtk_widget_destroy(dialog);
	return accepted;
}

/* EN: Select a saved transfer under parent and restore it from directory if project and root still match.
 * RU: Выбирает перенос из directory в окне parent и восстанавливает его при совпадении project и root. */
void insight_experiment_transfer_restore(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory)
{
	if (!transfer_current(project, root))
		return;
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Restore experiment transfer…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Review files"), GTK_RESPONSE_ACCEPT, NULL);
	GtkWidget *combo = gtk_combo_box_text_new();
	gtk_widget_set_name(dialog, "insight-experiment-restore-dialog");
	restore_points(directory, GTK_COMBO_BOX_TEXT(combo));
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), combo, FALSE, FALSE, 12);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT,
		gtk_combo_box_get_active(GTK_COMBO_BOX(combo)) >= 0);
	gtk_widget_show_all(dialog);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		const gchar *commit = gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo));
		GPtrArray *snapshots = insight_transfer_load(directory, commit);
		if (snapshots && confirm_restore(dialog, snapshots) && transfer_current(project, root))
		{
			GError *error = NULL;
			if (insight_transfer_files(root, snapshots, TRUE, &error))
			{
				insight_transfer_publish(snapshots, root, TRUE);
				ui_set_statusbar(FALSE, "%s", insight_tr("Experiment transfer restored."));
			}
			else
				ui_set_statusbar(TRUE, "%s", error->message);
			g_clear_error(&error);
		}
		else if (!snapshots)
			ui_set_statusbar(TRUE, "%s", insight_tr("Could not read the transfer restore point."));
		g_clear_pointer(&snapshots, g_ptr_array_unref);
	}
	gtk_widget_destroy(dialog);
}
