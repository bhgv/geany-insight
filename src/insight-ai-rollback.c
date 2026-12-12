/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Review inverse blocks from a saved AI batch and merge them with subsequent project edits.
 * RU: Показывает обратные блоки пакета ИИ и сливает их с последующими правками проекта. */
#include "geany.h"
#include "app.h"
#include "insight-ai-rollback.h"
#include "insight-ai-workspace.h"
#include "insight-experiment-git.h"
#include "insight-experiment-transfer-data.h"
#include "insight-i18n.h"
#include "insight-project-git.h"
#include "project.h"
#include "ui_utils.h"
#include "../insight/core/diff.h"
#include "../insight/desktop/project_db.h"
#include <string.h>

typedef struct
{
	gchar *path, *before, *after;
	InsightDiff diff;
	gboolean fallback, created;
	GArray *selected;
} InverseFile;

enum { PICK, LABEL, SOURCE, BLOCK, MIXED, PICK_COLUMNS };

/* EN: Release inverse input in data, including its selected blocks and diff storage.
 * RU: Освобождает данные обратной правки data, включая выбор блоков и сравнение. */
static void free_inverse(gpointer data)
{
	InverseFile *file = data;
	insight_diff_clear(&file->diff);
	g_array_unref(file->selected);
	g_free(file->path);
	g_free(file->before);
	g_free(file->after);
	g_free(file);
}

/* EN: Return one inverse block of file; index is zero-based and valid in selected.
 * RU: Возвращает обратный блок file. index — допустимый индекс от нуля в selected. */
static InsightDiffHunk inverse_hunk(const InverseFile *file, guint index)
{
	return file->fallback ? (InsightDiffHunk){0, strlen(file->after), 0, strlen(file->before)} :
		file->diff.hunks[index];
}

/* EN: Read selectable files in record under root using read on data. The caller owns the list.
 * RU: Читает через read с data выбираемые файлы record под root. Массив принадлежит вызывающему. */
static GPtrArray *inverse_files(const gchar *root, GKeyFile *record, InsightAiRollbackRead read, gpointer data)
{
	GPtrArray *files = g_ptr_array_new_with_free_func(free_inverse);
	gint count = CLAMP(g_key_file_get_integer(record, "change", "files", NULL), 0, 16);
	for (gint n = 0; n < count; n++)
	{
		gchar *group = g_strdup_printf("file-%d", n);
		gchar *path = g_key_file_get_string(record, group, "path", NULL);
		InverseFile *file = g_new0(InverseFile, 1);
		file->selected = g_array_new(FALSE, TRUE, sizeof(gboolean));
		file->path = path && g_path_is_absolute(path) ? insight_ai_workspace_relative(root, path) : NULL;
		file->before = file->path ? read(data, group, "before") : NULL;
		file->after = file->path ? read(data, group, "after") : NULL;
		file->created = g_key_file_get_boolean(record, group, "created", NULL);
		gboolean valid = file->before && file->after && strlen(file->before) <= TRANSFER_FILE_LIMIT &&
			strlen(file->after) <= TRANSFER_FILE_LIMIT;
		if (valid)
		{
			file->fallback = insight_diff_compute(file->after, file->before, &file->diff) != 0 ||
				file->diff.count > 512 || (!file->diff.count && file->created);
			g_array_set_size(file->selected, file->fallback ? 1 : file->diff.count);
		}
		if (file->selected->len)
			g_ptr_array_add(files, file);
		else
			free_inverse(file);
		g_free(path);
		g_free(group);
	}
	return files;
}

/* EN: Count logical lines before offset in text, returning a one-based location.
 * RU: Считает логические строки до offset в text. Возвращает позицию от единицы. */
static guint rollback_line(const gchar *text, gsize offset)
{
	guint line = 1;
	for (gsize n = 0; n < offset; n++)
		if (text[n] == '\n' || (text[n] == '\r' && text[n + 1] != '\n'))
			line++;
	return line;
}

/* EN: Toggle a row in model specified by path, updating file and block inclusion. cell is unused.
 * RU: Переключает строку model с путём path, обновляет выбор файла и блоков. cell не используется. */
