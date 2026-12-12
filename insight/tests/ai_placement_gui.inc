/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises AI file placement and native analysis with and without a project.
 * RU: Проверяет размещение файлов ИИ и нативный разбор в проекте и вне него. */
#include "filetypes.h"

typedef struct
{
	gboolean save, open, analyze;
	const gchar *folder;
} PlacementFixture;

/* EN: Set the destination options from data and accept the native preview.
 * RU: Задаёт параметры из data и подтверждает штатный просмотр. */
static gboolean place_review(gpointer data)
{
	const PlacementFixture *fixture = data;
	GtkWidget *dialog = top("insight-ai-source-review");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	if (fixture->folder)
		gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(named(dialog, "insight-ai-project-parent")),
			fixture->folder);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-ai-save-new")), fixture->save);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-ai-open-new")), fixture->open);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(dialog, "insight-ai-analyze-sources")), fixture->analyze);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Return whether the analysis is ready, verify the expected source link and close the result.
 * RU: Проверяет готовность разбора и ожидаемую связь между исходниками, затем закрывает результат. */
static gboolean check_analysis(void)
{
	GtkWidget *dialog = top("insight-ai-source-relations");
	if (!dialog || !g_object_get_data(G_OBJECT(dialog), "insight-ai-analysis-ready"))
		return FALSE;
	GtkWidget *previous = review;
	review = dialog;
	gchar *output = text("insight-ai-source-relations-text");
	g_assert_nonnull(strstr(output, "second.c:1 →"));
	g_assert_nonnull(strstr(output, "first.c:1  ai_target"));
	g_free(output);
	review = previous;
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
	return TRUE;
}

/* EN: Verify that the persistent fixture project file contains leaf when expected.
 * RU: Проверяет, присутствует ли leaf в постоянном файле проекта согласно expected. */
static void check_persisted(const gchar *leaf, gboolean expected)
{
	gchar *parent = g_path_get_dirname(root);
	gchar *project = g_build_filename(parent, "fixture.geany", NULL);
	gchar *config = NULL;
	g_assert_true(g_file_get_contents(project, &config, NULL, NULL));
	g_assert_cmpint(strstr(config, leaf) != NULL, ==, expected);
	g_free(config);
	g_free(project);
	g_free(parent);
}

/* EN: Check whether leaf inside base exists on disk and whether an editor document was opened.
 * Return the looked-up document if present.
 * RU: Проверяет файл leaf в base на диске и наличие вкладки. Возвращает найденный документ. */
static GeanyDocument *check_placement(const gchar *base, const gchar *leaf, gboolean disk, gboolean opened)
{
	gchar *filename = g_build_filename(base, leaf, NULL);
	g_assert_cmpint(g_file_test(filename, G_FILE_TEST_IS_REGULAR), ==, disk);
	GeanyDocument *doc = document_find_by_filename(filename);
	g_assert_cmpint(DOC_VALID(doc), ==, opened);
	g_free(filename);
	return doc;
}

/* EN: Approve the fixture's closed-draft removal dialog. data is unused.
 * RU: Подтверждает удаление тестового закрытого черновика. data не используется. */
