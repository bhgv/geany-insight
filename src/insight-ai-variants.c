/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Save independent AI answers from one snapshot and compare a common check across their commits.
 * RU: Сохраняет независимые ответы ИИ из одного снимка и сравнивает общий тест на их коммитах. */
#include "geany.h"
#include "insight-ai-change-git.h"
#include "insight-ai-experiment.h"
#include "insight-experiment-git.h"
#include "insight-experiment-run.h"
#include "insight-i18n.h"
#include "../insight/desktop/ai_client.h"
#include <glib/gstdio.h>

typedef struct
{
	gchar *name, *id, *tip, *error, *changes;
	guint diagnostics;
	InsightExperimentCheck check;
} Variant;

typedef struct
{
	gchar *project, *root, *directory, *base, *baseline_branch, *command, *subdir;
	GPtrArray *rows;
	InsightExperimentCheck baseline;
} VariantReview;

/* EN: Free variant data and its check output.
 * RU: Освобождает вариант data и вывод его проверки. */
static void free_variant(gpointer data)
{
	Variant *variant = data;
	g_free(variant->name);
	g_free(variant->id);
	g_free(variant->tip);
	g_free(variant->error);
	g_free(variant->changes);
	insight_experiment_check_clear(&variant->check);
	g_free(variant);
}

/* EN: Release comparison state in data after its window and worker finish.
 * RU: Освобождает состояние сравнения data после закрытия окна и завершения работы. */
static void free_variants(gpointer data)
{
	VariantReview *view = data;
	g_free(view->project);
	g_free(view->root);
	g_free(view->directory);
	g_free(view->base);
	g_free(view->baseline_branch);
	g_free(view->command);
	g_free(view->subdir);
	g_ptr_array_unref(view->rows);
	insight_experiment_check_clear(&view->baseline);
	g_free(view);
}

/* EN: Count additions and removals between base and tip in directory and return a compact summary.
 * RU: Считает добавленные и удалённые строки между base и tip в directory и возвращает сводку. */
static gchar *variant_size(const gchar *directory, const gchar *base, const gchar *tip)
{
	const gchar *args[] = {"diff", "--no-renames", "--numstat", base, tip, "--", "files", NULL};
	gchar *output = insight_private_git_run(directory, args, NULL);
	gchar **lines = output ? g_strsplit(output, "\n", -1) : NULL;
	guint count = 0;
	guint64 added = 0, removed = 0;
	for (guint n = 0; lines && lines[n] && *lines[n]; n++)
	{
		gchar **fields = g_strsplit(lines[n], "\t", 3);
		if (g_strv_length(fields) == 3)
		{
			added += g_ascii_strtoull(fields[0], NULL, 10);
			removed += g_ascii_strtoull(fields[1], NULL, 10);
			count++;
		}
		g_strfreev(fields);
	}
	g_strfreev(lines);
	g_free(output);
	return g_strdup_printf("%u · +%" G_GUINT64_FORMAT " −%" G_GUINT64_FORMAT, count, added, removed);
}

/* EN: Run view's common check from data at the baseline and each saved variant for task. cancel interrupts replay.
 * RU: Запускает общую проверку data для базы и сохранённых вариантов в task. cancel прерывает запуск. */
static void compare_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	VariantReview *view = data;
	if (view->command && !g_cancellable_is_cancelled(cancel))
		view->baseline = insight_experiment_execute(view->directory, view->baseline_branch, view->base,
			view->command, view->subdir, NULL, cancel);
	for (guint n = 0; n < view->rows->len && !g_cancellable_is_cancelled(cancel); n++)
	{
		Variant *variant = view->rows->pdata[n];
		if (!variant->tip)
			continue;
		variant->changes = variant_size(view->directory, view->base, variant->tip);
		if (view->command)
		{
			variant->check = insight_experiment_execute(view->directory, variant->id, variant->tip,
				view->command, view->subdir, view->baseline.recorded ? view->baseline.id : NULL, cancel);
			if (variant->check.recorded && view->baseline.recorded)
				variant->diagnostics = insight_experiment_new_diagnostics(view->directory, view->baseline.id, variant->check.id);
		}
	}
	g_task_return_boolean(task, TRUE);
}

