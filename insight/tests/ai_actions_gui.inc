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

#ifdef HAVE_CLANG_CPP
static const gchar *class_path = "class_origin.cpp";
static const gchar *class_base_path = "class_base.hpp";
static const gchar *definition_path = "class_impl.cpp";
static const gchar *definition_text =
	"#include \"class_base.hpp\"\n"
	"int Core::counter = 7;\n"
	"int Core::reset(int value) { return value; }\n"
	"int Core::dispatch(int value) { return value; }\n";
static const gchar *other_definition_path = "class_other.cpp";
static const gchar *other_definition_text =
	"#include \"class_base.hpp\"\n"
	"int Core::reset(double value) const { return static_cast<int>(value); }\n";
static const gchar *class_origin_text = "#include \"class_engine.hpp\"\n";
static const gchar *class_base_text =
	"class Monitor;\n"
	"struct Core {\n"
	"    int reset() { return 1; }\n"
	"    int reset(int value);\n"
	"    int reset(double value) const;\n"
	"    virtual int dispatch(int value);\n"
	"    int timeout;\n"
	"    int retries;\n"
	"    static int counter;\n"
	"    friend class Monitor;\n"
	"};\n";
static const gchar *method_owner = "Core";
static const guint friend_count = 1;
#else
static const gchar *class_path = "class_origin.py";
static const gchar *class_base_path = "class_base.py";
static const gchar *class_origin_text =
	"from class_base import Core\n"
	"class Engine(Core):\n"
	"    pass\n";
static const gchar *class_base_text =
	"class Core:\n"
	"    def reset(self):\n"
	"        return 1\n";
static const gchar *method_owner = "class_base.Core";
static const guint friend_count = 0;
#endif

#include "ai_action_report_gui.inc"

/* EN: Write the class fixture into the temporary project root for the active parser backend.
 * RU: Записывает тестовые классы во временный root проекта для активного анализатора. */
static void ai_actions_prepare_sources(void)
{
	gchar *origin_path = g_build_filename(root, class_path, NULL);
	gchar *base_path = g_build_filename(root, class_base_path, NULL);
	g_assert_true(g_file_set_contents(origin_path, class_origin_text, -1, NULL));
	g_assert_true(g_file_set_contents(base_path, class_base_text, -1, NULL));
	g_free(origin_path);
	g_free(base_path);
	gchar *temporary = g_build_filename(root, report_temporary_name, NULL);
	g_assert_true(g_file_set_contents(temporary, "int transient_value;\n", -1, NULL));
	g_free(temporary);
	const gchar *names[] = {"merge-contents.c", "merge old.c", "merge-drop.c"};
	const gchar *contents[] = {merge_base, "int rename_me;\n", "int remove_me;\n"};
	for (guint n = 0; n < G_N_ELEMENTS(names); n++)
	{
		gchar *fixture = g_build_filename(root, names[n], NULL);
		g_assert_true(g_file_set_contents(fixture, contents[n], -1, NULL));
		g_free(fixture);
	}
#ifdef HAVE_CLANG_CPP
	gchar *implementation = g_build_filename(root, definition_path, NULL);
	gchar *unrelated = g_build_filename(root, "unrelated.cpp", NULL);
	g_assert_true(g_file_set_contents(implementation, definition_text, -1, NULL));
	g_assert_true(g_file_set_contents(unrelated,
		"struct Other { static int counter; };\nint Other::counter = 1;\n", -1, NULL));
	g_free(implementation);
	g_free(unrelated);
	gchar *other_definition = g_build_filename(root, other_definition_path, NULL);
	g_assert_true(g_file_set_contents(other_definition, other_definition_text, -1, NULL));
	g_free(other_definition);
	gchar *engine = g_build_filename(root, "class_engine.hpp", NULL);
	gchar *descendants = g_build_filename(root, "class_descendants.cpp", NULL);
	gchar *python_source = g_build_filename(root, "class_namesake.py", NULL);
	g_assert_true(g_file_set_contents(engine, "#include \"class_base.hpp\"\n"
		"struct Engine : Core { int dispatch(int value) override { return value + 1; } };\n", -1, NULL));
	g_assert_true(g_file_set_contents(descendants, "#include \"class_engine.hpp\"\n"
		"struct Follower : ::Engine {};\nstruct DeepFollower : Follower {};\n"
		"namespace unrelated { struct Engine {}; struct Impostor : Engine {}; }\n", -1, NULL));
	g_assert_true(g_file_set_contents(python_source, "class Engine: pass\nclass WrongLanguage(Engine): pass\n", -1, NULL));
	g_free(engine);
	g_free(descendants);
	g_free(python_source);
#endif
}

