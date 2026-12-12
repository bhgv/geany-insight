/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Browse independent project worktrees and transfer reviewed text to the open project.
 * RU: Показывает отдельные рабочие копии проекта и переносит проверенный текст в открытый проект. */
#include "../insight/desktop/glib_compat.h"
#include "geany.h"
#include "app.h"
#include "build.h"
#include "document.h"
#include "insight-ai-drafts.h"
#include "insight-ai-experiment.h"
#include "insight-ai-automatic.h"
#include "insight-ai-search.h"
#include "insight-ai-workspace.h"
#include "insight-diff.h"
#include "insight-experiment-git.h"
#include "insight-experiment-advanced.h"
#include "insight-experiment-graph.h"
#include "insight-project-git.h"
#include "insight-experiment-run.h"
#include "insight-experiment-transfer.h"
#include "insight-experiments.h"
#include "insight-i18n.h"
#include "insight-source-variant-git.h"
#include "insight-workbench.h"
#include "project.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "../insight/desktop/project_db.h"
#include <string.h>

enum { EXPERIMENT_TEXT_LIMIT = 1024 * 1024 };

typedef struct
{
	gchar *project, *root, *directory;
	GtkWidget *window, *branches, *against, *files, *status, *changed, *apply, *compare;
	GtkListStore *rows;
} ExperimentView;

typedef struct
{
	gchar *project, *root, *directory, *relative, *target, *before, *after;
	gboolean exists;
	GeanyDocument *doc;
} ExperimentEdit;

/* EN: Release the identity and captured texts in data.
 * RU: Освобождает идентификатор и снимки data. */
static void free_edit(gpointer data)
{
	ExperimentEdit *edit = data;
	g_free(edit->project);
	g_free(edit->root);
	g_free(edit->directory);
	g_free(edit->relative);
	g_free(edit->target);
	g_free(edit->before);
	g_free(edit->after);
	g_free(edit);
}

/* EN: Return whether project and root are the currently open working project.
 * RU: Проверяет, совпадают ли project и root с открытым рабочим проектом. */
static gboolean current_project(const gchar *project, const gchar *root)
{
	gchar *active = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(project, app->project->file_name) && !g_strcmp0(root, active);
	g_free(active);
	return same;
}

/* EN: Return UTF-8 of path, preferring its open editor buffer. exists distinguishes missing from unsupported.
 * RU: Возвращает UTF-8 path с приоритетом открытого буфера. exists отличает отсутствие от неподдерживаемого текста. */
static gchar *file_text(const gchar *path, gboolean *exists)
{
	*exists = FALSE;
	GeanyDocument *doc = document_find_by_filename(path);
	if (DOC_VALID(doc))
	{
		*exists = TRUE;
		gint length = sci_get_length(doc->editor->sci);
		gchar *text = length <= EXPERIMENT_TEXT_LIMIT ? sci_get_contents(doc->editor->sci, -1) : NULL;
		if (text && (strlen(text) != (gsize)length || !g_utf8_validate(text, length, NULL)))
			g_clear_pointer(&text, g_free);
		return text;
	}
	gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
	GFile *file = native ? g_file_new_for_path(native) : NULL;
	GFileType type = file ? g_file_query_file_type(file, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) : G_FILE_TYPE_UNKNOWN;
	*exists = type != G_FILE_TYPE_UNKNOWN;
	GFileInputStream *stream = type == G_FILE_TYPE_REGULAR ? g_file_read(file, NULL, NULL) : NULL;
	gchar *text = NULL;
	if (stream)
	{
		gsize length = 0;
		text = g_malloc(EXPERIMENT_TEXT_LIMIT + 2);
		if (!g_input_stream_read_all(G_INPUT_STREAM(stream), text, EXPERIMENT_TEXT_LIMIT + 1, &length, NULL, NULL) ||
			length > EXPERIMENT_TEXT_LIMIT || memchr(text, 0, length) || !g_utf8_validate(text, length, NULL))
			g_clear_pointer(&text, g_free);
		else
			text[length] = '\0';
	}
	g_clear_object(&stream);
	g_clear_object(&file);
	g_free(native);
	return text;
}

/* EN: Capture both versions of relative for view and id. Return NULL if the source cannot be compared.
 * RU: Снимает обе версии relative для view и id. Возвращает NULL, если сравнение невозможно. */
