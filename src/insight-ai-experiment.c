/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Show the saved request, committed changes, checks and transfer for an AI experiment.
 * RU: Показывает запрос, коммит, проверки и перенос эксперимента ИИ. */
#include "geany.h"
#include "app.h"
#include "insight-ai-change-git.h"
#include "insight-ai-experiment.h"
#include "insight-ai-language-debug.h"
#include "insight-diff.h"
#include "insight-experiment-git.h"
#include "insight-experiment-graph.h"
#include <string.h>
#include "insight-experiment-run.h"
#include "insight-experiment-transfer.h"
#include "insight-i18n.h"
#include "project.h"
#include "ui_utils.h"

typedef struct
{
	gchar *directory, *id, *project, *root, *base, *tip, *request;
	gchar *commands[2], *subdirs[2];
	gchar *debug_backend, *debug_entry, *debug_arguments;
	GtkWidget *window, *tabs, *checks, *status, *run, *transfer;
	GCancellable *cancel;
	gboolean closed;
} AiReview;

/* EN: Free the workflow view in data after its window and background jobs release it.
 * RU: Освобождает data после закрытия окна и завершения фоновых задач. */
static void free_review(gpointer data)
{
	AiReview *view = data;
	g_free(view->directory);
	g_free(view->id);
	g_free(view->project);
	g_free(view->root);
	g_free(view->base);
	g_free(view->tip);
	g_free(view->request);
	g_free(view->debug_backend);
	g_free(view->debug_entry);
	g_free(view->debug_arguments);
	for (guint n = 0; n < G_N_ELEMENTS(view->commands); n++)
	{
		g_free(view->commands[n]);
		g_free(view->subdirs[n]);
	}
	g_clear_object(&view->cancel);
	g_free(view);
}

/* EN: Wrap child in a native scrolling container.
 * RU: Помещает child в штатный контейнер прокрутки. */
static GtkWidget *review_scroll(GtkWidget *child)
{
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), child);
	return scroll;
}

/* EN: Add a read-only textbox to box labeled caption with content.
 * RU: Добавляет в box поле только для чтения с заголовком caption и текстом content. */
static void request_text(GtkWidget *box, const gchar *caption, const gchar *content)
{
	if (!content || !*content)
		return;
	GtkWidget *text = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(text), FALSE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(text), GTK_WRAP_WORD_CHAR);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(text)), content, -1);
	GtkWidget *label = gtk_label_new(insight_tr(caption));
	gtk_label_set_xalign(GTK_LABEL(label), 0);
	gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 4);
	gtk_box_pack_start(GTK_BOX(box), review_scroll(text), TRUE, TRUE, 0);
}

/* EN: Open the committed before and after text for row in tree owned by data. column is unused.
 * RU: Открывает снимки коммитов для строки row дерева tree из data. column не используется. */
static void review_diff(GtkTreeView *tree, GtkTreePath *row, G_GNUC_UNUSED GtkTreeViewColumn *column,
	gpointer data)
{
	AiReview *view = data;
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter item;
	if (!gtk_tree_model_get_iter(model, &item, row))
		return;
	gchar *path = NULL;
	gtk_tree_model_get(model, &item, 0, &path, -1);
	gchar *entry = g_strconcat("files/", path, NULL);
	gchar *before = insight_ai_change_git_show(view->directory, view->base, entry);
	gchar *after = insight_ai_change_git_show(view->directory, view->tip, entry);
	if (before || after)
		insight_diff_show_ai_change(view->window, path, before ? before : "", after ? after : "", view->request);
	g_free(before);
	g_free(after);
	g_free(entry);
	g_free(path);
}

/* EN: Build a file list of the difference from view's base to its exact committed AI revision.
 * RU: Создаёт для view список файлов между base и точным коммитом ИИ. */
