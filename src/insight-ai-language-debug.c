/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Replay user-selected observations of a saved Swift, Node or browser revision in GTK.
 * RU: Выполняет выбранные пользователем наблюдения сохранённых версий Swift, Node и браузера в GTK. */
#include "geany.h"
#include "app.h"
#include "project.h"
#include "insight-ai-language-debug.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include "ui_utils.h"
#include "../insight/desktop/ai_source_plan.h"
#include <string.h>

enum { MANUAL_LIMIT = 12 };

typedef struct
{
	GtkWidget *dialog, *config, *inspection, *status, *transcript, *reply, *stop, *run, *sources;
	GtkWidget *language, *entry, *build, *cwd, *arguments, *source, *line, *frame, *thread, *action;
	gchar *directory, *commit, *python, *last_source, *root;
	InsightAiAutomatic *job;
	GPtrArray *steps;
	GCancellable *cancel;
	gboolean closed;
} ManualDebug;

/* EN: Infer a supported source debugger from path, or return NULL for other file types.
 * RU: Определяет отладчик по path либо возвращает NULL для других типов. */
const gchar *insight_ai_language_backend(const gchar *path)
{
	const gchar *suffix = path ? strrchr(path, '.') : NULL;
	if (!suffix)
		return NULL;
	const gchar *extensions[] = {".py", ".lua", ".java", ".sh", ".bash", ".ash"};
	const gchar *backends[] = {"python", "lua", "java", "bash", "bash", "ash"};
	for (guint n = 0; n < G_N_ELEMENTS(extensions); n++)
		if (!g_ascii_strcasecmp(suffix, extensions[n]))
			return backends[n];
	if (!g_ascii_strcasecmp(suffix, ".swift"))
		return "swift";
	if (!g_ascii_strcasecmp(suffix, ".ts") || !g_ascii_strcasecmp(suffix, ".tsx") ||
		!g_ascii_strcasecmp(suffix, ".mts") || !g_ascii_strcasecmp(suffix, ".cts"))
		return "typescript";
	if (!g_ascii_strcasecmp(suffix, ".js") || !g_ascii_strcasecmp(suffix, ".mjs") ||
		!g_ascii_strcasecmp(suffix, ".cjs"))
		return "javascript";
	if (!g_ascii_strcasecmp(suffix, ".html") || !g_ascii_strcasecmp(suffix, ".htm"))
		return "chromium";
	return NULL;
}

/* EN: Preserve job's language launch settings and checks across automatic and reviewed changes.
 * RU: Сохраняет параметры запуска и проверок выбранного языка job между автоматикой и просмотром. */
GKeyFile *insight_ai_language_settings(const InsightAiAutomatic *job)
{
	if (!job->language || !job->executable || !*job->executable || !strcmp(job->language, "gdb"))
		return NULL;
	GKeyFile *settings = g_key_file_new();
	g_key_file_set_string(settings, "language-debug", "backend", job->language);
	g_key_file_set_string(settings, "language-debug", "entry", job->executable);
	g_key_file_set_string(settings, "language-debug", "arguments",
		job->frozen_arguments ? job->frozen_arguments : job->argument_text);
	g_key_file_set_string(settings, "checks", "command-0", job->build);
	g_key_file_set_string(settings, "checks", "subdir-0", job->cwd);
	if (job->test && *job->test && !job->test_suite)
	{
		g_key_file_set_string(settings, "checks", "command-1", job->test);
		g_key_file_set_string(settings, "checks", "subdir-1", job->cwd);
	}
	return settings;
}

/* EN: Return a suggested language entry from the diff with base, falling back to commit's files.
 * RU: Возвращает предлагаемый файл запуска из разницы с base либо из списка файлов commit. */
