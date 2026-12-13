/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Reviews generated sources, creates Geany projects and exposes the AI toolbar menu.
 * RU: Показывает сгенерированные исходники, создаёт проекты Geany и добавляет меню ИИ на тулбар. */

#include "geany.h"
#include "insight-experiments.h"
#include "insight-ai-search-results.h"
#include "app.h"
#include "document.h"
#include "insight-ai.h"
#include "insight-ai-actions.h"
#include "insight-ai-drafts.h"
#include "insight-ai-e2e-report.h"
#include "insight-ai-changes.h"
#include "insight-ai-project.h"
#include "insight-ai-workspace.h"
#include "insight-editor-ai.h"
#include "insight-i18n.h"
#include "insight-help.h"
#include "project.h"
#include "toolbar.h"
#include "ui_utils.h"
#include "utils.h"
#include "../insight/desktop/ai_source_plan.h"

#include <errno.h>
#include <glib/gstdio.h>
#include "insight-ai-practice.inc"

typedef struct
{
	const GPtrArray *files;
	gboolean include[16];
	gboolean switching;
	GtkComboBox *list;
	GtkToggleButton *include_file;
	GtkTextBuffer *body;
	GtkTextBuffer *original;
	const gchar *root;
} SourcePreview;

/* EN: Show the selected generated file in preview. combo supplies its index.
 * RU: Показывает выбранный исходник в preview. combo задаёт его индекс. */
static void preview_file_changed(GtkComboBox *combo, gpointer data)
{
	SourcePreview *preview = data;
	gint index = gtk_combo_box_get_active(combo);
	if (index < 0)
		return;
	const InsightAiFile *file = g_ptr_array_index(preview->files, index);
	gsize length;
	const gchar *contents = g_bytes_get_data(file->data, &length);
	gtk_text_buffer_set_text(preview->body, contents ? contents : "", length);
	if (preview->original)
	{
		gchar *current = insight_ai_workspace_original(preview->root, file);
		gtk_text_buffer_set_text(preview->original, current ? current : "", -1);
		g_free(current);
	}
	preview->switching = TRUE;
	gtk_toggle_button_set_active(preview->include_file, preview->include[index]);
	preview->switching = FALSE;
}

/* EN: Record whether the current file in the preview from data is included via toggle.
 * RU: Запоминает по toggle, будет ли создан текущий файл в preview из data. */
static void preview_include_changed(GtkToggleButton *toggle, gpointer data)
{
	SourcePreview *preview = data;
	gint index = gtk_combo_box_get_active(preview->list);
	if (index >= 0 && !preview->switching)
		preview->include[index] = gtk_toggle_button_get_active(toggle);
}

/* EN: Return a fresh array of borrowed files selected in preview.
 * RU: Возвращает новый массив ссылок на выбранные файлы preview. */
static GPtrArray *preview_selection(const SourcePreview *preview)
{
	GPtrArray *selected = g_ptr_array_new();
	for (guint i = 0; i < preview->files->len; i++)
		if (preview->include[i])
			g_ptr_array_add(selected, g_ptr_array_index(preview->files, i));
	return selected;
}

/* EN: Resolve the local destination from project_file and project_root, or from the chooser and name.
 * RU: Определяет локальную папку по project_file и project_root либо по chooser и name. */
static GFile *review_destination(InsightAiSourceMode mode, const gchar *project_file,
	const gchar *project_root, GtkFileChooser *chooser, const gchar *name, GError **error)
{
	if (mode == INSIGHT_AI_EDITOR_FILES)
	{
		GFile *folder = gtk_file_chooser_get_file(chooser);
		if (!folder)
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Choose a folder for the generated files.");
		return folder;
	}
	if (mode == INSIGHT_AI_NEW_PROJECT)
	{
		GFile *parent = gtk_file_chooser_get_file(chooser);
		GFile *root = NULL;
		if (parent && g_file_is_native(parent) && insight_ai_source_component_valid(name))
			root = g_file_get_child_for_display_name(parent, name, error);
		else
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
				"Choose a local parent folder and a valid project name.");
		g_clear_object(&parent);
		return root;
	}
	gchar *current_root = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(project_file, app->project->file_name) &&
		!g_strcmp0(project_root, current_root);
	g_free(current_root);
	if (!same)
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG,
			"The project changed. Open the generator again for the current project.");
		return NULL;
	}
	gchar *path = g_filename_from_utf8(project_root, -1, NULL, NULL, error);
	GFile *root = path ? g_file_new_for_path(path) : NULL;
	g_free(path);
	return root;
}