/* EN: Return the state of check. requested records whether a check was configured.
 * RU: Возвращает состояние check. requested показывает, была ли настроена проверка. */
static const gchar *variant_outcome(const InsightExperimentCheck *check, gboolean requested)
{
	if (!requested)
		return "Not run";
	if (!check->recorded || check->status < 0)
		return "Stopped";
	return check->status == 0 ? "Passed" : "Failed";
}

/* EN: Show the saved baseline commit and check output from view in a child window of parent.
 * RU: Показывает исходный коммит и вывод его проверки из view в дочернем окне parent. */
static void show_baseline(GtkWindow *parent, const VariantReview *view)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Baseline check output"), parent,
		GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_widget_set_name(dialog, "insight-ai-variants-baseline");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 716, 400);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(view->base), FALSE, FALSE, 8);
	GtkWidget *text = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(text), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(text), TRUE);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(text)),
		view->baseline.output ? view->baseline.output : "", -1);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), text);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	g_signal_connect_swapped(dialog, "response", G_CALLBACK(gtk_widget_destroy), dialog);
	gtk_widget_show_all(dialog);
}

/* EN: Open the baseline log or AI review for path in tree. data owns the comparison; column is unused.
 * RU: Открывает вывод базы или правку ИИ для path из tree. data владеет сравнением; column не используется. */
static void open_variant(GtkTreeView *tree, GtkTreePath *path, G_GNUC_UNUSED GtkTreeViewColumn *column, gpointer data)
{
	VariantReview *view = data;
	GtkTreeIter row;
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	if (!gtk_tree_model_get_iter(model, &row, path))
		return;
	guint index;
	gtk_tree_model_get(model, &row, 4, &index, -1);
	GtkWidget *parent = gtk_widget_get_toplevel(GTK_WIDGET(tree));
	if (index == G_MAXUINT)
	{
		show_baseline(GTK_WINDOW(parent), view);
		return;
	}
	const Variant *variant = view->rows->pdata[index];
	if (variant->tip)
		insight_ai_experiment_show(parent, view->project, view->root,
			view->directory, variant->id, FALSE);
}

/* EN: Display the results produced in result in object's comparison window. data is unused.
 * RU: Показывает результаты result в окне сравнения object. data не используется. */
static void compare_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	g_task_propagate_boolean(G_TASK(result), NULL);
	if (g_object_get_data(object, "variants-closed"))
		return;
	VariantReview *view = g_task_get_task_data(G_TASK(result));
	GtkWidget *box = gtk_bin_get_child(GTK_BIN(object));
	GtkWidget *status = g_object_get_data(object, "variants-status");
	gtk_label_set_text(GTK_LABEL(status), insight_tr("Double-click a row to review its changes or check output."));
	GtkListStore *model = gtk_list_store_new(5, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_UINT);
	gtk_list_store_insert_with_values(model, NULL, -1, 0, insight_tr("Baseline revision"),
		1, insight_tr(variant_outcome(&view->baseline, view->command != NULL)), 2, "—", 3, "—", 4, G_MAXUINT, -1);
	for (guint n = 0; n < view->rows->len; n++)
	{
		const Variant *variant = view->rows->pdata[n];
		const gchar *state = variant->error ? variant->error : variant_outcome(&variant->check, view->command != NULL);
		gchar *count = variant->check.recorded && view->baseline.recorded ?
			g_strdup_printf("%u", variant->diagnostics) : g_strdup("—");
		gtk_list_store_insert_with_values(model, NULL, -1, 0, variant->name, 1, insight_tr(state), 2, count,
			3, variant->changes ? variant->changes : "—", 4, n, -1);
		g_free(count);
	}
	GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
	gtk_widget_set_name(tree, "insight-ai-variants-table");
	g_object_unref(model);
	const gchar *headers[] = {"Variant", "Check outcome", "New diagnostics", "Files · Added / Removed"};
	for (guint n = 0; n < G_N_ELEMENTS(headers); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr(headers[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), tree);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	g_signal_connect(tree, "row-activated", G_CALLBACK(open_variant), view);
	g_object_set_data_full(object, "variants-result", g_object_ref(result), g_object_unref);
	gtk_widget_show_all(box);
}

