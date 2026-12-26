/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises toolbar AI project workflows with real editor buffers and a local model fixture.
 * RU: Проверяет сценарии ИИ проекта на тулбаре с настоящими буферами и локальной моделью. */

#include "msgwindow.h"

/* EN: Activate the toolbar command name and capture the resulting window named assistant.
 * RU: Выполняет команду name из меню тулбара и находит окно assistant. */
static void project_menu_action(const gchar *name, const gchar *assistant)
{
	GtkWidget *button = named(window, "insight-ai-main-toolbar");
	g_assert_true(GTK_IS_TOOL_BUTTON(button));
	g_signal_emit_by_name(button, "clicked");
	GtkWidget *menu = g_object_get_data(G_OBJECT(button), "insight-ai-action-menu");
	g_assert_true(GTK_IS_MENU(menu));
	GtkWidget *item = named(menu, name);
	g_assert_true(GTK_IS_MENU_ITEM(item));
	g_assert_true(gtk_widget_get_sensitive(item));
	gtk_menu_popdown(GTK_MENU(menu));
	gtk_menu_item_activate(GTK_MENU_ITEM(item));
	review = top(assistant);
	g_assert_nonnull(review);
}

/* EN: Set the Ollama fixture model and optionally replace the console prompt with prompt.
 * RU: Устанавливает тестовую model Ollama и при наличии заменяет запрос консоли на prompt. */
static void project_send(const gchar *model, const gchar *prompt)
{
	gtk_combo_box_set_active(GTK_COMBO_BOX(named(review, "insight-ai-provider")), INSIGHT_AI_OLLAMA);
	entry("insight-ai-endpoint", endpoint);
	entry("insight-ai-model", model);
	if (prompt)
	{
		GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(review, "insight-ai-answer")));
		GtkTextIter start, end;
		gtk_text_buffer_get_iter_at_mark(buffer, &start, gtk_text_buffer_get_mark(buffer, "insight-ai-prompt-start"));
		gtk_text_buffer_get_end_iter(buffer, &end);
		gtk_text_buffer_delete(buffer, &start, &end);
		gtk_text_buffer_insert(buffer, &start, prompt, -1);
	}
	click("insight-ai-send");
}

/* EN: Approve the project preview. data is true for the new-project destination.
 * RU: Подтверждает проект в окне проверки. data истинно для нового проекта. */
static gboolean apply_project_review(gpointer data)
{
	GtkWidget *dialog = top("insight-ai-source-review");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	GtkComboBox *list = GTK_COMBO_BOX(named(dialog, "insight-ai-source-list"));
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(list), NULL), >=, 2);
	if (data)
	{
		gchar *parent = g_path_get_dirname(root);
		gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(named(dialog, "insight-ai-project-parent")), parent);
		gtk_entry_set_text(GTK_ENTRY(named(dialog, "insight-ai-project-name")), "Generated");
		gtk_combo_box_set_active(list, 1);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-ai-source-include")), FALSE);
		g_free(parent);
	}
	else
	{
		GtkWidget *previous = review;
		review = dialog;
		assert_text("insight-ai-source-original", "int value = 9;\n");
		assert_text("insight-ai-source-preview", "int value = 42;\n");
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-ai-save-edits")), TRUE);
		review = previous;
	}
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Attempt the stale plan and cancel when the preview reports its source mismatch. data is unused.
 * RU: Пытается применить устаревший пакет и отменяет его при сообщении о расхождении. data не используется. */
static gboolean reject_stale_plan(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-source-review");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	GtkLabel *status = GTK_LABEL(named(dialog, "insight-ai-source-status"));
	const gchar *message = gtk_label_get_text(status);
	if (!*message)
	{
		gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
		return G_SOURCE_CONTINUE;
	}
	g_assert_nonnull(strstr(message, "Source changed"));
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);
	return G_SOURCE_REMOVE;
}

/* EN: Drive toolbar diagnostics, automatic reads, file edits and scaffold creation. data is unused.
 * RU: Проверяет диагностику тулбара, автоматическое чтение, правки и создание проекта. data не используется. */