gchar *insight_ai_language_entry(const gchar *directory, const gchar *commit, const gchar *base)
{
	if (!insight_private_git_object_id(commit))
		return NULL;
	const gchar *changes[] = {"diff", "--name-only", "--diff-filter=AM", "-z", base, commit, "--", "files", NULL};
	const gchar *all[] = {"ls-tree", "-r", "--name-only", "-z", commit, "--", "files", NULL};
	gchar *entry = NULL;
	for (guint n = insight_private_git_object_id(base) ? 0 : 1; n < 2 && !entry; n++)
	{
		InsightVersionOperation *child = insight_private_git_spawn(directory, n ? all : changes,
			G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
		GBytes *output = NULL;
		if (child && insight_version_communicate(child, NULL, NULL, &output, NULL, NULL) && insight_version_status(child) == 0)
		{
			gsize bytes;
			const gchar *names = g_bytes_get_data(output, &bytes);
			for (gsize offset = 0; offset < bytes && !entry;)
			{
				const gchar *file = names + offset;
				const gchar *next = memchr(file, 0, bytes - offset);
				if (!next)
					break;
				if (g_str_has_prefix(file, "files/") && g_utf8_validate(file, next - file, NULL) &&
					insight_ai_language_backend(file + 6))
					entry = g_strdup(file + 6);
				offset = next - names + 1;
			}
		}
		g_clear_pointer(&output, g_bytes_unref);
		g_clear_object(&child);
	}
	return entry;
}

/* EN: Create an entry at position in grid with the translated label and initial value.
 * RU: Создаёт поле position в grid с переведённой подписью label и значением value. */
static GtkWidget *debug_entry(GtkGrid *grid, gint position, const gchar *label, const gchar *name, const gchar *value)
{
	GtkWidget *caption = gtk_label_new(insight_tr(label));
	gtk_label_set_xalign(GTK_LABEL(caption), 0);
	gtk_grid_attach(grid, caption, 0, position, 1, 1);
	GtkWidget *entry = gtk_entry_new();
	gtk_widget_set_hexpand(entry, TRUE);
	gtk_entry_set_max_length(GTK_ENTRY(entry), 4096);
	gtk_widget_set_name(entry, name);
	gtk_entry_set_text(GTK_ENTRY(entry), value ? value : "");
	gtk_grid_attach(grid, entry, 1, position, 1, 1);
	gtk_label_set_mnemonic_widget(GTK_LABEL(caption), entry);
	return entry;
}

/* EN: Put a named numeric input for label in bar using maximum as its positive limit.
 * RU: Помещает в bar числовое поле label с именем name и пределом maximum. */
static GtkWidget *debug_number(GtkWidget *bar, const gchar *label, const gchar *name, guint maximum)
{
	gtk_box_pack_start(GTK_BOX(bar), gtk_label_new(insight_tr(label)), FALSE, FALSE, 0);
	GtkWidget *entry = gtk_spin_button_new_with_range(0, maximum, 1);
	gtk_widget_set_name(entry, name);
	gtk_box_pack_start(GTK_BOX(bar), entry, FALSE, FALSE, 0);
	return entry;
}

/* EN: Release recipe, observations and captured identifiers owned by data.
 * RU: Освобождает параметры, наблюдения и идентификаторы data. */
static void free_manual(gpointer data)
{
	ManualDebug *view = data;
	g_free(view->directory);
	g_free(view->commit);
	g_free(view->python);
	g_free(view->last_source);
	g_free(view->root);
	if (view->job)
		insight_ai_automatic_free(view->job);
	g_ptr_array_unref(view->steps);
	g_clear_object(&view->cancel);
	g_free(view);
}

/* EN: Cancel data when its dialog closes. widget is unused.
 * RU: Отменяет data при закрытии окна. widget не используется. */
static void close_manual(G_GNUC_UNUSED GtkWidget *widget, gpointer data)
{
	ManualDebug *view = data;
	view->closed = TRUE;
	if (view->cancel)
		g_cancellable_cancel(view->cancel);
}

/* EN: Reflect the state of view's local replay in its controls.
 * RU: Отражает состояние локального повтора view в интерфейсе. */
static void manual_controls(ManualDebug *view)
{
	gboolean idle = view->cancel == NULL;
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view->transcript));
	gtk_widget_set_sensitive(view->config, idle);
	gtk_widget_set_sensitive(view->run, idle);
	gtk_widget_set_sensitive(view->inspection, idle);
	gtk_widget_set_sensitive(view->stop, !idle);
	gtk_widget_set_sensitive(view->reply, idle && gtk_text_buffer_get_char_count(buffer) > 0);
}