/* EN: Add a check box to box with label, widget name and initial enabled state.
 * RU: Добавляет в box флажок с подписью label, именем name и состоянием enabled. */
static GtkWidget *source_option(GtkWidget *box, const gchar *label, const gchar *name, gboolean enabled)
{
	GtkWidget *button = gtk_check_button_new_with_label(insight_tr(label));
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(button), enabled);
	gtk_widget_set_name(button, name);
	gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
	return button;
}

/* EN: Review files with parent and apply the selection to project_file/project_root or a new project.
 * mode chooses the workflow. opened and save_failures report the outcome.
 * RU: Показывает files в parent и создаёт выбранное в project_file/project_root либо в новом проекте.
 * mode выбирает сценарий. opened и save_failures сообщают результат. */
gboolean insight_ai_project_review(GtkWindow *parent, InsightAiSourceMode mode,
	const gchar *project_file, const gchar *project_root, const GPtrArray *files, const gchar *request,
	gboolean *opened, guint *save_failures)
{
	GError *error = NULL;
	*opened = FALSE;
	*save_failures = 0;
	if (!insight_ai_sources_validate(files, &error))
	{
		GtkWidget *invalid = gtk_message_dialog_new(parent, GTK_DIALOG_DESTROY_WITH_PARENT,
			GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", insight_tr(error->message));
		gtk_dialog_run(GTK_DIALOG(invalid));
		gtk_widget_destroy(invalid);
		g_error_free(error);
		return FALSE;
	}
	gboolean new_project = mode == INSIGHT_AI_NEW_PROJECT;
	gboolean edit_project = mode == INSIGHT_AI_EDIT_PROJECT;
	gboolean editor_files = mode == INSIGHT_AI_EDITOR_FILES;
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Review generated source files"), parent,
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr(new_project ? "Create project" : edit_project ? "Apply project changes" : "Apply generated files"),
		GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-source-review");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 760, 530);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gtk_container_set_border_width(GTK_CONTAINER(box), 10);
	gtk_box_set_spacing(GTK_BOX(box), 6);
	GtkWidget *chooser = NULL, *name = NULL;
	if (new_project || editor_files)
	{
		GtkWidget *destination = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
		gtk_box_pack_start(GTK_BOX(box), destination, FALSE, FALSE, 0);
		chooser = gtk_file_chooser_button_new(insight_tr(new_project ? "Parent folder for the new project" :
			"Folder for the generated files"),
			GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER);
		gtk_widget_set_name(chooser, "insight-ai-project-parent");
		gtk_box_pack_start(GTK_BOX(destination), chooser, TRUE, TRUE, 0);
		if (editor_files)
			gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(chooser), g_get_home_dir());
		name = new_project ? gtk_entry_new() : NULL;
		if (name)
		{
			gtk_widget_set_name(name, "insight-ai-project-name");
			gtk_entry_set_placeholder_text(GTK_ENTRY(name), insight_tr("Project name"));
			gtk_box_pack_start(GTK_BOX(destination), name, TRUE, TRUE, 0);
		}
	}
	else
	{
		GtkWidget *destination = gtk_label_new(project_root);
		gtk_label_set_xalign(GTK_LABEL(destination), 0);
		gtk_label_set_selectable(GTK_LABEL(destination), TRUE);
		gtk_box_pack_start(GTK_BOX(box), destination, FALSE, FALSE, 0);
	}
	GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
	GtkWidget *list = gtk_combo_box_text_new();
	gtk_widget_set_name(list, "insight-ai-source-list");
	gtk_box_pack_start(GTK_BOX(row), list, TRUE, TRUE, 0);
	GtkWidget *include = gtk_check_button_new_with_label(insight_tr("Include this file"));
	gtk_widget_set_name(include, "insight-ai-source-include");
	gtk_box_pack_start(GTK_BOX(row), include, FALSE, FALSE, 0);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *original = NULL;
	GtkWidget *save = NULL;
	if (edit_project)
	{
		GtkWidget *panes = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
		GtkWidget *left_scroll = gtk_scrolled_window_new(NULL, NULL);
		original = gtk_text_view_new();
		gtk_widget_set_name(original, "insight-ai-source-original");
		gtk_text_view_set_editable(GTK_TEXT_VIEW(original), FALSE);
		gtk_text_view_set_monospace(GTK_TEXT_VIEW(original), TRUE);
		gtk_container_add(GTK_CONTAINER(left_scroll), original);
		gtk_paned_pack1(GTK_PANED(panes), left_scroll, TRUE, FALSE);
		gtk_paned_pack2(GTK_PANED(panes), scroll, TRUE, FALSE);
		gtk_widget_set_tooltip_text(original, insight_tr("Current source"));
		gtk_widget_set_tooltip_text(scroll, insight_tr("Proposed source"));
		gtk_box_pack_start(GTK_BOX(box), panes, TRUE, TRUE, 0);
		save = gtk_check_button_new_with_label(insight_tr("Save edited files after applying"));
		gtk_widget_set_name(save, "insight-ai-save-edits");
		gtk_box_pack_start(GTK_BOX(box), save, FALSE, FALSE, 0);
	}
	else
		gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GtkWidget *body = gtk_text_view_new();
	gtk_widget_set_name(body, "insight-ai-source-preview");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(body), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(body), TRUE);
	gtk_container_add(GTK_CONTAINER(scroll), body);
	GtkWidget *save_new = source_option(box, "Save new files to disk", "insight-ai-save-new", !editor_files);
	GtkWidget *open_new = source_option(box, "Open new files in the editor", "insight-ai-open-new", TRUE);
	gtk_widget_set_sensitive(save_new, !new_project);
	gtk_widget_set_sensitive(open_new, !editor_files);
	GtkWidget *analyse = source_option(box, "Analyze source relationships after applying",
		"insight-ai-analyze-sources", FALSE);
	GtkWidget *status = gtk_label_new(NULL);
	gtk_widget_set_name(status, "insight-ai-source-status");
	gtk_label_set_xalign(GTK_LABEL(status), 0);
	gtk_label_set_line_wrap(GTK_LABEL(status), TRUE);
	gtk_box_pack_start(GTK_BOX(box), status, FALSE, FALSE, 0);

	SourcePreview preview = {.files = files, .list = GTK_COMBO_BOX(list),
		.include_file = GTK_TOGGLE_BUTTON(include), .body = gtk_text_view_get_buffer(GTK_TEXT_VIEW(body)),
		.original = original ? gtk_text_view_get_buffer(GTK_TEXT_VIEW(original)) : NULL, .root = project_root};
	for (guint i = 0; i < files->len; i++)
	{
		const InsightAiFile *file = g_ptr_array_index(files, i);
		preview.include[i] = TRUE;
		const gchar *kind = insight_tr(file->base_sha256 ? "Edit file" : "Create file");
		gchar *label = g_strdup_printf("%s — %s", kind, file->name);
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(list), label);
		g_free(label);
	}
	g_signal_connect(list, "changed", G_CALLBACK(preview_file_changed), &preview);
	g_signal_connect(include, "toggled", G_CALLBACK(preview_include_changed), &preview);
	gtk_combo_box_set_active(GTK_COMBO_BOX(list), 0);
	gtk_widget_show_all(dialog);
	gboolean applied = FALSE;
	while (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		GPtrArray *selected = preview_selection(&preview);
		const gchar *project_name = new_project ? gtk_entry_get_text(GTK_ENTRY(name)) : NULL;
		GFile *root = NULL;
		if (insight_ai_sources_validate(selected, &error))
			root = review_destination(mode, project_file, project_root,
				chooser ? GTK_FILE_CHOOSER(chooser) : NULL, project_name, &error);
		if (root)
		{
			InsightAiPlacement placement = {
				.mode = mode,
				.name = project_name,
				.request = request,
				.save_edits = save && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(save)),
				.save_new = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(save_new)),
				.open_new = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(open_new)),
				.analyse = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(analyse))
			};
			applied = insight_ai_apply_sources(root, selected, &placement, opened, save_failures, &error);
		}
		g_clear_object(&root);
		g_ptr_array_unref(selected);
		if (applied)
			break;
		gtk_label_set_text(GTK_LABEL(status), insight_tr(error->message));
		g_clear_error(&error);
	}
	gtk_widget_destroy(dialog);
	return applied;
}