static gboolean project_ai_step(G_GNUC_UNUSED gpointer data)
{
	if (review && (g_object_get_data(G_OBJECT(review), "insight-ai-busy") ||
		g_object_get_data(G_OBJECT(review), "insight-editor-ai-busy")))
		return G_SOURCE_CONTINUE;
	GtkWidget *compare_cancel = review ? named(review, "insight-diff-cancel") : NULL;
	if (compare_cancel && gtk_widget_get_sensitive(compare_cancel))
		return G_SOURCE_CONTINUE;
	switch (phase)
	{
		case 0:
			source = document_get_current();
			if (!source || g_strcmp0(source->file_name, path))
				return G_SOURCE_CONTINUE;
			window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
			if (!after)
				after = g_get_monotonic_time() + G_TIME_SPAN_SECOND;
			if (g_get_monotonic_time() < after)
				return G_SOURCE_CONTINUE;
			sci_set_text(source->editor->sci, "int value = 9;\n");
			msgwin_compiler_add(COLOR_RED, "  File \"%s/helper.c\", line 1, in helper_function", root);
			msgwin_compiler_add(COLOR_RED, "%s/helper.c:1:2: error: helper_function regression", root);
			project_menu_action("insight-ai-fix-build", "insight-ai-window");
			g_assert_true(g_str_has_suffix(document_get_current()->file_name, "helper.c"));
			project_send("workspace", NULL);
			break;
		case 1:
		{
			gchar *body = text("insight-ai-answer");
			g_assert_nonnull(strstr(body, "Verified the captured compiler error and unsaved source."));
			g_free(body);
			gchar *new_file = g_build_filename(root, "src", "generated.c", NULL);
			g_assert_false(g_file_test(new_file, G_FILE_TEST_EXISTS));
			sci_set_text(source->editor->sci, "int value = 10;\n");
			g_timeout_add(50, reject_stale_plan, NULL);
			click("insight-ai-review-sources");
			assert_source("int value = 10;\n");
			g_assert_false(g_file_test(new_file, G_FILE_TEST_EXISTS));
			sci_set_text(source->editor->sci, "int value = 9;\n");
			g_timeout_add(50, apply_project_review, NULL);
			click("insight-ai-review-sources");
			g_assert_true(g_file_test(new_file, G_FILE_TEST_IS_REGULAR));
			assert_source("int value = 42;\n");
			gchar *disk = NULL;
			g_assert_true(g_file_get_contents(path, &disk, NULL, NULL));
			g_assert_cmpstr(disk, ==, "int value = 42;\n");
			g_free(disk);
			g_free(new_file);
			SEND(source->editor->sci, SCI_UNDO, 0, 0);
			assert_source("int value = 9;\n");
			document_set_text_changed(source, FALSE);
			gtk_widget_destroy(review);
			review = NULL;
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "project_close1")));
			project_menu_action("insight-ai-create-project", "insight-ai-window");
			project_send("scaffold", "Create a small C project.");
			break;
		}
		case 2:
		{
			g_timeout_add(50, apply_project_review, GINT_TO_POINTER(TRUE));
			click("insight-ai-review-sources");
			gchar *parent = g_path_get_dirname(root);
			gchar *project = g_build_filename(parent, "Generated", "Generated.geany", NULL);
			gchar *source_path = g_build_filename(parent, "Generated", "src", "main.c", NULL);
			gchar *skipped = g_build_filename(parent, "Generated", "README.md", NULL);
			g_assert_true(g_file_test(project, G_FILE_TEST_IS_REGULAR));
			g_assert_true(g_file_test(source_path, G_FILE_TEST_IS_REGULAR));
			g_assert_false(g_file_test(skipped, G_FILE_TEST_EXISTS));
			g_assert_cmpstr(document_get_current()->file_name, ==, source_path);
			g_free(skipped);
			g_free(source_path);
			g_free(project);
			g_free(parent);
			gtk_widget_destroy(review);
			review = NULL;
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "project_close1")));
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_new1")));
			source = document_get_current();
			assert_source("");
			project_menu_action("insight-ai-write-editor", "insight-editor-ai-window");
			break;
		}
		case 3:
		{
			gtk_combo_box_set_active(GTK_COMBO_BOX(named(review, "insight-editor-ai-provider")), 4);
			entry("insight-editor-ai-endpoint", endpoint);
			entry("insight-editor-ai-model", "empty-editor");
			set_text("insight-editor-ai-prompt", "Write a C declaration in this buffer.");
			click("insight-editor-ai-send");
			break;
		}
		case 4:
		{
			assert_text("insight-diff-result", "int draft = 1;\n");
			assert_source("");
			click("insight-diff-ai-apply");
			assert_source("int draft = 1;\n");
			document_set_text_changed(source, FALSE);
			gtk_widget_destroy(review);
			review = NULL;
			g_subprocess_force_exit(server);
			g_subprocess_wait(server, NULL, NULL);
			g_object_unref(server);
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
			return G_SOURCE_REMOVE;
		}
		default:
			g_assert_not_reached();
	}
	phase++;
	return G_SOURCE_CONTINUE;
}
