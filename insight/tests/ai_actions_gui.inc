/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verifies linked diagrams and project history reports through the real GTK editor.
 * RU: Проверяет переходы с диаграмм и отчёты по истории в редакторе GTK. */

static const gchar *flow_source =
	"int value = 2;\n"
	"int process(int enabled)\n"
	"{\n"
	"    if (enabled)\n"
	"        return value;\n"
	"    return 0;\n"
	"}\n";

/* EN: Drive typed assistant actions in the running fixture. data is unused.
 * RU: Проверяет типизированные действия ИИ в запущенном редакторе. data не используется. */
static gboolean ai_actions_step(G_GNUC_UNUSED gpointer data)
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
			gchar *initial = private_git_object("refs/heads/project-state:files/source.c");
			if (!initial)
				return G_SOURCE_CONTINUE;
			g_assert_cmpstr(initial, ==, base);
			g_free(initial);
			project_menu_action("insight-ai-format-project", "insight-ai-window");
			gchar *prompt = text("insight-ai-answer");
			g_assert_nonnull(strstr(prompt, "source.c"));
			g_free(prompt);
			project_send("project-diagram", "Open a linked diagram.");
			break;
		}
		case 1:
		{
			GtkWidget *diagram = top("insight-ai-source-graph");
			g_assert_nonnull(diagram);
			GtkTreeView *list = GTK_TREE_VIEW(named(diagram, "insight-ai-source-graph-list"));
			g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(list), NULL), ==, 2);
			GtkTreePath *helper_row = gtk_tree_path_new_from_indices(1, -1);
			gtk_tree_view_row_activated(list, helper_row, gtk_tree_view_get_column(list, 0));
			g_assert_true(g_str_has_suffix(document_get_current()->file_name, "helper.c"));
			gtk_tree_path_free(helper_row);
			sci_set_text(source->editor->sci, flow_source);
			g_assert_true(document_save_file(source, TRUE));
			GtkTreePath *changed_row = gtk_tree_path_new_from_indices(0, -1);
			gtk_tree_view_row_activated(list, changed_row, gtk_tree_view_get_column(list, 0));
			g_assert_true(g_str_has_suffix(document_get_current()->file_name, "helper.c"));
			gtk_tree_path_free(changed_row);
			gtk_widget_destroy(diagram);
			project_send("project-native-flow", "Draw control flow in process.");
			break;
		}
		case 2:
		{
			GtkWidget *route = named(window, "insight-route-status");
			g_assert_nonnull(route);
			g_assert_nonnull(strstr(gtk_label_get_text(GTK_LABEL(route)), "Flow snapshot"));
			g_assert_true(document_get_current() == source);
			g_assert_cmpint(sci_get_current_line(source->editor->sci), ==, 4);
			gchar *stored = private_git_object("refs/heads/project-state:files/source.c");
			if (g_strcmp0(stored, flow_source))
			{
				g_free(stored);
				return G_SOURCE_CONTINUE;
			}
			g_free(stored);
			gtk_widget_destroy(review);
			project_menu_action("insight-ai-comment-project", "insight-ai-window");
			project_send("project-format", "Add a comment to the process branch.");
			break;
		}
		case 3:
			assert_source(flow_source);
			g_timeout_add(50, apply_context_change, NULL);
			click("insight-ai-review-sources");
			break;
		case 4:
		{
			gchar *batch = private_git_object("refs/heads/ai-changes:record");
			if (!batch)
				return G_SOURCE_CONTINUE;
			g_free(batch);
			project_send("project-report", "Show today's work report with a chart.");
			break;
		}
		case 5:
		case 6:
		{
			GtkWidget *report = top("insight-ai-work-report");
			g_assert_nonnull(report);
			GtkWidget *status = named(report, "insight-ai-work-report-status");
			if (g_str_has_prefix(gtk_label_get_text(GTK_LABEL(status)), "Reading"))
				return G_SOURCE_CONTINUE;
			GtkTreeView *table = GTK_TREE_VIEW(named(report, "insight-ai-work-report-table"));
			GtkTreeModel *model = gtk_tree_view_get_model(table);
			g_assert_nonnull(named(report, "insight-ai-work-report-chart"));
			if (phase == 6)
			{
				g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 0);
				g_assert_true(g_str_has_prefix(gtk_label_get_text(GTK_LABEL(status)), "No local project activity"));
				gtk_widget_destroy(report);
				gtk_widget_destroy(review);
				return finish_context_history();
			}
			GtkTreeIter row;
			g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 1);
			g_assert_true(gtk_tree_model_get_iter_first(model, &row));
			guint modified, added, ai_batches;
			gtk_tree_model_get(model, &row, 1, &modified, 2, &added, 4, &ai_batches, -1);
			g_assert_cmpuint(modified, ==, 1);
			g_assert_cmpuint(added, >=, 1);
			g_assert_cmpuint(ai_batches, ==, 1);
			gtk_widget_destroy(report);
			project_send("project-empty-report", "Show work on 2001-01-01.");
			break;
		}
	}
	phase++;
	return G_SOURCE_CONTINUE;
}