/* EN: Confirm path is a safe project-relative filename or the permitted empty working directory.
 * RU: Проверяет допустимый относительный путь path либо разрешённую пустую папку. */
gboolean insight_ai_language_relative(const gchar *path, gboolean allow_empty)
{
	if (!*path)
		return allow_empty;
	gchar **parts = g_strsplit(path, "/", -1);
	gboolean valid = strlen(path) <= 1024;
	for (guint n = 0; valid && parts[n]; n++)
		valid = insight_ai_source_component_valid(parts[n]);
	g_strfreev(parts);
	return valid;
}

/* EN: Capture a fresh launch recipe from view and require a project-relative entry. Return owned job or NULL.
 * RU: Читает параметры view и требует относительный вход проекта. Возвращает задачу либо NULL. */
static InsightAiAutomatic *capture_recipe(ManualDebug *view)
{
	InsightAiAutomatic *job = g_new0(InsightAiAutomatic, 1);
	job->directory = g_strdup(view->directory);
	job->python = g_strdup(view->python);
	job->debug_helper = g_build_filename(app->datadir, "insight", "tools", "ai_automatic_debug.py", NULL);
	job->executable = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(view->entry))));
	job->cwd = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(view->cwd))));
	job->build = g_strdup(gtk_entry_get_text(GTK_ENTRY(view->build)));
	job->argument_text = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(view->arguments))));
	job->language = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->language)));
	job->timeout = 120;
	if (!g_strcmp0(job->cwd, "."))
		*job->cwd = '\0';
	if (g_str_has_prefix(job->executable, "./"))
		memmove(job->executable, job->executable + 2, strlen(job->executable) - 1);
	gboolean valid = job->language && insight_ai_language_relative(job->executable, FALSE) && insight_ai_language_relative(job->cwd, TRUE) &&
		(!*job->argument_text || g_shell_parse_argv(job->argument_text, NULL, &job->arguments, NULL));
	if (!valid)
	{
		gtk_label_set_text(GTK_LABEL(view->status), insight_tr("Check the entry, working directory and argument quotes."));
		insight_ai_automatic_free(job);
		return NULL;
	}
	return job;
}

/* EN: Run view's saved recipe and typed steps in task; object is unused. cancel stops local work.
 * RU: Выполняет сохранённые параметры и шаги view в task. object не используется, cancel отменяет запуск. */
static void manual_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
	const ManualDebug *view = data;
	gchar *log = insight_ai_automatic_probe(view->job, view->commit, view->steps, cancel);
	g_task_return_pointer(task, log, g_free);
}

/* EN: Display the observed log from result in object and restore manual controls. data is unused.
 * RU: Показывает вывод result в object и восстанавливает кнопки. data не используется. */
static void manual_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
	ManualDebug *view = g_object_get_data(object, "insight-manual-language-debug");
	GError *error = NULL;
	gchar *log = g_task_propagate_pointer(G_TASK(result), &error);
	if (!view->closed)
	{
		g_clear_object(&view->cancel);
		if (log)
		{
			gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view->transcript)), log, -1);
			insight_ai_debug_sources_update(view->sources, view->commit, log);
		}
		gtk_label_set_text(GTK_LABEL(view->status), insight_tr(log ? "Debugger output is ready." : "Debugger replay stopped."));
		manual_controls(view);
	}
	g_clear_error(&error);
	g_free(log);
}

#include "insight-ai-language-launch.inc"

/* EN: Send data's displayed debugger output and exact commit to a semi-automatic assistant.
 * RU: Передаёт вывод и точный коммит data полуавтоматическому помощнику. */
