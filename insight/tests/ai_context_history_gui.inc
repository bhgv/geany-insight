/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises contextual AI lookup, keyboard input and immutable project change history.
 * RU: Проверяет вызов ИИ из исходника, ввод с клавиатуры и неизменяемую историю проекта. */
#include "editor.h"

/* EN: Invoke the editor context command at a position independent from the current caret.
 * RU: Вызывает команду меню редактора у position независимо от позиции курсора. */
static void ai_context_at(gint position)
{
	ScintillaObject *sci = source->editor->sci;
	GtkWidget *surface = GTK_WIDGET(sci);
	GtkWidget *menu = g_object_get_data(G_OBJECT(window), "insight-editor-menu");
	g_assert_true(GTK_IS_MENU(menu));
	GdkEventButton event = {0};
	event.type = GDK_BUTTON_PRESS;
	event.button = 3;
	event.window = gtk_widget_get_window(surface);
	event.x = SEND(sci, SCI_POINTXFROMPOSITION, 0, position) + 1;
	event.y = SEND(sci, SCI_POINTYFROMPOSITION, 0, position) + 2;
	gboolean handled = FALSE;
	g_signal_emit_by_name(surface, "button-press-event", &event, &handled);
	g_assert_true(handled);
	gtk_menu_popdown(GTK_MENU(menu));
	gtk_menu_item_activate(GTK_MENU_ITEM(named(menu, "insight-ai-open-source-popup")));
	review = top("insight-ai-window");
	g_assert_nonnull(review);
}

/* EN: Approve the project changes preview. data is unused.
 * RU: Подтверждает план правок проекта. data не используется. */
static gboolean apply_context_change(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-source-review");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-ai-open-new")), FALSE);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Verify the archived request, then open its comparison from the history browser. data is unused.
 * RU: Проверяет сохранённый запрос и открывает сравнение из истории. data не используется. */
static gboolean open_archived_change(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-change-history");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	GtkTextView *view = GTK_TEXT_VIEW(named(dialog, "insight-ai-change-request"));
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
	GtkTextIter begin, end;
	gtk_text_buffer_get_bounds(buffer, &begin, &end);
	gchar *request = gtk_text_buffer_get_text(buffer, &begin, &end, FALSE);
	g_assert_cmpstr(request, ==, "~~~\nvalue\n~~~\n\nChange the selected value.\nUse the helper if needed.");
	g_free(request);
	GtkComboBox *files = GTK_COMBO_BOX(named(dialog, "insight-ai-change-files"));
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_combo_box_get_model(files), NULL), ==, 3);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Return the allocated path of the fixture project's private Git history directory.
 * RU: Возвращает выделенный путь к закрытой истории Git тестового проекта. */
static gchar *fixture_history_directory(void)
{
	gchar *parent = g_path_get_dirname(root);
	gchar *project = g_build_filename(parent, "fixture.geany", NULL);
	gchar *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, project, -1);
	gchar *directory = g_strconcat(hash, ".pdb.history", NULL);
	gchar *history = g_build_filename(profile, "insight", "projects", directory, NULL);
	g_free(directory);
	g_free(hash);
	g_free(project);
	g_free(parent);
	return history;
}

/* EN: Read Git object from the fixture's private repository, returning NULL while it is unavailable.
 * RU: Читает object из закрытого репозитория теста либо возвращает NULL, пока его нет. */
static gchar *private_git_object(const gchar *object)
{
	gchar *history = fixture_history_directory();
	gchar *gitdir = g_build_filename(history, "versions", NULL);
	GSubprocess *git = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE,
		NULL, "git", "--git-dir", gitdir, "show", object, NULL);
	gchar *text = NULL;
	if (git && (!g_subprocess_communicate_utf8(git, NULL, NULL, &text, NULL, NULL) ||
		!g_subprocess_get_successful(git)))
		g_clear_pointer(&text, g_free);
	g_clear_object(&git);
	g_free(gitdir);
	g_free(history);
	return text;
}

/* EN: Close the fixture after clearing modified tabs and stopping its local model.
 * RU: Закрывает тест после сброса признака правок во вкладках и остановки локальной модели. */
static gboolean finish_context_history(void)
{
	document_set_text_changed(source, FALSE);
	gchar *helper = g_build_filename(root, "helper.c", NULL);
	document_set_text_changed(document_find_by_filename(helper), FALSE);
	g_free(helper);
	g_subprocess_force_exit(server);
	g_subprocess_wait(server, NULL, NULL);
	g_object_unref(server);
	gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
	return G_SOURCE_REMOVE;
}

/* EN: Run the context and history scenario in the native editor. data is unused.
 * RU: Проверяет контекст и историю в работающем редакторе. data не используется. */