static ExperimentEdit *capture_edit(ExperimentView *view, const gchar *id, const gchar *relative)
{
	gchar *tree = insight_experiment_worktree(view->directory, id, FALSE);
	gchar *files = tree ? g_build_filename(tree, "files", NULL) : NULL;
	gchar *experiment = insight_experiment_source_path(files, relative, TRUE);
	gchar *target = insight_experiment_source_path(view->root, relative, TRUE);
	ExperimentEdit *edit = NULL;
	if (experiment && target)
	{
		gboolean alternate_exists;
		edit = g_new0(ExperimentEdit, 1);
		edit->project = g_strdup(view->project);
		edit->directory = g_strdup(view->directory);
		edit->root = g_strdup(view->root);
		edit->relative = g_strdup(relative);
		edit->target = g_strdup(target);
		edit->before = file_text(target, &edit->exists);
		edit->after = file_text(experiment, &alternate_exists);
		if ((!edit->exists && !alternate_exists) || (edit->exists && !edit->before) ||
			(alternate_exists && !edit->after))
		{
			free_edit(edit);
			edit = NULL;
		}
	}
	g_free(target);
	g_free(experiment);
	g_free(files);
	g_free(tree);
	return edit;
}

/* EN: Validate edit's unchanged destination and capture the opened target before applying any changes.
 * RU: Проверяет неизменность назначения edit и получает открытый буфер до внесения правок. */
static gboolean validate_edit(ExperimentEdit *edit, const gchar *code)
{
	gchar *path = insight_experiment_source_path(edit->root, edit->relative, TRUE);
	if (!path || !current_project(edit->project, edit->root) || !code ||
		strlen(code) > EXPERIMENT_TEXT_LIMIT || !g_utf8_validate(code, -1, NULL))
	{
		g_free(path);
		return FALSE;
	}
	gboolean exists;
	gchar *before = file_text(path, &exists);
	gboolean valid = exists == edit->exists && !g_strcmp0(before, edit->before);
	g_free(before);
	if (valid && exists)
	{
		gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
		edit->doc = document_find_by_filename(path);
		if (!edit->doc && native)
			edit->doc = document_open_file(native, FALSE, NULL, NULL);
		g_free(native);
		before = file_text(path, &exists);
		valid = DOC_VALID(edit->doc) && !edit->doc->readonly &&
			!scintilla_send_message(edit->doc->editor->sci, SCI_GETREADONLY, 0, 0) &&
			!g_strcmp0(before, edit->before);
		g_free(before);
	}
	g_free(path);
	return valid;
}

/* EN: Keep an existing edit buffer in a separate private branch before replacement.
 * RU: Сохраняет существующий буфер edit в отдельной закрытой ветке перед заменой. */
static gboolean back_up(ExperimentEdit *edit)
{
	if (!edit->exists)
		return TRUE;
	gchar *identity = insight_canonicalize_filename(edit->target, NULL);
	gchar *prefix = insight_variant_git_prefix(identity);
	gchar *id = g_uuid_string_random();
	gchar *ref = g_strconcat(prefix, "backup-", id, NULL);
	gchar *saved = insight_variant_git_commit(edit->directory, ref, NULL, NULL, edit->before);
	gboolean ok = saved != NULL;
	g_free(saved);
	g_free(ref);
	g_free(id);
	g_free(prefix);
	g_free(identity);
	return ok;
}

/* EN: Apply code to the validated experiment edit as one buffer operation, or open a new project draft.
 * RU: Применяет code к проверенному буферу edit одной правкой либо открывает новый черновик проекта. */
static void apply_edit(ExperimentEdit *edit, const gchar *code)
{
	if (!edit->exists)
	{
		insight_ai_drafts_document(edit->root, edit->target, code);
		return;
	}
	ScintillaObject *sci = edit->doc->editor->sci;
	sci_start_undo_action(sci);
	scintilla_send_message(sci, SCI_SETTARGETRANGE, 0, strlen(edit->before));
	scintilla_send_message(sci, SCI_REPLACETARGET, strlen(code), (sptr_t)code);
	sci_end_undo_action(sci);
}

/* EN: Apply a chosen merge result code from data with a verified backup. Return error on conflict.
 * RU: Применяет выбранный результат code из data после резервной копии. При конфликте заполняет error. */