static void inverse_toggle(G_GNUC_UNUSED GtkCellRendererToggle *cell, gchar *path, gpointer model)
{
	GtkTreeIter row, parent;
	GtkTreeModel *tree = model;
	if (!gtk_tree_model_get_iter_from_string(tree, &row, path))
		return;
	InverseFile *file;
	gboolean picked;
	gint index;
	gtk_tree_model_get(tree, &row, SOURCE, &file, BLOCK, &index, PICK, &picked, -1);
	if (index < 0)
	{
		parent = row;
		GtkTreeIter child;
		for (gboolean have = gtk_tree_model_iter_children(tree, &child, &row); have;
			have = gtk_tree_model_iter_next(tree, &child))
		{
			gint block;
			gtk_tree_model_get(tree, &child, BLOCK, &block, -1);
			g_array_index(file->selected, gboolean, block) = !picked;
			gtk_tree_store_set(GTK_TREE_STORE(tree), &child, PICK, !picked, -1);
		}
	}
	else
	{
		g_array_index(file->selected, gboolean, index) = !picked;
		gtk_tree_store_set(GTK_TREE_STORE(tree), &row, PICK, !picked, -1);
		if (!gtk_tree_model_iter_parent(tree, &parent, &row))
			return;
	}
	guint count = 0;
	for (guint n = 0; n < file->selected->len; n++)
		count += g_array_index(file->selected, gboolean, n);
	gtk_tree_store_set(GTK_TREE_STORE(tree), &parent, PICK, count == file->selected->len,
		MIXED, count > 0 && count < file->selected->len, -1);
}

/* EN: Show the selected inverse block's texts in buffer from selection/data.
 * RU: Показывает в буфере data тексты обратного блока из selection. */
static void inverse_preview(GtkTreeSelection *selection, gpointer data)
{
	GtkTreeModel *model;
	GtkTreeIter row;
	if (!gtk_tree_selection_get_selected(selection, &model, &row))
		return;
	InverseFile *file;
	gint index;
	gtk_tree_model_get(model, &row, SOURCE, &file, BLOCK, &index, -1);
	InsightDiffHunk hunk = index >= 0 ? inverse_hunk(file, index) :
		(InsightDiffHunk){0, strlen(file->after), 0, strlen(file->before)};
	GString *text = g_string_new(insight_tr("After the AI change"));
	g_string_append_c(text, '\n');
	g_string_append_len(text, file->after + hunk.a_begin, hunk.a_end - hunk.a_begin);
	g_string_append_printf(text, "\n\n%s\n", insight_tr("Before the AI change"));
	g_string_append_len(text, file->before + hunk.b_begin, hunk.b_end - hunk.b_begin);
	gtk_text_buffer_set_text(data, text->str, text->len);
	g_string_free(text, TRUE);
}

/* EN: Build a tree for the selectable inverse blocks in files, with no blocks initially selected.
 * RU: Создаёт дерево блоков обратной правки files. Изначально все блоки выключены. */
static GtkWidget *inverse_tree(const GPtrArray *files)
{
	GtkTreeStore *model = gtk_tree_store_new(PICK_COLUMNS, G_TYPE_BOOLEAN, G_TYPE_STRING, G_TYPE_POINTER,
		G_TYPE_INT, G_TYPE_BOOLEAN);
	for (guint n = 0; n < files->len; n++)
	{
		InverseFile *file = files->pdata[n];
		GtkTreeIter parent;
		gtk_tree_store_insert_with_values(model, &parent, NULL, -1, LABEL, file->path, SOURCE, file, BLOCK, -1, -1);
		for (guint k = 0; k < file->selected->len; k++)
		{
			InsightDiffHunk hunk = inverse_hunk(file, k);
			gchar *label = file->fallback ? g_strdup(insight_tr("Entire file")) :
				g_strdup_printf(insight_tr("Block %u · Line %u"), k + 1, rollback_line(file->after, hunk.a_begin));
			gtk_tree_store_insert_with_values(model, NULL, &parent, -1, LABEL, label, SOURCE, file, BLOCK, (gint)k, -1);
			g_free(label);
		}
	}
	GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
	gtk_widget_set_name(tree, "insight-ai-inverse-blocks");
	GtkCellRenderer *toggle = gtk_cell_renderer_toggle_new();
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Reverse"),
		toggle, "active", PICK, "inconsistent", MIXED, NULL);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("File or block"),
		gtk_cell_renderer_text_new(), "text", LABEL, NULL);
	g_signal_connect(toggle, "toggled", G_CALLBACK(inverse_toggle), model);
	gtk_tree_view_expand_all(GTK_TREE_VIEW(tree));
	g_object_unref(model);
	return tree;
}

/* EN: Build the selected inverse target for file. all indicates every archived block was selected.
 * Return NULL without changes if no rows were selected.
 * RU: Собирает обратный результат file. all означает выбор всех архивных блоков.
 * Если ничего не выбрано, возвращает NULL. */
static gchar *inverse_text(const InverseFile *file, gboolean *all)
{
	GString *target = g_string_new(NULL);
	gsize cursor = 0;
	guint picked = 0;
	for (guint n = 0; n < file->selected->len; n++)
	{
		if (!g_array_index(file->selected, gboolean, n))
			continue;
		InsightDiffHunk hunk = inverse_hunk(file, n);
		g_string_append_len(target, file->after + cursor, hunk.a_begin - cursor);
		g_string_append_len(target, file->before + hunk.b_begin, hunk.b_end - hunk.b_begin);
		cursor = hunk.a_end;
		picked++;
	}
	g_string_append(target, file->after + cursor);
	*all = picked == file->selected->len;
	return g_string_free(target, picked == 0);
}