static gboolean discard_fixture(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-discard-drafts-confirm");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Select two C drafts or a disposable fixture in tree according to temporary.
 * RU: Выбирает в tree два черновика C либо временный черновик согласно temporary. */
static void select_manager_rows(GtkTreeView *tree, gboolean temporary)
{
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeSelection *selection = gtk_tree_view_get_selection(tree);
	gtk_tree_selection_unselect_all(selection);
	GtkTreeIter iter;
	for (gboolean row = gtk_tree_model_get_iter_first(model, &iter); row;
		row = gtk_tree_model_iter_next(model, &iter))
	{
		gchar *name = NULL;
		gtk_tree_model_get(model, &iter, 0, &name, -1);
		if (temporary ? g_str_has_suffix(name, "temporary.c") :
			g_str_has_suffix(name, "first.c") || g_str_has_suffix(name, "second.c"))
			gtk_tree_selection_select_iter(selection, &iter);
		g_free(name);
	}
}

/* EN: Drive rollback, successful closed saving, and discard in the draft manager. data is unused.
 * RU: Проверяет откат, сохранение закрытых файлов и удаление в управлении черновиками. data не используется. */
static gboolean manage_fixture(G_GNUC_UNUSED gpointer data)
{
	static guint stage;
	GtkWidget *dialog = top("insight-ai-draft-manager");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	GtkTreeView *tree = GTK_TREE_VIEW(named(dialog, "insight-ai-draft-list"));
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	const gchar *collision = "drafts/second.c";
	gchar *filename = g_build_filename(root, collision, NULL);
	gchar *dir = g_path_get_dirname(filename);
	if (stage == 0)
	{
		g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 4);
		g_assert_cmpint(g_mkdir_with_parents(dir, 0700), ==, 0);
		g_assert_true(g_file_set_contents(filename, "external", -1, NULL));
		select_manager_rows(tree, FALSE);
		gtk_button_clicked(GTK_BUTTON(named(dialog, "insight-ai-draft-save")));
	}
	else if (stage == 1)
	{
		check_placement(root, "drafts/first.c", FALSE, FALSE);
		check_persisted("drafts/first.c", FALSE);
		gchar *contents = NULL;
		g_assert_true(g_file_get_contents(filename, &contents, NULL, NULL));
		g_assert_cmpstr(contents, ==, "external");
		g_free(contents);
		g_assert_cmpint(g_remove(filename), ==, 0);
		select_manager_rows(tree, FALSE);
		gtk_button_clicked(GTK_BUTTON(named(dialog, "insight-ai-draft-save")));
	}
	else if (stage == 2)
	{
		g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 2);
		check_placement(root, "drafts/first.c", TRUE, FALSE);
		check_placement(root, "drafts/second.c", TRUE, FALSE);
		check_persisted("drafts/first.c", TRUE);
		select_manager_rows(tree, TRUE);
		g_timeout_add(20, discard_fixture, NULL);
		gtk_button_clicked(GTK_BUTTON(named(dialog, "insight-ai-draft-discard")));
	}
	else
	{
		g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 1);
		check_placement(root, "drafts/temporary.c", FALSE, FALSE);
		gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
	}
	g_free(filename);
	g_free(dir);
	return stage++ < 3 ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

/* EN: Activate needle in the report using the keyboard or a simulated click.
 * RU: Активирует needle в отчёте с клавиатуры или имитацией щелчка. */
static void activate_source_link(GtkWidget *dialog, const gchar *needle, gboolean mouse)
{
	GtkTextView *view = GTK_TEXT_VIEW(named(dialog, "insight-ai-source-relations-text"));
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
	GtkTextIter search, begin, end;
	gtk_text_buffer_get_start_iter(buffer, &search);
	g_assert_true(gtk_text_iter_forward_search(&search, needle, GTK_TEXT_SEARCH_TEXT_ONLY,
		&begin, &end, NULL));
	gboolean handled = FALSE;
	gtk_text_buffer_place_cursor(buffer, &begin);
	if (mouse)
	{
		GdkRectangle rect;
		gint x, y;
		gtk_text_view_get_iter_location(view, &begin, &rect);
		gtk_text_view_buffer_to_window_coords(view, GTK_TEXT_WINDOW_TEXT, rect.x + 1,
			rect.y + rect.height / 2, &x, &y);
		GdkEventButton click = {0};
		click.type = GDK_BUTTON_RELEASE;
		click.window = gtk_text_view_get_window(view, GTK_TEXT_WINDOW_TEXT);
		click.button = 1;
		click.x = x;
		click.y = y;
		g_signal_emit_by_name(view, "button-release-event", &click, &handled);
	}
	else
	{
		GdkEventKey enter = {0};
		enter.type = GDK_KEY_PRESS;
		enter.keyval = GDK_KEY_Return;
		g_signal_emit_by_name(view, "key-press-event", &enter, &handled);
	}
	g_assert_true(handled);
}