/* EN: Check the inspected class, member owner and exact source jump in inspector for this fixture.
 * RU: Проверяет класс, владельца метода и точный переход в исходник из inspector на тестовых файлах. */
static void assert_ai_class_result(GtkWidget *inspector)
{
	GtkEntry *query = GTK_ENTRY(named(inspector, "insight-class-inspector-query"));
	g_assert_cmpstr(gtk_entry_get_text(query), ==, "Engine");
	GtkTreeView *methods = GTK_TREE_VIEW(named(inspector, "insight-class-inspector-methods"));
	GtkNotebook *tabs = GTK_NOTEBOOK(named(inspector, "insight-class-inspector-tabs"));
#ifdef HAVE_CLANG_CPP
	GtkTreeView *fields = GTK_TREE_VIEW(named(inspector, "insight-class-inspector-data"));
	gint data_page = gtk_notebook_page_num(tabs, gtk_widget_get_parent(GTK_WIDGET(fields)));
	g_assert_cmpint(gtk_notebook_get_current_page(tabs), ==, data_page);
	GtkTreeModel *field_model = gtk_tree_view_get_model(fields);
	g_assert_cmpint(gtk_tree_model_iter_n_children(field_model, NULL), ==, 1);
	GtkTreeIter field;
	g_assert_true(gtk_tree_model_get_iter_first(field_model, &field));
	gchar *field_name, *field_owner, *lookup;
	gtk_tree_model_get(field_model, &field, 0, &field_name, 1, &field_owner, 3, &lookup, -1);
	g_assert_cmpstr(field_name, ==, "counter");
	g_assert_cmpstr(field_owner, ==, "Core");
	g_assert_cmpstr(lookup, ==, "Inherited lookup candidate");
	g_free(field_name);
	g_free(field_owner);
	g_free(lookup);
	GtkTreePath *field_target = gtk_tree_model_get_path(field_model, &field);
	gtk_tree_view_row_activated(fields, field_target, gtk_tree_view_get_column(fields, 0));
	gtk_tree_path_free(field_target);
	GeanyDocument *field_document = document_get_current();
	g_assert_true(g_str_has_suffix(field_document->file_name, definition_path));
	g_assert_cmpint(sci_get_current_line(field_document->editor->sci), ==, 1);
	gchar *field_selection = sci_get_selection_contents(field_document->editor->sci);
	g_assert_cmpstr(field_selection, ==, "counter");
	g_free(field_selection);
	gtk_entry_set_text(GTK_ENTRY(named(inspector, "insight-class-inspector-filter")), "");
#endif
	GtkTreeView *friends = GTK_TREE_VIEW(named(inspector, "insight-class-inspector-friends"));
	GtkTreeModel *friend_model = gtk_tree_view_get_model(friends);
	g_assert_cmpint(gtk_tree_model_iter_n_children(friend_model, NULL), ==, friend_count);
	gtk_notebook_set_current_page(tabs, gtk_notebook_page_num(tabs, gtk_widget_get_parent(GTK_WIDGET(methods))));
	GtkTreeModel *model = gtk_tree_view_get_model(methods);
	GtkTreeIter row;
	GString *candidates = g_string_new(NULL);
	gboolean found = gtk_tree_model_get_iter_first(model, &row);
	while (found)
	{
		gchar *name, *owner, *type;
		gtk_tree_model_get(model, &row, 0, &name, 1, &owner, 2, &type, -1);
		gboolean match = !g_strcmp0(name, "reset") && !g_strcmp0(owner, method_owner);
#ifdef HAVE_CLANG_CPP
		match = match && (!g_strcmp0(type, "int ()") || !g_strcmp0(type, "int (void)"));
#endif
		g_string_append_printf(candidates, "%s %s from %s; ", type, name, owner);
		g_free(type);
		g_free(name);
		g_free(owner);
		if (match)
			break;
		found = gtk_tree_model_iter_next(model, &row);
	}
	if (!found)
		g_error("Missing reset from %s. Candidates: %s. Inspector: %s", method_owner, candidates->str,
			gtk_label_get_text(GTK_LABEL(named(inspector, "insight-class-inspector-status"))));
	g_string_free(candidates, TRUE);
	GtkTreePath *target = gtk_tree_model_get_path(model, &row);
	gtk_tree_view_set_cursor(methods, target, NULL, FALSE);
	gtk_tree_path_free(target);
	GtkWidget *open = named(inspector, "insight-class-inspector-open");
	g_assert_true(gtk_widget_get_sensitive(open));
	gtk_button_clicked(GTK_BUTTON(open));
	GeanyDocument *destination = document_get_current();
	g_assert_true(g_str_has_suffix(destination->file_name, class_base_path));
	gchar *selected = sci_get_selection_contents(destination->editor->sci);
	g_assert_cmpstr(selected, ==, "reset");
	g_free(selected);
#ifdef HAVE_CLANG_CPP
	sci_set_text(field_document->editor->sci, "// Replaced definition in an unsaved buffer.\n");
	gtk_notebook_set_current_page(tabs, data_page);
	gtk_entry_set_text(GTK_ENTRY(named(inspector, "insight-class-inspector-filter")), "counter");
	g_assert_true(gtk_tree_model_get_iter_first(field_model, &field));
	GtkTreePath *stale_target = gtk_tree_model_get_path(field_model, &field);
	gtk_tree_view_row_activated(fields, stale_target, gtk_tree_view_get_column(fields, 0));
	gtk_tree_path_free(stale_target);
	g_assert_true(document_get_current() == destination);
	const gchar *status = gtk_label_get_text(GTK_LABEL(named(inspector, "insight-class-inspector-status")));
	g_assert_true(g_str_has_prefix(status, "Class inspection sources changed."));
	sci_set_text(field_document->editor->sci, definition_text);
	document_set_text_changed(field_document, FALSE);
#endif
}