static GtkWidget *changed_files(AiReview *view)
{
	GtkListStore *model = gtk_list_store_new(1, G_TYPE_STRING);
	const gchar *args[] = {"diff", "--no-renames", "--name-only", "-z", view->base, view->tip, "--", "files", NULL};
	InsightVersionOperation *child = insight_private_git_spawn(view->directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	GBytes *output = NULL;
	if (child && insight_version_communicate(child, NULL, NULL, &output, NULL, NULL) && insight_version_status(child) == 0)
	{
		gsize length;
		const gchar *bytes = g_bytes_get_data(output, &length);
		for (gsize n = 0; n < length;)
		{
			const gchar *end = memchr(bytes + n, 0, length - n);
			if (!end)
				break;
			if (g_str_has_prefix(bytes + n, "files/") && g_utf8_validate(bytes + n, end - bytes - n, NULL))
				gtk_list_store_insert_with_values(model, NULL, -1, 0, bytes + n + 6, -1);
			n = end - bytes + 1;
		}
	}
	g_clear_pointer(&output, g_bytes_unref);
	g_clear_object(&child);
	GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
	gtk_widget_set_name(tree, "insight-ai-experiment-files");
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Changed files"),
		gtk_cell_renderer_text_new(), "text", 0, NULL);
	g_signal_connect(tree, "row-activated", G_CALLBACK(review_diff), view);
	g_object_unref(model);
	return review_scroll(tree);
}

/* EN: Refresh the checks tab for view, replacing the older run list.
 * RU: Обновляет вкладку проверок view, заменяя старый список запусков. */
static void refresh_checks(AiReview *view)
{
	if (view->checks)
		gtk_widget_destroy(view->checks);
	view->checks = insight_experiment_runs_page(view->directory, 0, G_MAXINT64, view->id);
	gtk_notebook_append_page(GTK_NOTEBOOK(view->tabs), view->checks, gtk_label_new(insight_tr("Experiment checks")));
	gtk_widget_show_all(view->checks);
}

/* EN: Execute configured commands from data sequentially for task and cancel; object is unused.
 * RU: Последовательно запускает настройки data в task с отменой cancel. object не используется. */
static void review_check_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	AiReview *view = data;
	gboolean ok = TRUE;
	for (guint n = 0; n < G_N_ELEMENTS(view->commands) && !g_cancellable_is_cancelled(cancel); n++)
	{
		if (!view->commands[n] || !*view->commands[n])
			continue;
		InsightExperimentCheck check = insight_experiment_execute(view->directory, view->id, view->tip,
			view->commands[n], view->subdirs[n], NULL, cancel);
		ok &= check.recorded && check.status == 0;
		insight_experiment_check_clear(&check);
	}
	g_task_return_boolean(task, ok);
}

/* EN: Display completed checks from result in object and re-enable transfer. data is unused.
 * RU: Показывает завершённые проверки result в object и включает перенос. data не используется. */
static void review_checks_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	AiReview *view = g_object_get_data(object, "ai-experiment-review");
	gboolean passed = g_task_propagate_boolean(G_TASK(result), NULL);
	if (view->closed)
		return;
	g_clear_object(&view->cancel);
	refresh_checks(view);
	gtk_notebook_set_current_page(GTK_NOTEBOOK(view->tabs), -1);
	gtk_label_set_text(GTK_LABEL(view->status), insight_tr(passed ? "Configured checks passed." :
		"Review the failed or stopped checks before transferring."));
	gtk_widget_set_sensitive(view->run, TRUE);
	gtk_widget_set_sensitive(view->transfer, TRUE);
}

/* EN: Start a background check batch for data. button is unused.
 * RU: Запускает пакет проверок для data в фоне. button не используется. */
static void run_review_checks(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AiReview *view = data;
	if (view->cancel)
		return;
	gtk_widget_set_sensitive(view->run, FALSE);
	gtk_widget_set_sensitive(view->transfer, FALSE);
	gtk_label_set_text(GTK_LABEL(view->status), insight_tr("Running the configured checks for this commit…"));
	view->cancel = g_cancellable_new();
	GTask *task = g_task_new(view->window, view->cancel, review_checks_ready, NULL);
	g_task_set_task_data(task, view, NULL);
	g_task_run_in_thread(task, review_check_worker);
	g_object_unref(task);
}

