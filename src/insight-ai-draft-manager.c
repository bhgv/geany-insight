/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Manages reviewed AI drafts in the active project without opening tabs to save.
 * RU: Управляет черновиками ИИ текущего проекта и сохраняет их без открытия вкладок. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "editor.h"
#include "insight-ai-drafts.h"
#include "insight-ai-project.h"
#include "insight-i18n.h"
#include "project.h"
#include "sciwrappers.h"
#include "ui_utils.h"

enum { DRAFT_NAME, DRAFT_PATH, DRAFT_STATE, DRAFT_COLUMNS };
enum { DRAFT_OPEN = 10, DRAFT_SAVE, DRAFT_ANALYZE, DRAFT_DISCARD };

typedef struct
{
	GtkWidget *dialog;
	GtkTreeSelection *selection;
	GtkListStore *rows;
	GtkTextBuffer *preview;
	GtkLabel *status;
	gchar *project;
	gchar *root;
} DraftManager;

/* EN: Return the selected path list from manager and set all_closed when none has an open tab.
 * RU: Возвращает выбранные пути из manager и задаёт all_closed, если среди них нет открытых вкладок. */
static GPtrArray *selected_paths(DraftManager *manager, gboolean *all_closed)
{
	GtkTreeModel *model;
	GList *rows = gtk_tree_selection_get_selected_rows(manager->selection, &model);
	GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
	*all_closed = rows != NULL;
	for (GList *row = rows; row; row = row->next)
	{
		GtkTreeIter iter;
		gchar *path = NULL;
		if (gtk_tree_model_get_iter(model, &iter, row->data))
			gtk_tree_model_get(model, &iter, DRAFT_PATH, &path, -1);
		if (path)
		{
			if (document_find_by_filename(path))
				*all_closed = FALSE;
			g_ptr_array_add(paths, path);
		}
	}
	g_list_free_full(rows, (GDestroyNotify)gtk_tree_path_free);
	return paths;
}

/* EN: Update the preview and available responses for manager in data. selection is unused.
 * RU: Обновляет просмотр и доступные команды manager из data. selection не используется. */
static void selection_changed(G_GNUC_UNUSED GtkTreeSelection *selection, gpointer data)
{
	DraftManager *manager = data;
	gboolean closed;
	GPtrArray *paths = selected_paths(manager, &closed);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(manager->dialog), DRAFT_OPEN, paths->len > 0);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(manager->dialog), DRAFT_ANALYZE, paths->len > 0);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(manager->dialog), DRAFT_SAVE, closed);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(manager->dialog), DRAFT_DISCARD, closed);
	gchar *text = NULL;
	if (paths->len == 1)
	{
		const gchar *path = g_ptr_array_index(paths, 0);
		GeanyDocument *doc = document_find_by_filename(path);
		if (DOC_VALID(doc))
		{
			ScintillaObject *sci = doc->editor->sci;
			text = sci_get_contents_range(sci, 0, MIN(131072, sci_get_length(sci)));
		}
		else
			text = insight_ai_drafts_text(path);
	}
	gchar *valid = text ? g_utf8_make_valid(text, -1) : NULL;
	gtk_text_buffer_set_text(manager->preview, valid ? valid : "", -1);
	g_free(valid);
	g_free(text);
	g_ptr_array_unref(paths);
}

/* EN: Refresh manager's rows using the active project's current drafts.
 * RU: Обновляет строки manager по актуальным черновикам текущего проекта. */
static void reload_rows(DraftManager *manager)
{
	gtk_list_store_clear(manager->rows);
	GFile *root = g_file_new_for_path(manager->root);
	GPtrArray *paths = insight_ai_drafts_project_paths();
	for (guint n = 0; n < paths->len; n++)
	{
		const gchar *path = g_ptr_array_index(paths, n);
		GFile *file = g_file_new_for_path(path);
		gchar *relative = g_file_get_relative_path(root, file);
		gboolean opened = document_find_by_filename(path) != NULL;
		gtk_list_store_insert_with_values(manager->rows, NULL, -1,
			DRAFT_NAME, relative ? relative : path, DRAFT_PATH, path,
			DRAFT_STATE, insight_tr(opened ? "Open in editor" : "In memory"), -1);
		g_free(relative);
		g_object_unref(file);
	}
	g_object_unref(root);
	g_ptr_array_unref(paths);
	selection_changed(manager->selection, manager);
}

/* EN: Verify that the open project and base folder still match manager.
 * RU: Проверяет, совпадают ли открытый проект и корневая папка с manager. */
static gboolean same_project(const DraftManager *manager)
{
	if (!app->project || g_strcmp0(manager->project, app->project->file_name))
		return FALSE;
	gchar *root = project_get_base_path();
	gboolean same = !g_strcmp0(manager->root, root);
	g_free(root);
	return same;
}

/* EN: Ask before removing closed drafts from dialog. Return TRUE only on explicit approval.
 * RU: Спрашивает об удалении закрытых черновиков из dialog. Возвращает TRUE только после подтверждения. */