#ifdef HAVE_CLANG_CPP
/* EN: Confirm inspector preserves the declaration when live project sources contain competing definitions.
 * RU: Проверяет сохранение перехода к объявлению в inspector при конкурирующих определениях в проекте. */
static void assert_ai_duplicate_definition(GtkWidget *inspector)
{
	GtkTreeView *fields = GTK_TREE_VIEW(named(inspector, "insight-class-inspector-data"));
	GtkTreeModel *model = gtk_tree_view_get_model(fields);
	GtkTreeIter row;
	g_assert_true(gtk_tree_model_get_iter_first(model, &row));
	GtkTreePath *target = gtk_tree_model_get_path(model, &row);
	gtk_tree_view_set_cursor(fields, target, NULL, FALSE);
	const gchar *label = gtk_label_get_text(GTK_LABEL(named(inspector, "insight-class-inspector-preview-location")));
	g_assert_nonnull(strstr(label, "Multiple project definitions"));
	gtk_tree_view_row_activated(fields, target, gtk_tree_view_get_column(fields, 0));
	gtk_tree_path_free(target);
	g_assert_true(g_str_has_suffix(document_get_current()->file_name, class_base_path));
}

/* EN: Activate item named name with type in tree and check its destination path, line and token.
 * RU: Открывает строку name с типом type в tree и проверяет path, line и token перехода. */
static void expect_method_source(GtkTreeView *tree, const gchar *name, const gchar *type,
	const gchar *path, gint line, const gchar *token)
{
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter row;
	for (gboolean has_row = gtk_tree_model_get_iter_first(model, &row); has_row;
		has_row = gtk_tree_model_iter_next(model, &row))
	{
		gchar *symbol, *signature;
		gtk_tree_model_get(model, &row, 0, &symbol, 2, &signature, -1);
		gboolean match = !g_strcmp0(symbol, name) && !g_strcmp0(signature, type);
		g_free(symbol);
		g_free(signature);
		if (!match)
			continue;

		GtkTreePath *target = gtk_tree_model_get_path(model, &row);
		gtk_tree_view_row_activated(tree, target, gtk_tree_view_get_column(tree, 0));
		gtk_tree_path_free(target);
		GeanyDocument *destination = document_get_current();
		g_assert_true(g_str_has_suffix(destination->file_name, path));
		g_assert_cmpint(sci_get_current_line(destination->editor->sci), ==, line);
		gchar *selection = sci_get_selection_contents(destination->editor->sci);
		g_assert_cmpstr(selection, ==, token);
		g_free(selection);
		return;
	}
	g_error("Missing class member %s with type %s", name, type);
}