/* EN: Pass the verified AI branch from data to the existing merge reviewer. button is unused.
 * RU: Передаёт проверенную ветку data в окно слияния. button не используется. */
static void transfer_review(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AiReview *view = data;
	gchar *tip = insight_experiment_tip(view->directory, view->id);
	if (view->cancel || g_strcmp0(tip, view->tip))
		gtk_label_set_text(GTK_LABEL(view->status), insight_tr("The experiment tip changed. Review it in Project experiments."));
	else
	{
		g_object_ref(view->window);
		insight_experiment_transfer_show(view->window, view->project, view->root, view->directory, view->id);
		g_object_unref(view->window);
	}
	g_free(tip);
}

/* EN: Show the saved AI commit's impact from view in data. button is unused.
 * RU: Показывает влияние сохранённого коммита ИИ из data. button не используется. */
static void review_impact(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AiReview *view = data;
	insight_experiment_graph_show(view->window, view->directory, view->base, view->tip,
		view->id, view->root, TRUE);
}

/* EN: Cancel checks of data when window closes.
 * RU: Отменяет проверки data при закрытии window. */
static void close_review(G_GNUC_UNUSED GtkWidget *window, gpointer data)
{
	AiReview *view = data;
	view->closed = TRUE;
	if (view->cancel)
		g_cancellable_cancel(view->cancel);
}

/* EN: Open the saved candidate from data in the Swift or Node debugger. button is unused.
 * RU: Открывает сохранённый вариант data в отладчике Swift или Node. button не используется. */
static void review_language_debug(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	AiReview *view = data;
	gchar *entry = insight_ai_language_entry(view->directory, view->tip, view->base);
	InsightAiAutomatic recipe = {.language = view->debug_backend, .executable = view->debug_entry,
		.argument_text = view->debug_arguments, .build = view->commands[0], .cwd = view->subdirs[0]};
	insight_ai_language_debug(view->window, view->directory, view->tip, entry, view->commands[0], view->subdirs[0],
		view->debug_backend ? &recipe : NULL);
	g_free(entry);
}

/* EN: Open saved episode id from directory for project/root under parent; run_checks starts configured commands.
 * RU: Открывает сохранённый эпизод id из directory для project/root в parent.
 * При run_checks запускает настроенные команды. */