static gboolean confirm_discard(GtkWindow *dialog)
{
	GtkWidget *question = gtk_message_dialog_new(dialog, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE, "%s",
		insight_tr("Discard the selected drafts from memory?"));
	gtk_widget_set_name(question, "insight-ai-discard-drafts-confirm");
	gtk_dialog_add_buttons(GTK_DIALOG(question), insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Discard drafts"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(question), GTK_RESPONSE_CANCEL);
	gboolean accepted = gtk_dialog_run(GTK_DIALOG(question)) == GTK_RESPONSE_ACCEPT;
	gtk_widget_destroy(question);
	return accepted;
}

/* EN: Open the active project's draft manager and perform selected actions.
 * RU: Открывает управление черновиками текущего проекта и выполняет выбранные действия. */
void insight_ai_drafts_manage(void)
{
	if (!app->project)
		return;
	DraftManager manager = {.project = g_strdup(app->project->file_name), .root = project_get_base_path()};
	if (!manager.root)
	{
		g_free(manager.project);
		return;
	}
	manager.dialog = gtk_dialog_new_with_buttons(insight_tr("AI project drafts"),
		GTK_WINDOW(main_widgets.window), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		insight_tr("Close"), GTK_RESPONSE_CLOSE, insight_tr("Open"), DRAFT_OPEN,
		insight_tr("Save closed drafts"), DRAFT_SAVE, insight_tr("Analyze selected"), DRAFT_ANALYZE,
		insight_tr("Discard drafts"), DRAFT_DISCARD, NULL);
	gtk_widget_set_name(manager.dialog, "insight-ai-draft-manager");
	gtk_widget_set_name(gtk_dialog_get_widget_for_response(GTK_DIALOG(manager.dialog), DRAFT_SAVE),
		"insight-ai-draft-save");
	gtk_widget_set_name(gtk_dialog_get_widget_for_response(GTK_DIALOG(manager.dialog), DRAFT_DISCARD),
		"insight-ai-draft-discard");
	gtk_window_set_default_size(GTK_WINDOW(manager.dialog), 780, 480);

	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(manager.dialog));
	GtkWidget *panes = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
	GtkWidget *left = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *right = gtk_scrolled_window_new(NULL, NULL);
	gtk_paned_pack1(GTK_PANED(panes), left, TRUE, FALSE);
	gtk_paned_pack2(GTK_PANED(panes), right, TRUE, FALSE);
	gtk_paned_set_position(GTK_PANED(panes), 300);
	gtk_box_pack_start(GTK_BOX(box), panes, TRUE, TRUE, 6);
	manager.rows = gtk_list_store_new(DRAFT_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
	gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(manager.rows), DRAFT_NAME, GTK_SORT_ASCENDING);
	GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(manager.rows));
	gtk_widget_set_name(tree, "insight-ai-draft-list");
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("File"),
		gtk_cell_renderer_text_new(), "text", DRAFT_NAME, NULL);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, insight_tr("Status"),
		gtk_cell_renderer_text_new(), "text", DRAFT_STATE, NULL);
	gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(tree), DRAFT_PATH);
	gtk_container_add(GTK_CONTAINER(left), tree);
	manager.selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(tree));
	gtk_tree_selection_set_mode(manager.selection, GTK_SELECTION_MULTIPLE);
	GtkWidget *preview = gtk_text_view_new();
	gtk_widget_set_name(preview, "insight-ai-draft-preview");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(preview), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(preview), TRUE);
	manager.preview = gtk_text_view_get_buffer(GTK_TEXT_VIEW(preview));
	gtk_container_add(GTK_CONTAINER(right), preview);
	const gchar *hint = "Select drafts to open, save or analyze. Use the editor to save open drafts.";
	manager.status = GTK_LABEL(gtk_label_new(insight_tr(hint)));
	gtk_widget_set_name(GTK_WIDGET(manager.status), "insight-ai-draft-status");
	gtk_label_set_xalign(manager.status, 0);
	gtk_label_set_line_wrap(manager.status, TRUE);
	gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(manager.status), FALSE, FALSE, 6);
	g_signal_connect(manager.selection, "changed", G_CALLBACK(selection_changed), &manager);
	reload_rows(&manager);
	gtk_widget_show_all(manager.dialog);

	GPtrArray *result = NULL;
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(manager.dialog))) >= DRAFT_OPEN &&
		response <= DRAFT_DISCARD && same_project(&manager))
	{
		gboolean closed;
		GPtrArray *paths = selected_paths(&manager, &closed);
		if (paths->len && (response == DRAFT_OPEN || response == DRAFT_ANALYZE))
		{
			result = paths;
			break;
		}
		if (closed && (response == DRAFT_SAVE || (response == DRAFT_DISCARD &&
			confirm_discard(GTK_WINDOW(manager.dialog)) && same_project(&manager))))
		{
			GError *error = NULL;
			gboolean ok = response == DRAFT_SAVE ? insight_ai_drafts_publish(paths, &error) :
				insight_ai_drafts_discard(paths, &error);
			if (ok)
			{
				reload_rows(&manager);
				gtk_label_set_text(manager.status, insight_tr(response == DRAFT_SAVE ?
					"Selected drafts saved to the project." : "Selected drafts discarded."));
			}
			else if (error)
				gtk_label_set_text(manager.status, insight_tr(error->message));
			g_clear_error(&error);
		}
		g_ptr_array_unref(paths);
	}

	g_signal_handlers_disconnect_by_data(manager.selection, &manager);
	gtk_widget_destroy(manager.dialog);
	g_object_unref(manager.rows);
	if (result && response == DRAFT_ANALYZE)
		insight_ai_analyze_sources(result, TRUE);
	else if (result)
		for (guint n = 0; n < result->len; n++)
		{
			const gchar *path = g_ptr_array_index(result, n);
			gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
			if (native)
				document_open_file(native, FALSE, NULL, NULL);
			g_free(native);
		}
	g_clear_pointer(&result, g_ptr_array_unref);
	g_free(manager.root);
	g_free(manager.project);
}