static gboolean context_history_step(G_GNUC_UNUSED gpointer data)
{
	if (review && g_object_get_data(G_OBJECT(review), "insight-ai-busy"))
		return G_SOURCE_CONTINUE;
	switch (phase)
	{
		case 0:
		{
			source = document_get_current();
			if (!DOC_VALID(source) || g_strcmp0(source->file_name, path))
				return G_SOURCE_CONTINUE;
			window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
			if (!after)
				after = g_get_monotonic_time() + G_TIME_SPAN_SECOND;
			if (g_get_monotonic_time() < after)
				return G_SOURCE_CONTINUE;
			gchar *initial = private_git_object("refs/heads/project-state:files/source.c");
			if (!initial)
				return G_SOURCE_CONTINUE;
			g_assert_cmpstr(initial, ==, base);
			g_free(initial);
			sci_set_text(source->editor->sci, "int value = 9;\n");
			SEND(source->editor->sci, SCI_SETEMPTYSELECTION, 0, 0);
			ai_context_at(5);
			GtkTextView *view = GTK_TEXT_VIEW(named(review, "insight-ai-answer"));
			g_assert_true(gtk_text_view_get_cursor_visible(view));
			GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
			GtkTextIter start, end;
			gtk_text_buffer_get_iter_at_mark(buffer, &start, gtk_text_buffer_get_mark(buffer, "insight-ai-prompt-start"));
			gtk_text_buffer_get_end_iter(buffer, &end);
			gchar *draft = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
			g_assert_cmpstr(draft, ==, "~~~\nvalue\n~~~\n\n");
			g_free(draft);
			gtk_combo_box_set_active(GTK_COMBO_BOX(named(review, "insight-ai-provider")), 4);
			entry("insight-ai-endpoint", endpoint);
			entry("insight-ai-model", "context-history");
			gtk_text_buffer_insert_at_cursor(buffer, "Change the selected value.", -1);
			GdkEventKey event = {0};
			event.type = GDK_KEY_PRESS;
			event.keyval = GDK_KEY_Return;
			gboolean handled = FALSE;
			g_signal_emit_by_name(view, "key-press-event", &event, &handled);
			g_assert_true(handled);
			g_assert_null(g_object_get_data(G_OBJECT(review), "insight-ai-busy"));
			gtk_text_buffer_insert_at_cursor(buffer, "Use the helper if needed.", -1);
			event.state = GDK_CONTROL_MASK;
			handled = FALSE;
			g_signal_emit_by_name(view, "key-press-event", &event, &handled);
			g_assert_true(handled);
			g_assert_nonnull(g_object_get_data(G_OBJECT(review), "insight-ai-busy"));
			break;
		}
		case 1:
		{
			gchar *answer = text("insight-ai-answer");
			g_assert_nonnull(strstr(answer, "Read both files and their indexed relationships."));
			g_free(answer);
			g_timeout_add(50, apply_context_change, NULL);
			click("insight-ai-review-sources");
			assert_source("int value = 42;\n");
			sci_set_text(source->editor->sci, "int value = 99;\n");
			gtk_widget_destroy(review);
			review = NULL;
			GtkWidget *button = named(window, "insight-ai-main-toolbar");
			g_signal_emit_by_name(button, "clicked");
			GtkWidget *menu = g_object_get_data(G_OBJECT(button), "insight-ai-action-menu");
			gtk_menu_popdown(GTK_MENU(menu));
			g_timeout_add(50, open_archived_change, NULL);
			gtk_menu_item_activate(GTK_MENU_ITEM(named(menu, "insight-ai-changes-menu")));
			review = top("insight-ai-change-diff");
			g_assert_nonnull(review);
			break;
		}
		case 2:
		{
			if (gtk_widget_get_sensitive(named(review, "insight-diff-cancel")))
				return G_SOURCE_CONTINUE;
			assert_text("insight-diff-left", "int value = 9;\n");
			assert_text("insight-diff-right", "int value = 42;\n");
			g_assert_false(gtk_widget_get_visible(named(review, "insight-diff-result-panel")));
			g_assert_false(gtk_text_view_get_editable(GTK_TEXT_VIEW(named(review, "insight-diff-left"))));
			g_assert_false(gtk_text_view_get_editable(GTK_TEXT_VIEW(named(review, "insight-diff-right"))));
			assert_source("int value = 99;\n");
			gtk_widget_destroy(review);
			review = NULL;
			g_assert_true(document_open_file(path, FALSE, NULL, NULL) == source);
			SEND(source->editor->sci, SCI_SETSEL, 12, 14);
			ai_context_at(1);
			GtkTextView *view = GTK_TEXT_VIEW(named(review, "insight-ai-answer"));
			GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
			GtkTextIter start, end;
			gtk_text_buffer_get_iter_at_mark(buffer, &start, gtk_text_buffer_get_mark(buffer, "insight-ai-prompt-start"));
			gtk_text_buffer_get_end_iter(buffer, &end);
			gchar *draft = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
			g_assert_cmpstr(draft, ==, "~~~\n99\n~~~\n\n");
			g_free(draft);
			gtk_widget_destroy(review);
			review = NULL;
			gchar *git = g_find_program_in_path("git");
			if (!git)
				return finish_context_history();
			g_free(git);
			g_assert_true(document_save_file(source, FALSE));
			break;
		}
		case 3:
		{
			gchar *saved = private_git_object("refs/heads/project-state:files/source.c");
			gchar *added = private_git_object("refs/heads/project-state:files/src/added.c");
			gboolean ready = !g_strcmp0(saved, "int value = 99;\n") &&
				!g_strcmp0(added, "int added = 1;\n");
			g_free(saved);
			g_free(added);
			if (!ready)
				return G_SOURCE_CONTINUE;
			gchar *created = g_build_filename(root, "src", "added.c", NULL);
			g_assert_cmpint(g_remove(created), ==, 0);
			g_free(created);
			break;
		}
		case 4:
		{
			gchar *added = private_git_object("refs/heads/project-state:files/src/added.c");
			if (added)
			{
				g_free(added);
				return G_SOURCE_CONTINUE;
			}
			gchar *snapshot = private_git_object("refs/heads/ai-changes:after/2");
			g_assert_cmpstr(snapshot, ==, "int added = 1;\n");
			g_free(snapshot);
			gchar *saved = private_git_object("refs/heads/project-state:files/source.c");
			g_assert_cmpstr(saved, ==, "int value = 99;\n");
			g_free(saved);
			return finish_context_history();
		}

		default:
			g_assert_not_reached();
	}
	phase++;
	return G_SOURCE_CONTINUE;
}