/* EN: Plan the inverse chosen in files over the saved sources in root using directory's Git.
 * RU: Планирует обратные правки files поверх сохранённых исходников root через Git directory. */
static GPtrArray *inverse_plan(const GPtrArray *files, const gchar *root, const gchar *directory)
{
	GPtrArray *plan = g_ptr_array_new_with_free_func(insight_transfer_change_free);
	for (guint n = 0; n < files->len; n++)
	{
		InverseFile *file = files->pdata[n];
		gboolean all;
		gchar *target = inverse_text(file, &all);
		if (!target)
			continue;
		TransferChange *change = g_new0(TransferChange, 1);
		change->kind = 'M';
		change->primary = g_new0(TransferFile, 1);
		change->primary->relative = g_strdup(file->path);
		TransferVersion *ours = &change->primary->before, *result = &change->primary->after;
		if (!insight_transfer_read(root, file->path, ours, NULL) || !ours->text)
			change->unavailable = TRUE;
		else if (all && file->created && !strcmp(ours->text, file->after))
			change->kind = 'D';
		else
		{
			result->text = insight_transfer_merge_text(directory, ours->text, file->after, target, &change->conflict);
			result->mode = ours->mode;
			change->unavailable = !result->text;
		}
		change->enabled = !change->conflict && !change->unavailable && g_strcmp0(ours->text, result->text);
		g_ptr_array_add(plan, change);
		g_free(target);
	}
	return plan;
}

/* EN: Wrap child for a scrollable inverse preview.
 * RU: Помещает child в область прокрутки обратного просмотра. */
static GtkWidget *inverse_scroll(GtkWidget *child)
{
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), child);
	return scroll;
}

/* EN: Choose inverse blocks for record from directory/commit under parent; read supplies snapshots via data.
 * The current project must own the archive. A reviewed inverse is one new restorable transfer.
 * RU: Выбирает обратные блоки record из directory/commit в parent. read читает снимки через data.
 * Архив должен относиться к текущему проекту. Подтверждённая отмена — новый перенос с откатом. */
void insight_ai_rollback_show(GtkWidget *parent, const gchar *directory, const gchar *commit,
	GKeyFile *record, InsightAiRollbackRead read, gpointer data)
{
	gchar *project = app->project ? g_strdup(app->project->file_name) : NULL;
	gchar *root = project ? project_get_base_path() : NULL;
	gchar *history = project ? insight_project_db_history_path(app->configdir, project) : NULL;
	GPtrArray *files = root && !g_strcmp0(directory, history) ? inverse_files(root, record, read, data) : NULL;
	if (files && files->len)
	{
		GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Reverse selected AI changes…"), GTK_WINDOW(parent),
			GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
			insight_tr("Preview inverse merge"), GTK_RESPONSE_ACCEPT, NULL);
		gtk_widget_set_name(dialog, "insight-ai-inverse-dialog");
		gtk_window_set_default_size(GTK_WINDOW(dialog), 860, 550);
		GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
		GtkWidget *pane = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
		gtk_box_pack_start(GTK_BOX(box), pane, TRUE, TRUE, 0);
		GtkWidget *tree = inverse_tree(files);
		gtk_paned_pack1(GTK_PANED(pane), inverse_scroll(tree), TRUE, FALSE);
		GtkWidget *preview = gtk_text_view_new();
		gtk_text_view_set_monospace(GTK_TEXT_VIEW(preview), TRUE);
		gtk_text_view_set_editable(GTK_TEXT_VIEW(preview), FALSE);
		gtk_paned_pack2(GTK_PANED(pane), inverse_scroll(preview), TRUE, FALSE);
		g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), "changed", G_CALLBACK(inverse_preview),
			gtk_text_view_get_buffer(GTK_TEXT_VIEW(preview)));
		gtk_widget_show_all(dialog);
		gtk_paned_set_position(GTK_PANED(pane), 250);
		while (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
		{
			GPtrArray *plan = inverse_plan(files, root, directory);
			if (plan->len)
			{
				insight_project_git_flush();
				gchar *base = insight_experiment_tip(directory, NULL);
				gboolean applied = base && insight_transfer_review(dialog, project, root, directory, "Preview inverse merge",
					insight_tr("Selected AI blocks reversed against the current saved project."), base,
					commit ? commit : base, NULL, plan);
				g_free(base);
				g_ptr_array_unref(plan);
				if (applied)
					break;
			}
			else
			{
				g_ptr_array_unref(plan);
				ui_set_statusbar(TRUE, "%s", insight_tr("Select at least one file or block to reverse."));
			}
		}
		gtk_widget_destroy(dialog);
	}
	else
		ui_set_statusbar(TRUE, "%s", insight_tr("No reversible source blocks from this entry belong to the active project."));
	g_clear_pointer(&files, g_ptr_array_unref);
	g_free(history);
	g_free(root);
	g_free(project);
}