/* EN: Open the project assistant with an editable formatting or comment request selected by comments.
 * RU: Открывает помощник проекта с редактируемым запросом на форматирование или комментарии по comments. */
static void ai_source_preset(gboolean comments)
{
	if (!app->project)
		return;
	GeanyDocument *doc = document_get_current();
	gchar *root = project_get_base_path();
	gchar *relative = DOC_VALID(doc) && doc->file_name && root ?
		insight_ai_workspace_relative(root, doc->file_name) : NULL;
	const gchar *task = insight_tr(comments ?
		"Add concise comments about intent and non-obvious behavior. Preserve the program's behavior." :
		"Format the source using the project's existing style and preserve behavior.");
	gchar *prompt = relative ? g_strdup_printf("%s\n%s", task, relative) : g_strdup(task);
	insight_ai_open_project_selection(relative ? doc->file_name : NULL, NULL, prompt);
	g_free(prompt);
	g_free(relative);
	g_free(root);
}

/* EN: Run the AI toolbar/menu action identified by data. widget is unused.
 * RU: Выполняет команду ИИ из data. widget не используется. */
static void ai_action(G_GNUC_UNUSED GtkWidget *widget, gpointer data)
{
	guint action = GPOINTER_TO_UINT(data);
	if (action == 0)
		insight_editor_ai_open();
	else if (action == 4)
		insight_ai_open_compiler_errors();
	else if (action == 5)
		insight_ai_open_source_generator(INSIGHT_AI_EDITOR_FILES);
	else if (action == 6)
		insight_ai_drafts_manage();
	else if (action == 7)
		insight_ai_analyze_open_sources();
	else if (action == 8)
		insight_ai_changes_show();
	else if (action == 9)
		insight_ai_work_report_choose();
	else if (action == 10 || action == 11)
		ai_source_preset(action == 11);
	else if (action == 13)
		insight_experiments_show();
	else if (action == 14)
		insight_ai_search_pins_open();
	else if (action == 15)
		insight_ai_open_experiment();
	else if (action == 16)
		insight_help_show(NULL, "ai-experiments-tutorial.md");
	else if (action == 17)
		insight_help_show(NULL, "automatic-ai-tutorial.md");
	else if (action == 18)
		insight_ai_e2e_open();
	else if (action == 19)
		ai_practice();
	else if (action == 12)
		insight_help_show(NULL, "ai-project-diagrams.md");
	else
		insight_ai_open_source_generator(action == 1 ? INSIGHT_AI_EDIT_PROJECT :
			action == 2 ? INSIGHT_AI_PROJECT_FILES : INSIGHT_AI_NEW_PROJECT);
}

