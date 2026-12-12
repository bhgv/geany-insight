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
			if (!check_analysis())
				return G_SOURCE_CONTINUE;
			const gchar *leaves[] = {"drafts/first.c", "drafts/second.c", "drafts/tool.lua"};
			for (guint n = 0; n < G_N_ELEMENTS(leaves); n++)
			{
				check_placement(root, leaves[n], FALSE, FALSE);
				gchar *filename = g_build_filename(root, leaves[n], NULL);
				GeanyDocument *draft = document_open_file(filename, FALSE, NULL, NULL);
				g_assert_true(DOC_VALID(draft) && draft->changed);
				g_assert_cmpstr(draft->file_type->name, ==, n == 2 ? "Lua" : "C");
				g_assert_true(document_save_file(draft, FALSE));
				check_placement(root, leaves[n], TRUE, TRUE);
				check_persisted(leaves[n], TRUE);
				g_free(filename);
			}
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