static gboolean apply_blocks(const gchar *code, gpointer data, GError **error)
{
	ExperimentEdit *edit = data;
	if (!validate_edit(edit, code) || (g_strcmp0(edit->before, code) && !back_up(edit)))
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
			"The project source changed or the experiment backup could not be saved.");
		return FALSE;
	}
	if (g_strcmp0(edit->before, code))
		apply_edit(edit, code);
	return TRUE;
}

/* EN: Review the currently selected experiment from view. button is unused.
 * RU: Показывает слияние выбранного эксперимента view. button не используется. */
static void merge_experiment(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	ExperimentView *view = data;
	gchar *id = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->branches)));
	g_object_ref(view->window);
	insight_experiment_transfer_show(view->window, view->project, view->root, view->directory, id);
	g_free(id);
	g_object_unref(view->window);
}

/* EN: Restore one transfer into the active project in data. button is unused.
 * RU: Восстанавливает перенос в активном проекте data. button не используется. */
static void restore_experiment(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	ExperimentView *view = data;
	g_object_ref(view->window);
	insight_experiment_transfer_restore(view->window, view->project, view->root, view->directory);
	g_object_unref(view->window);
}

/* EN: Reopen the selected branch's AI workflow from view. button is unused.
 * RU: Открывает сохранённый сценарий ИИ выбранной ветки view. button не используется. */
static void show_experiment_ai(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	ExperimentView *view = data;
	const gchar *id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->branches));
	insight_ai_experiment_show(view->window, view->project, view->root, view->directory, id, FALSE);
}

/* EN: Compare the selected committed branch of data with its chosen peer. button is unused.
 * RU: Сравнивает коммит выбранной ветки data с выбранной базой. button не используется. */
static void compare_experiment_graphs(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	ExperimentView *view = data;
	const gchar *id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->branches));
	const gchar *peer = gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->against));
	if (!id || !current_project(view->project, view->root))
		return;
	insight_project_git_flush();
	gchar *left = insight_experiment_tip(view->directory, insight_experiment_id_valid(peer) ? peer : NULL);
	gchar *right = insight_experiment_tip(view->directory, id);
	insight_experiment_graph_show(view->window, view->directory, left, right, id, view->root, FALSE);
	g_free(left);
	g_free(right);
}

/* EN: Export the selected branch from view via button. Returns silently when no branch is selected.
 * RU: Экспортирует выбранную ветку view через button. При отсутствии ветки ничего не делает. */
static void export_experiment(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	ExperimentView *view = data;
	gchar *id = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->branches)));
	if (id)
	{
		g_object_ref(view->window);
		insight_experiment_export_patch(view->window, view->directory, id);
		g_object_unref(view->window);
	}
	g_free(id);
}

/* EN: Import a text patch for data and select the new experiment. button is unused.
 * RU: Импортирует текстовый патч для data и выбирает новую ветку. button не используется. */
static void import_experiment(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	ExperimentView *view = data;
	if (!current_project(view->project, view->root))
		return;
	g_object_ref(view->window);
	gchar *id = insight_experiment_import_patch(view->window, view->directory);
	if (id && !gtk_widget_in_destruction(view->window) && gtk_widget_get_visible(view->window))
	{
		GKeyFile *record = insight_experiment_load(view->directory, "experiment-records", id);
		gchar *name = record ? g_key_file_get_string(record, "experiment", "name", NULL) : NULL;
		gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->branches), id, name ? name : id);
		gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(view->against), id, name ? name : id);
		gtk_combo_box_set_active_id(GTK_COMBO_BOX(view->branches), id);
		g_free(name);
		g_clear_pointer(&record, g_key_file_unref);
	}
	g_free(id);
	g_object_unref(view->window);
}

/* EN: Open the automatic AI journal for the selected experiment in data. button is unused.
 * RU: Открывает отчёт автоматического ИИ для выбранного эксперимента из data. button не используется. */
static void show_experiment_automatic(G_GNUC_UNUSED GtkWidget *button, gpointer data)
{
	ExperimentView *view = data;
	const gchar *id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(view->branches));
	if (id)
		insight_ai_automatic_report(view->window, view->project, view->root, view->directory, id);
}

#include "insight-experiments-window.inc"