/* EN: Open the AI menu in data relative to the main toolbar button.
 * RU: Открывает меню ИИ из data рядом с кнопкой button главного тулбара. */
static void show_ai_menu(GtkToolButton *button, gpointer data)
{
	GtkMenu *menu = data;
	GtkWidget *edit = g_object_get_data(G_OBJECT(menu), "edit-project");
	GtkWidget *generate = g_object_get_data(G_OBJECT(menu), "generate-project");
	gtk_widget_set_sensitive(edit, app->project != NULL);
	gtk_widget_set_sensitive(generate, app->project != NULL);
	gtk_widget_set_sensitive(g_object_get_data(G_OBJECT(menu), "manage-drafts"), app->project != NULL);
	gtk_widget_set_sensitive(g_object_get_data(G_OBJECT(menu), "ai-changes"), app->project != NULL);
	const gchar *project_actions[] = {"work-report", "format-project", "comment-project", "experiments", "pinned-searches", "ai-experiment"};
	for (guint n = 0; n < G_N_ELEMENTS(project_actions); n++)
		gtk_widget_set_sensitive(g_object_get_data(G_OBJECT(menu), project_actions[n]), app->project != NULL);
	gtk_menu_popup_at_widget(menu, GTK_WIDGET(button), GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, NULL);
}

/* EN: Create a named, localized AI action item in menu for action.
 * RU: Создаёт в menu локализованный пункт action с именем widget_name и подписью label. */
static GtkWidget *ai_menu_item(GtkWidget *menu, const gchar *widget_name, const gchar *label, guint action)
{
	GtkWidget *item = gtk_menu_item_new();
	gtk_widget_set_name(item, widget_name);
	insight_i18n_key(G_OBJECT(item), "label", label);
	g_signal_connect(item, "activate", G_CALLBACK(ai_action), GUINT_TO_POINTER(action));
	gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
	gtk_widget_show(item);
	return item;
}

/* EN: Install the AI assistant on the main toolbar and in the native Project menu.
 * RU: Добавляет помощника ИИ на главный тулбар и в штатное меню «Проект». */