/* EN: Cancel comparison when window closes. data is the job's cancellable.
 * RU: Отменяет сравнение при закрытии window. data — объект отмены. */
static void close_variants(GtkWidget *window, gpointer data)
{
	g_object_set_data(G_OBJECT(window), "variants-closed", GINT_TO_POINTER(1));
	g_cancellable_cancel(data);
	g_object_set_data(G_OBJECT(window), "variants-result", NULL);
}

/* EN: Store answers for request from base in directory and display a comparison for project/root.
 * first_branch already exists. settings provides the test (or build if no test is set); check enables execution.
 * RU: Сохраняет answers запроса request на основе base из directory и показывает сравнение project/root.
 * first_branch уже создана. settings задаёт тест или сборку при его отсутствии; check включает запуск. */
void insight_ai_variants_show(const gchar *project, const gchar *root, const gchar *directory, const gchar *first_branch,
	const gchar *base, const gchar *request, const GPtrArray *answers, GKeyFile *settings, gboolean check)
{
	VariantReview *view = g_new0(VariantReview, 1);
	view->project = g_strdup(project);
	view->root = g_strdup(root);
	view->directory = g_strdup(directory);
	view->base = g_strdup(base);
	view->baseline_branch = g_strdup(first_branch);
	view->rows = g_ptr_array_new_with_free_func(free_variant);
	for (gint slot = 1; check && settings && !view->command && slot >= 0; slot--)
	{
		gchar *command = g_strdup_printf("command-%d", slot);
		gchar *subdir = g_strdup_printf("subdir-%d", slot);
		view->command = g_key_file_get_string(settings, "checks", command, NULL);
		if (view->command)
			view->subdir = g_key_file_get_string(settings, "checks", subdir, NULL);
		g_free(command);
		g_free(subdir);
	}
	for (guint n = 0; n < answers->len; n++)
	{
		const InsightAiAnswer *answer = answers->pdata[n];
		Variant *variant = g_new0(Variant, 1);
		variant->name = g_strdup_printf(insight_tr("AI variant %u"), n + 1);
		g_ptr_array_add(view->rows, variant);
		if (!answer || !answer->files || !answer->files->len)
		{
			variant->error = g_strdup("No usable source plan was returned.");
			continue;
		}
		variant->id = n == 0 ? g_strdup(first_branch) : insight_experiment_create_at(directory, variant->name, base);
		gchar *tree = insight_experiment_worktree(directory, variant->id, FALSE);
		gchar *files = tree ? g_build_filename(tree, "files", NULL) : NULL;
		GError *error = NULL;
		if (files && g_mkdir_with_parents(files, 0700) == 0 && insight_ai_experiment_apply(directory, variant->id, files, base, request,
			answer->explanation, answer->files, settings, &error))
			variant->tip = insight_experiment_tip(directory, variant->id);
		else
			variant->error = g_strdup(error ? error->message : "Could not save an AI variant.");
		g_clear_error(&error);
		g_free(files);
		g_free(tree);
	}
	GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(window, "insight-ai-variants");
	gtk_window_set_title(GTK_WINDOW(window), insight_tr("Compare AI variants"));
	gtk_window_set_default_size(GTK_WINDOW(window), 850, 420);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_add(GTK_CONTAINER(window), box);
	GtkWidget *status = gtk_label_new(insight_tr("Preparing the variant comparison…"));
	gtk_box_pack_start(GTK_BOX(box), status, FALSE, FALSE, 8);
	g_object_set_data(G_OBJECT(window), "variants-status", status);
	if (view->command)
		gtk_box_pack_start(GTK_BOX(box), gtk_label_new(view->command), FALSE, FALSE, 4);
	GCancellable *cancel = g_cancellable_new();
	g_object_set_data_full(G_OBJECT(window), "variants-cancel", cancel, g_object_unref);
	g_signal_connect(window, "destroy", G_CALLBACK(close_variants), cancel);
	GTask *task = g_task_new(window, cancel, compare_ready, NULL);
	g_task_set_task_data(task, view, free_variants);
	g_task_run_in_thread(task, compare_worker);
	g_object_unref(task);
	gtk_widget_show_all(window);
}