/* EN: Jump from analysis to both closed project drafts and verify that no file is written.
 * RU: Переходит из отчёта к обоим закрытым черновикам и проверяет отсутствие записи на диск. */
static gboolean check_draft_links(void)
{
	GtkWidget *dialog = top("insight-ai-source-relations");
	if (!dialog || !g_object_get_data(G_OBJECT(dialog), "insight-ai-analysis-ready"))
		return FALSE;
	const gchar *leaves[] = {"drafts/second.c", "drafts/first.c"};
	for (guint n = 0; n < G_N_ELEMENTS(leaves); n++)
	{
		check_placement(root, leaves[n], FALSE, FALSE);
		gchar *needle = g_strconcat(leaves[n], ":1", NULL);
		activate_source_link(dialog, needle, n == 0);
		g_free(needle);
		GeanyDocument *doc = check_placement(root, leaves[n], FALSE, TRUE);
		g_assert_true(document_get_current() == doc);
		if (n == 0)
			g_assert_cmpint(sci_get_current_position(doc->editor->sci), ==, 28);
		document_set_text_changed(doc, FALSE);
		g_assert_true(document_close(doc));
	}
	return TRUE;
}

/* EN: Drive each placement mode in the actual GTK editor. data is unused.
 * RU: Проверяет режимы размещения в работающем GTK-редакторе. data не используется. */