void insight_ai_project_init(void)
{
	GtkToolItem *button = gtk_tool_button_new(NULL, NULL);
	gtk_widget_set_name(GTK_WIDGET(button), "insight-ai-main-toolbar");
	gtk_tool_button_set_icon_name(GTK_TOOL_BUTTON(button), "applications-development-symbolic");
	insight_i18n_key(G_OBJECT(button), "label", "AI Assistant");
	insight_i18n_key(G_OBJECT(button), "tooltip-text", "AI Assistant");
	gtk_tool_item_set_is_important(button, TRUE);
	GtkWidget *menu = gtk_menu_new();
	g_object_set_data_full(G_OBJECT(button), "insight-ai-action-menu", g_object_ref_sink(menu), g_object_unref);
	ai_menu_item(menu, "insight-ai-write-editor", "Write or edit the current buffer with AI…", 0);
	GtkWidget *edit = ai_menu_item(menu, "insight-ai-edit-project", "Edit project files with AI…", 1);
	GtkWidget *generate = ai_menu_item(menu, "insight-ai-generate-project", "Generate new project files with AI…", 2);
	ai_menu_item(menu, "insight-ai-generate-editor", "Generate files outside the project with AI…", 5);
	ai_menu_item(menu, "insight-ai-create-project", "Create project with AI…", 3);
	ai_menu_item(menu, "insight-ai-fix-build", "Fix compiler errors with AI…", 4);
	GtkWidget *drafts = ai_menu_item(menu, "insight-ai-manage-drafts", "Manage AI project drafts…", 6);
	ai_menu_item(menu, "insight-ai-analyze-open", "Analyze open source relationships…", 7);
	GtkWidget *changes = ai_menu_item(menu, "insight-ai-changes-menu", "AI project changes…", 8);
	g_object_set_data(G_OBJECT(menu), "work-report",
		ai_menu_item(menu, "insight-ai-work-report-menu", "Project work report…", 9));
	g_object_set_data(G_OBJECT(menu), "format-project",
		ai_menu_item(menu, "insight-ai-format-project", "Format source with AI…", 10));
	g_object_set_data(G_OBJECT(menu), "comment-project",
		ai_menu_item(menu, "insight-ai-comment-project", "Add source comments with AI…", 11));
	g_object_set_data(G_OBJECT(menu), "ai-experiment",
		ai_menu_item(menu, "insight-ai-experiment-menu", "AI in an experiment…", 15));
	ai_menu_item(menu, "insight-ai-experiment-tutorial", "AI and experiments tutorial…", 16);
	ai_menu_item(menu, "insight-ai-automatic-tutorial", "Automatic AI tutorial…", 17);
	ai_menu_item(menu, "insight-ai-practice-menu", "Experiment practice labs", 19);
	ai_menu_item(menu, "insight-ai-e2e-open", "Open end-to-end report…", 18);
	g_object_set_data(G_OBJECT(menu), "experiments",
		ai_menu_item(menu, "insight-ai-experiments-menu", "Project experiments…", 13));
	g_object_set_data(G_OBJECT(menu), "pinned-searches",
		ai_menu_item(menu, "insight-ai-pinned-searches-menu", "Pinned AI searches…", 14));
	ai_menu_item(menu, "insight-ai-project-diagrams-help", "AI diagrams and reports tutorial…", 12);
	g_object_set_data(G_OBJECT(menu), "ai-changes", changes);
	g_object_set_data(G_OBJECT(menu), "manage-drafts", drafts);
	g_object_set_data(G_OBJECT(menu), "edit-project", edit);
	g_object_set_data(G_OBJECT(menu), "generate-project", generate);
	g_signal_connect(button, "clicked", G_CALLBACK(show_ai_menu), menu);
	toolbar_item_ref(button);
	gtk_toolbar_insert(GTK_TOOLBAR(main_widgets.toolbar), button, toolbar_get_insert_position());
	gtk_widget_show(GTK_WIDGET(button));

	GtkWidget *project_menu = ui_lookup_widget(main_widgets.window, "menu_project1_menu");
	if (GTK_IS_MENU_SHELL(project_menu))
	{
		ai_menu_item(project_menu, "insight-project-create-with-ai", "Create project with AI…", 3);
		ai_menu_item(project_menu, "insight-project-experiments-menu", "Project experiments…", 13);
	}
}