static void explain_manual(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	ManualDebug *view = data;
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view->transcript));
	GtkTextIter first, last;
	gtk_text_buffer_get_bounds(buffer, &first, &last);
	gchar *text = gtk_text_buffer_get_text(buffer, &first, &last, FALSE);
	insight_ai_language_reply(view->dialog, view->directory, view->commit, view->last_source, text, view->job);
	g_free(text);
}

/* EN: Stop the replay in data. button is unused.
 * RU: Останавливает повтор data. button не используется. */
static void stop_manual(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	ManualDebug *view = data;
	if (view->cancel)
		g_cancellable_cancel(view->cancel);
}

/* EN: Add a labeled callback button with name to bar, bound to view.
 * RU: Добавляет к bar кнопку label с именем name и обработчиком cb для view. */
static GtkWidget *debug_button(GtkWidget *bar, const gchar *label, const gchar *name, GCallback cb, ManualDebug *view)
{
	GtkWidget *button = gtk_button_new_with_label(insight_tr(label));
	gtk_widget_set_name(button, name);
	gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
	g_signal_connect(button, "clicked", cb, view);
	return button;
}

/* EN: Open a manual debugger at commit from directory. entry/build/cwd are suggestions.
 * running optionally supplies a paused automatic run's launch recipe.
 * RU: Открывает ручной отладчик на commit из directory. entry/build/cwd задают начальные значения.
 * При наличии running копирует параметры остановленного автоматического запуска. */