static gboolean placement_ai_step(G_GNUC_UNUSED gpointer data)
{
	if (review && g_object_get_data(G_OBJECT(review), "insight-ai-busy"))
		return G_SOURCE_CONTINUE;
	static gchar *outside;
	switch (phase)
	{
		case 0:
			source = document_get_current();
			if (!DOC_VALID(source) || g_strcmp0(source->file_name, path))
				return G_SOURCE_CONTINUE;
			window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
			if (!after)
				after = g_get_monotonic_time() + G_TIME_SPAN_SECOND;
			if (g_get_monotonic_time() < after)
				return G_SOURCE_CONTINUE;
			project_menu_action("insight-ai-generate-project", "insight-ai-window");
			project_send("placement-draft", "Generate two linked C files and one Lua file.");
			break;
		case 1:
		{
			PlacementFixture fixture = {.analyze = TRUE};
			g_timeout_add(50, place_review, &fixture);
			click("insight-ai-review-sources");
			check_placement(root, "drafts/first.c", FALSE, FALSE);
			check_persisted("drafts/first.c", FALSE);
			break;
		}
		case 2:
		{
			if (!check_draft_links() || !check_analysis())
				return G_SOURCE_CONTINUE;
			GtkWidget *button = named(window, "insight-ai-main-toolbar");
			g_signal_emit_by_name(button, "clicked");
			GtkWidget *menu = g_object_get_data(G_OBJECT(button), "insight-ai-action-menu");
			gtk_menu_popdown(GTK_MENU(menu));
			g_timeout_add(50, manage_fixture, NULL);
			gtk_menu_item_activate(GTK_MENU_ITEM(named(menu, "insight-ai-manage-drafts")));
			const gchar *leaf = "drafts/tool.lua";
			check_placement(root, leaf, FALSE, FALSE);
			gchar *filename = g_build_filename(root, leaf, NULL);
			GeanyDocument *draft = document_open_file(filename, FALSE, NULL, NULL);
			g_assert_true(DOC_VALID(draft) && draft->changed);
			g_assert_cmpstr(draft->file_type->name, ==, "Lua");
			g_assert_true(document_save_file(draft, FALSE));
			check_placement(root, leaf, TRUE, TRUE);
			check_persisted(leaf, TRUE);
			g_free(filename);
			project_send("placement-saved", "Generate two linked C files and one Lua file.");
			break;
		}
		case 3:
		{
			PlacementFixture fixture = {.save = TRUE};
			g_timeout_add(50, place_review, &fixture);
			click("insight-ai-review-sources");
			check_placement(root, "saved/first.c", TRUE, FALSE);
			check_placement(root, "saved/tool.lua", TRUE, FALSE);
			check_persisted("saved/first.c", TRUE);
			gtk_widget_destroy(review);
			review = NULL;
			outside = g_path_get_dirname(root);
			project_menu_action("insight-ai-generate-editor", "insight-ai-window");
			project_send("placement-editor", "Generate two linked C files and one Lua file.");
			break;
		}
		case 4:
		{
			PlacementFixture fixture = {.open = TRUE, .analyze = TRUE, .folder = outside};
			g_timeout_add(50, place_review, &fixture);
			click("insight-ai-review-sources");
			check_placement(outside, "editor/first.c", FALSE, TRUE);
			GeanyDocument *lua = check_placement(outside, "editor/tool.lua", FALSE, TRUE);
			g_assert_cmpstr(lua->file_type->name, ==, "Lua");
			check_persisted("editor/first.c", FALSE);
			break;
		}
		case 5:
		{
			if (!check_analysis())
				return G_SOURCE_CONTINUE;
			gtk_widget_destroy(review);
			review = NULL;
			project_menu_action("insight-ai-analyze-open", "insight-ai-source-relations");
			break;
		}
		case 6:
		{
			if (!g_object_get_data(G_OBJECT(review), "insight-ai-analysis-ready"))
				return G_SOURCE_CONTINUE;
			gchar *result = text("insight-ai-source-relations-text");
			g_assert_nonnull(strstr(result, "first.c:1  ai_target"));
			g_free(result);
			GeanyDocument *definition = check_placement(outside, "editor/first.c", FALSE, TRUE);
			sci_set_text(definition->editor->sci, "// moved\nint ai_target(void) { return 7; }\n");
			activate_source_link(review, "editor/first.c:1", FALSE);
			g_assert_true(document_get_current() == definition);
			g_assert_cmpint(sci_get_current_line(definition->editor->sci), ==, 1);
			sci_set_text(definition->editor->sci, "// moved\nint ai_target(void) { return 8; }\n");
			activate_source_link(review, "editor/first.c:1", FALSE);
			GtkLabel *navigation = GTK_LABEL(named(review, "insight-ai-relation-navigation-status"));
			g_assert_nonnull(strstr(gtk_label_get_text(navigation), "source line changed"));
			sci_set_text(definition->editor->sci, "int ai_target(void) { return 7; }\n");
			GeanyDocument *caller = check_placement(outside, "editor/second.c", FALSE, TRUE);
			sci_set_text(caller->editor->sci, "int ai_entry(void) { return 5; }\n");
			gtk_dialog_response(GTK_DIALOG(review), GTK_RESPONSE_APPLY);
			break;
		}
		case 7:
		{
			if (!g_object_get_data(G_OBJECT(review), "insight-ai-analysis-ready"))
				return G_SOURCE_CONTINUE;
			gchar *result = text("insight-ai-source-relations-text");
			g_assert_nonnull(strstr(result, "No unique cross-file call candidates found."));
			g_assert_null(strstr(result, "first.c:1  ai_target"));
			g_free(result);
			GeanyDocument *draft = check_placement(outside, "editor/first.c", FALSE, TRUE);
			g_assert_true(document_save_file(draft, FALSE));
			check_placement(outside, "editor/first.c", TRUE, TRUE);
			check_persisted("editor/first.c", FALSE);
			document_set_text_changed(check_placement(outside, "editor/second.c", FALSE, TRUE), FALSE);
			document_set_text_changed(check_placement(outside, "editor/tool.lua", FALSE, TRUE), FALSE);
			g_clear_pointer(&outside, g_free);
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