/* EN: Verify inspector opens the requested method list and navigates to distinct overload and override sources.
 * RU: Проверяет вкладку методов inspector и переходы к разным исходникам перегрузок и переопределений. */
static void assert_ai_method_definitions(GtkWidget *inspector)
{
	GtkTreeView *methods = GTK_TREE_VIEW(named(inspector, "insight-class-inspector-methods"));
	GtkNotebook *tabs = GTK_NOTEBOOK(named(inspector, "insight-class-inspector-tabs"));
	gint methods_page = gtk_notebook_page_num(tabs, gtk_widget_get_parent(GTK_WIDGET(methods)));
	g_assert_cmpint(gtk_notebook_get_current_page(tabs), ==, methods_page);
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(methods), NULL), ==, 3);
	expect_method_source(methods, "reset", "int (int)", definition_path, 2, "reset");
	expect_method_source(methods, "reset", "int (double) const", other_definition_path, 1, "reset");

	gtk_entry_set_text(GTK_ENTRY(named(inspector, "insight-class-inspector-filter")), "");
	GtkTreeView *chains = GTK_TREE_VIEW(named(inspector, "insight-class-inspector-chains"));
	gtk_notebook_set_current_page(tabs, gtk_notebook_page_num(tabs, gtk_widget_get_parent(GTK_WIDGET(chains))));
	expect_method_source(chains, "Core::dispatch", "int (int)", definition_path, 3, "dispatch");
}


/* EN: Return the child under parent named symbol in tree, or NULL while that branch loads.
 * RU: Возвращает дочернюю строку symbol под parent в tree либо NULL до загрузки ветки. */
static GtkTreePath *descendant_path(GtkTreeView *tree, GtkTreeIter *parent, const gchar *symbol)
{
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	GtkTreeIter row;
	for (gboolean have_row = gtk_tree_model_iter_children(model, &row, parent); have_row;
		have_row = gtk_tree_model_iter_next(model, &row))
	{
		gchar *name;
		gtk_tree_model_get(model, &row, 7, &name, -1);
		gboolean found = !g_strcmp0(name, symbol);
		g_free(name);
		if (found)
			return gtk_tree_model_get_path(model, &row);
	}
	return NULL;
}

#endif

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
			g_assert_nonnull(named(diagram, "insight-ai-source-graph-evidence"));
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
			if (!remove_report_fixture())
				return G_SOURCE_CONTINUE;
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
				GtkTreeView *file_list = GTK_TREE_VIEW(named(report, "insight-ai-work-report-files"));
				g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(file_list), NULL), ==, 0);
				g_assert_true(g_str_has_prefix(gtk_label_get_text(GTK_LABEL(status)), "No local project activity"));
				gtk_widget_destroy(report);
				project_send("project-class", "Inspect Engine and show where the static counter or reset is defined.");
				break;
			}
			GtkTreeIter row;
			g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 1);
			g_assert_true(gtk_tree_model_get_iter_first(model, &row));
			guint modified, added, ai_batches;
			gtk_tree_model_get(model, &row, 1, &modified, 2, &added, 4, &ai_batches, -1);
			g_assert_cmpuint(modified, ==, 1);
			g_assert_cmpuint(added, >=, 1);
			g_assert_cmpuint(ai_batches, ==, 1);
			if (!assert_report_history(report, table))
				return G_SOURCE_CONTINUE;
			gtk_widget_destroy(report);
			project_send("project-empty-report", "Show work on 2001-01-01.");
			break;
		}
		case 7:
		{
			GtkWidget *inspector = top("insight-class-inspector-window");
			g_assert_nonnull(inspector);
			if (g_object_get_data(G_OBJECT(inspector), "insight-class-inspector-busy"))
				return G_SOURCE_CONTINUE;
			assert_ai_class_result(inspector);
			gtk_widget_destroy(inspector);
#ifdef HAVE_CLANG_CPP
			gchar *duplicate = g_build_filename(root, "class_duplicate.cpp", NULL);
			g_assert_true(g_file_set_contents(duplicate, "#include \"class_base.hpp\"\nint Core::counter = 9;\n", -1, NULL));
			g_free(duplicate);
			break;
#else
			gtk_widget_destroy(review);
			return finish_context_history();
#endif
		}