void insight_ai_language_debug(GtkWidget *parent, const gchar *directory, const gchar *commit,
	const gchar *entry, const gchar *build, const gchar *cwd, const InsightAiAutomatic *running)
{
	if (!insight_private_git_object_id(commit))
		return;
	ManualDebug *view = g_new0(ManualDebug, 1);
	view->directory = g_strdup(directory);
	view->root = app->project ? project_get_base_path() : NULL;
	view->commit = g_strdup(commit);
	view->steps = g_ptr_array_new_with_free_func(insight_ai_observation_free);
	view->python = running && running->python ? g_strdup(running->python) : g_find_program_in_path("python3");
	if (!view->python)
		view->python = g_strdup("python");
	GtkWidget *dialog = view->dialog = gtk_dialog_new_with_buttons(insight_tr("Experiment language debugger"),
		GTK_WINDOW(parent), GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_window_set_default_size(GTK_WINDOW(dialog), 900, 600);
	gtk_widget_set_name(dialog, "insight-ai-language-debug");
	g_object_set_data_full(G_OBJECT(dialog), "insight-manual-language-debug", view, free_manual);
	g_signal_connect(dialog, "destroy", G_CALLBACK(close_manual), view);
	g_signal_connect_swapped(dialog, "response", G_CALLBACK(gtk_widget_destroy), dialog);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);

	gchar *hint = running ? g_strdup(running->executable) : entry ? g_strdup(entry) :
		insight_ai_language_entry(directory, commit, NULL);
	const gchar *backend = running ? running->language : insight_ai_language_backend(hint);
	if (running)
	{
		build = running->build;
		cwd = running->cwd;
	}
	GtkWidget *config = view->config = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(config), 4);
	gtk_grid_set_column_spacing(GTK_GRID(config), 8);
	gtk_box_pack_start(GTK_BOX(box), config, FALSE, FALSE, 0);
	view->language = gtk_combo_box_text_new();
	gtk_widget_set_name(view->language, "insight-ai-language-backend");
	const gchar *ids[] = {"swift", "javascript", "typescript", "chromium", "python", "lua", "java", "bash", "ash"};
	const gchar *labels[] = {"Swift (LLDB)", "JavaScript (Node.js)", "TypeScript (Node.js)",
		insight_tr("JavaScript / TypeScript (Chromium)"), "Python", "Lua", "Java (JDI)", "Bash", "ash"};
	for (guint n = 0; n < G_N_ELEMENTS(ids); n++)
		gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->language), ids[n], labels[n]);
	gtk_combo_box_set_active_id(GTK_COMBO_BOX(view->language), backend ? backend : "swift");
	GtkWidget *label = gtk_label_new(insight_tr("Debugger"));
	gtk_label_set_xalign(GTK_LABEL(label), 0);
	gtk_grid_attach(GTK_GRID(config), label, 0, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(config), view->language, 1, 0, 1, 1);
	view->entry = debug_entry(GTK_GRID(config), 1, "Program or source entry", "insight-ai-language-entry", hint);
	view->build = debug_entry(GTK_GRID(config), 2, "Build command (optional)", "insight-ai-language-build", build);
	view->cwd = debug_entry(GTK_GRID(config), 3, "Working directory (relative)", "insight-ai-language-cwd", cwd);
	view->arguments = debug_entry(GTK_GRID(config), 4, "Program arguments", "insight-ai-language-args",
		running ? (running->frozen_arguments ? running->frozen_arguments : running->argument_text) : NULL);
	view->run = debug_button(box, "Run saved program", "insight-ai-language-run", G_CALLBACK(run_manual), view);
	gtk_widget_set_halign(view->run, GTK_ALIGN_START);
	gtk_widget_set_tooltip_text(view->arguments, insight_tr("Chromium accepts --scenario FILE and --dev COMMAND --route /path."));
	debug_button(box, "Record browser scenario…", "insight-ai-language-record", G_CALLBACK(record_browser), view);

	GtkWidget *inspections = view->inspection = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_box_pack_start(GTK_BOX(box), inspections, FALSE, FALSE, 0);
	GtkWidget *point = gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(point), 8);
	gtk_box_pack_start(GTK_BOX(inspections), point, FALSE, FALSE, 0);
	view->source = debug_entry(GTK_GRID(point), 0, "Breakpoint source (relative)", "insight-ai-language-source", entry ? entry : hint);
	g_free(hint);
	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(inspections), bar, FALSE, FALSE, 0);
	view->line = debug_number(bar, "Line", "insight-ai-language-line", 2000000);
	view->frame = debug_number(bar, "Frame", "insight-ai-language-frame", 64);
	view->thread = debug_number(bar, "Thread", "insight-ai-language-thread", 65535);
	view->action = gtk_combo_box_text_new();
	const gchar *steps[] = {"inspect", "next", "step", "finish", "continue"};
	const gchar *step_labels[] = {"Inspect", "Step over", "Step into", "Step out", "Continue"};
	for (guint n = 0; n < G_N_ELEMENTS(steps); n++)
		gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->action), steps[n], insight_tr(step_labels[n]));
	gtk_combo_box_set_active(GTK_COMBO_BOX(view->action), 0);
	gtk_widget_set_name(view->action, "insight-ai-language-action");
	gtk_box_pack_start(GTK_BOX(bar), view->action, FALSE, FALSE, 0);
	GtkWidget *observe = debug_button(bar, "Run observation", "insight-ai-language-observe", G_CALLBACK(run_manual), view);
	g_object_set_data(G_OBJECT(observe), "observe", GINT_TO_POINTER(1));
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	view->transcript = gtk_text_view_new();
	view->sources = insight_ai_debug_sources(GTK_WINDOW(dialog), view->directory);
	gtk_box_pack_start(GTK_BOX(box), view->sources, FALSE, TRUE, 0);
	gtk_widget_set_name(view->transcript, "insight-ai-language-output");
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view->transcript), TRUE);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view->transcript), FALSE);
	gtk_container_add(GTK_CONTAINER(scroll), view->transcript);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 3);

	view->status = gtk_label_new(insight_tr("A zero line continues from the last observation on this commit."));
	gtk_box_pack_start(GTK_BOX(box), view->status, FALSE, FALSE, 3);
	bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
	view->reply = debug_button(bar, "Send output to AI…", "insight-ai-language-explain", G_CALLBACK(explain_manual), view);
	view->stop = debug_button(bar, "Stop", "insight-ai-language-stop", G_CALLBACK(stop_manual), view);
	manual_controls(view);
	gtk_widget_show_all(dialog);
}