void insight_ai_experiment_show(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, const gchar *id, gboolean run_checks)
{
	GKeyFile *record = insight_experiment_load(directory, "ai-experiments", id);
	gchar *base = record ? g_key_file_get_string(record, "workflow", "base", NULL) : NULL;
	gchar *tip = record ? g_key_file_get_string(record, "workflow", "commit", NULL) : NULL;
	if (!insight_private_git_object_id(base) || !insight_private_git_object_id(tip))
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("This branch has no saved AI experiment review."));
		g_clear_pointer(&record, g_key_file_unref);
		g_free(base);
		g_free(tip);
		return;
	}
	AiReview *view = g_new0(AiReview, 1);
	view->directory = g_strdup(directory);
	view->project = g_strdup(project);
	view->root = g_strdup(root);
	view->id = g_strdup(id);
	view->base = base;
	view->tip = tip;
	view->request = g_key_file_get_string(record, "workflow", "request", NULL);
	gchar *summary = g_key_file_get_string(record, "workflow", "summary", NULL);
	view->debug_backend = g_key_file_get_string(record, "language-debug", "backend", NULL);
	view->debug_entry = g_key_file_get_string(record, "language-debug", "entry", NULL);
	view->debug_arguments = g_key_file_get_string(record, "language-debug", "arguments", NULL);
	for (guint n = 0; n < G_N_ELEMENTS(view->commands); n++)
	{
		gchar *command_key = g_strdup_printf("command-%u", n);
		gchar *subdir_key = g_strdup_printf("subdir-%u", n);
		view->commands[n] = g_key_file_get_string(record, "checks", command_key, NULL);
		view->subdirs[n] = g_key_file_get_string(record, "checks", subdir_key, NULL);
		g_free(command_key);
		g_free(subdir_key);
	}
	g_key_file_unref(record);
	gboolean has_checks = (view->commands[0] && *view->commands[0]) || (view->commands[1] && *view->commands[1]);
	GtkWidget *window = view->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(window, "insight-ai-experiment-review");
	gtk_window_set_title(GTK_WINDOW(window), insight_tr("AI experiment review"));
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(parent));
	gtk_window_set_default_size(GTK_WINDOW(window), 900, 600);
	g_object_set_data_full(G_OBJECT(window), "ai-experiment-review", view, free_review);
	g_signal_connect(window, "destroy", G_CALLBACK(close_review), view);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	gtk_container_add(GTK_CONTAINER(window), box);
	gchar *revision = g_strdup_printf("%.12s → %.12s", base, tip);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(revision), FALSE, FALSE, 0);
	g_free(revision);
	view->status = gtk_label_new(insight_tr(has_checks ? "The AI changes are saved in the experiment." :
		"No build or test command is configured for this project."));
	gtk_label_set_line_wrap(GTK_LABEL(view->status), TRUE);
	gtk_box_pack_start(GTK_BOX(box), view->status, FALSE, FALSE, 0);
	view->tabs = gtk_notebook_new();
	gtk_box_pack_start(GTK_BOX(box), view->tabs, TRUE, TRUE, 0);
	GtkWidget *overview = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	request_text(overview, "Original AI request", view->request);
	request_text(overview, "AI response", summary);
	g_free(summary);
	gtk_notebook_append_page(GTK_NOTEBOOK(view->tabs), overview, gtk_label_new(insight_tr("Request")));
	GKeyFile *composition = insight_experiment_load(directory, "composition-checks", id);
	if (composition)
	{
		gchar *verified = g_key_file_get_string(composition, "check", "commit", NULL);
		gchar *output = g_key_file_get_string(composition, "check", "output", NULL);
		if (!g_strcmp0(verified, tip) && output)
		{
			GtkWidget *verification = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
			request_text(verification, g_key_file_get_boolean(composition, "check", "passed", NULL) ?
				"The assembled variant passed its checks." : "The assembled variant failed or stopped.", output);
			gtk_notebook_append_page(GTK_NOTEBOOK(view->tabs), verification, gtk_label_new(insight_tr("Verification")));
		}
		g_free(verified);
		g_free(output);
		g_key_file_unref(composition);
	}
	gtk_notebook_append_page(GTK_NOTEBOOK(view->tabs), changed_files(view), gtk_label_new(insight_tr("Changed files")));
	refresh_checks(view);
	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
	view->run = gtk_button_new_with_label(insight_tr("Run configured build and tests"));
	gtk_widget_set_sensitive(view->run, has_checks);
	g_signal_connect(view->run, "clicked", G_CALLBACK(run_review_checks), view);
	gtk_box_pack_start(GTK_BOX(bar), view->run, FALSE, FALSE, 0);
	GtkWidget *impact = gtk_button_new_with_label(insight_tr("Review impact…"));
	g_signal_connect(impact, "clicked", G_CALLBACK(review_impact), view);
	gtk_box_pack_start(GTK_BOX(bar), impact, FALSE, FALSE, 0);
	GtkWidget *debug = gtk_button_new_with_label(insight_tr("Debug Swift / JS / TS / Web…"));
	gtk_widget_set_name(debug, "insight-ai-experiment-language-debug");
	g_signal_connect(debug, "clicked", G_CALLBACK(review_language_debug), view);
	gtk_box_pack_start(GTK_BOX(bar), debug, FALSE, FALSE, 0);
	view->transfer = gtk_button_new_with_label(insight_tr("Merge experiment…"));
	gtk_widget_set_name(view->transfer, "insight-ai-experiment-transfer");
	g_signal_connect(view->transfer, "clicked", G_CALLBACK(transfer_review), view);
	gtk_box_pack_end(GTK_BOX(bar), view->transfer, FALSE, FALSE, 0);
	gtk_widget_show_all(window);
	if (run_checks && has_checks)
		run_review_checks(NULL, view);
}