#ifdef HAVE_CLANG_CPP
		case 8:
		{
			gchar *added = private_git_object("refs/heads/project-state:files/class_duplicate.cpp");
			if (!added)
				return G_SOURCE_CONTINUE;
			g_free(added);
			project_send("project-class", "Inspect competing definitions of Engine's inherited static counter.");
			break;
		}
		case 9:
		{
			GtkWidget *inspector = top("insight-class-inspector-window");
			g_assert_nonnull(inspector);
			if (g_object_get_data(G_OBJECT(inspector), "insight-class-inspector-busy"))
				return G_SOURCE_CONTINUE;
			assert_ai_duplicate_definition(inspector);
			gtk_widget_destroy(inspector);
			project_send("project-method", "Show the definitions of Engine's inherited reset overloads.");
			break;
		}
		case 10:
		{
			GtkWidget *inspector = top("insight-class-inspector-window");
			g_assert_nonnull(inspector);
			if (g_object_get_data(G_OBJECT(inspector), "insight-class-inspector-busy"))
				return G_SOURCE_CONTINUE;
			assert_ai_method_definitions(inspector);
			gchar *unrelated = g_build_filename(root, "class_namesake.py", NULL);
			g_assert_nonnull(document_open_file(unrelated, FALSE, NULL, NULL));
			g_free(unrelated);
			GtkWidget *button = named(inspector, "insight-class-inspector-descendants");
			g_assert_true(gtk_widget_get_sensitive(button));
			gtk_button_clicked(GTK_BUTTON(button));
			g_assert_null(top("insight-class-inspector-window"));
			g_assert_true(g_str_has_suffix(document_get_current()->file_name, "class_namesake.py"));
			g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(named(window, "insight-relation-query"))), ==, "::Engine");
			g_assert_true(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(named(window, "insight-relation-graph-toggle"))));
			g_assert_true(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(named(window, "insight-relation-tree-toggle"))));
			after = g_get_monotonic_time() + 6 * G_TIME_SPAN_SECOND;
			break;
		}
		case 11:
		case 12:
		{
			GtkTreeView *tree = GTK_TREE_VIEW(named(window, "insight-relations-tree"));
			GtkTreeModel *model = gtk_tree_view_get_model(tree);
			GtkTreeIter parent, child;
			if (!gtk_tree_model_get_iter_first(model, &parent))
				return G_SOURCE_CONTINUE;
			GtkTreePath *direct = descendant_path(tree, &parent, "Follower");
			if (!direct)
			{
				if (g_get_monotonic_time() >= after)
					g_error("Descendants did not appear: %s / %s",
						gtk_label_get_text(GTK_LABEL(named(window, "insight-relation-status"))),
						gtk_label_get_text(GTK_LABEL(named(window, "insight-relation-tree-status"))));
				return G_SOURCE_CONTINUE;
			}
			g_assert_cmpint(gtk_tree_model_iter_n_children(model, &parent), ==, 1);
			gtk_tree_model_get_iter(model, &child, direct);
			if (phase == 11)
			{
				gtk_tree_view_expand_row(tree, direct, FALSE);
				gtk_tree_path_free(direct);
				break;
			}
			gtk_tree_path_free(direct);
			GtkTreePath *indirect = descendant_path(tree, &child, "DeepFollower");
			if (!indirect)
			{
				if (g_get_monotonic_time() >= after)
					g_error("Indirect descendant did not appear.");
				return G_SOURCE_CONTINUE;
			}
			gtk_tree_view_row_activated(tree, indirect, gtk_tree_view_get_column(tree, 0));
			gtk_tree_path_free(indirect);
			g_assert_true(g_str_has_suffix(document_get_current()->file_name, "class_descendants.cpp"));
			g_assert_cmpint(sci_get_current_line(document_get_current()->editor->sci), ==, 2);
			gtk_widget_destroy(review);
			return finish_context_history();
		}
#endif
	}
	phase++;
	return G_SOURCE_CONTINUE;
}
