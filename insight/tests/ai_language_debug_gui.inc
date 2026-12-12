/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Drive real TypeScript debugging through automatic trials and the semi-automatic review workflow.
 * RU: Проверяет реальную отладку TypeScript в автоматических попытках и полуавтоматическом просмотре. */

static const gchar language_source[] = "function compute() {\n"
	"    const score: number = 1;\n"
	"    if (score !== 2) throw new Error('fixture before repair');\n"
	"    console.log(score);\n"
	"}\ncompute();\n";

static const gchar swift_language_source[] = "func compute(seed: Int = 1) -> Int {\n"
	"    let score = seed\n"
	"    precondition(score == 2, \"fixture before repair\")\n"
	"    return score\n"
	"}\n";
static const gchar swift_relative[] = "Sources/Demo/Score.swift";
static gboolean swift_fixture, browser_fixture;

/* EN: Select the tested repair in the trade-off table and enable its pinned checks. data is unused.
 * RU: Выбирает проверенную ветку в таблице и закрепляет её проверки. data не используется. */
static gboolean fixture_pin_checks(G_GNUC_UNUSED gpointer data)
{
	static gboolean pinned;
	GtkWidget *pin = top("insight-ai-pinned-result");
	if (pin)
	{
		pinned = TRUE;
		gtk_dialog_response(GTK_DIALOG(pin), GTK_RESPONSE_ACCEPT);
		return G_SOURCE_CONTINUE;
	}
	GtkWidget *dialog = top("insight-ai-assurance");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	GtkWidget *table = named(dialog, "insight-ai-assurance-table");
	g_assert_cmpint(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(GTK_TREE_VIEW(table)), NULL), ==, 2);
	gtk_dialog_response(GTK_DIALOG(dialog), pinned ? GTK_RESPONSE_CLOSE : 1);
	return pinned ? G_SOURCE_REMOVE : G_SOURCE_CONTINUE;
}

/* EN: Return the saved project path for the TypeScript or SwiftPM fixture.
 * RU: Возвращает путь сохранённого файла теста TypeScript или SwiftPM. */
static const gchar *language_source_path(void)
{
	return swift_fixture ? swift_relative : "source.ts";
}

/* EN: Return whether the test environment supplies a Node runtime supporting direct TypeScript.
 * RU: Проверяет наличие Node с непосредственным запуском TypeScript в тестовой среде. */
static gboolean available_node(void)
{
	gchar *output = NULL;
	gboolean available = FALSE;
	if (g_spawn_command_line_sync("node --version", &output, NULL, NULL, NULL) && output && output[0] == 'v')
	{
		gchar *end;
		guint64 major = g_ascii_strtoull(output + 1, &end, 10);
		guint64 minor = *end == '.' ? g_ascii_strtoull(end + 1, NULL, 10) : 0;
		available = major > 22 || (major == 22 && minor >= 6);
	}
	g_free(output);
	return available;
}

/* EN: Save the original source and fixture inputs for use_swift or use_browser.
 * RU: Сохраняет исходники и файлы теста для use_swift или use_browser. */
static void language_prepare(gboolean use_swift, gboolean use_browser)
{
	swift_fixture = use_swift;
	browser_fixture = use_browser;
	g_free(path);
	path = g_build_filename(root, language_source_path(), NULL);
	if (use_swift)
	{
		gchar *folder = g_path_get_dirname(path);
		g_assert_cmpint(g_mkdir_with_parents(folder, 0700), ==, 0);
		gchar *main_path = g_build_filename(folder, "main.swift", NULL);
		g_assert_true(g_file_set_contents(main_path, "let result = compute()\nprint(result)\n", -1, NULL));
		gchar *manifest = g_build_filename(root, "Package.swift", NULL);
		g_assert_true(g_file_set_contents(manifest, "// swift-tools-version: 5.9\nimport PackageDescription\n"
			"let package = Package(name: \"Demo\", targets: [.executableTarget(name: \"Demo\")])\n", -1, NULL));
		g_free(manifest);
		g_free(main_path);
		g_free(folder);
	}
	if (use_browser)
	{
		gchar *html = g_build_filename(root, "index.html", NULL);
		gchar *script = g_build_filename(root, "build.cjs", NULL);
		gchar *package = g_build_filename(root, "package.json", NULL);
		g_assert_true(g_file_set_contents(html, "<!doctype html><title>Fixture form</title>"
			"<h1 id='title'>Fixture form</h1><form id='form'><input id='name'>"
			"<button id='send'>Submit</button></form><script type=module src='web.js'></script>", -1, NULL));
		g_assert_true(g_file_set_contents(script,
			"const fs = require('node:fs');\n"
			"const source = fs.readFileSync('source.ts', 'utf8');\n"
			"const output = source.replace(': number', '').replace('}\\ncompute();', '}\\n' + "
			"\"document.querySelector('#form').addEventListener('submit', event => { event.preventDefault(); compute(); });\");\n"
			"fs.writeFileSync('web.js', output + '//# sourceMappingURL=web.js.map\\n');\n"
			"fs.writeFileSync('web.js.map', JSON.stringify({version: 3, sources: ['source.ts'], "
			"names: [], mappings: 'AAAA;AACA;AACA;AACA;AACA;AACA'}));\n", -1, NULL));
		g_assert_true(g_file_set_contents(package, "{\"scripts\": {\"build\": \"node build.cjs\"}}\n", -1, NULL));
		gchar *scenario = g_build_filename(root, "scenario.json", NULL);
		g_assert_true(g_file_set_contents(scenario,
			"{\"version\":1,\"cases\":[{\"name\":\"Submit form\",\"steps\":["
			"{\"action\":\"fill\",\"selector\":\"#name\",\"value\":\"fixture\"},"
			"{\"action\":\"click\",\"selector\":\"#send\"}]},"
			"{\"name\":\"Page title\",\"repeat\":2,\"steps\":["
			"{\"action\":\"text\",\"selector\":\"#title\",\"value\":\"Fixture form\"}]}]}\n", -1, NULL));
		g_free(scenario);
		g_free(package);
		g_free(script);
		g_free(html);
	}
	g_assert_true(g_file_set_contents(path, use_swift ? swift_language_source : language_source, -1, NULL));
}

/* EN: Choose the matching debugger for the automatic recipe. data is unused.
 * RU: Выбирает отладчик для автоматического запуска. data не используется. */
static gboolean accept_language_automatic(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-automatic-options");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	GtkComboBox *language = GTK_COMBO_BOX(named(dialog, "insight-ai-automatic-language"));
	g_assert_cmpstr(gtk_combo_box_get_active_id(language), ==, swift_fixture ? "swift" : "typescript");
	GtkWidget *entry = named(dialog, "insight-ai-automatic-executable");
	if (swift_fixture)
	{
		g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(named(dialog, "insight-ai-automatic-build"))), ==, "swift build");
		gtk_entry_set_text(GTK_ENTRY(entry), ".build/debug/Demo");
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(named(dialog, "insight-ai-automatic-timeout")), 75);
	}
	else
		g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(entry)), ==, "source.ts");
	if (browser_fixture)
	{
		g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(named(dialog, "insight-ai-automatic-build"))), ==, "npm run build");
		g_assert_true(gtk_combo_box_set_active_id(language, "chromium"));
		gtk_entry_set_text(GTK_ENTRY(entry), "index.html");
	}
	gtk_entry_set_text(GTK_ENTRY(named(dialog, "insight-ai-automatic-arguments")),
		browser_fixture ? "200 --scenario scenario.json" : "\"argument with spaces\"");
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(named(dialog, "insight-ai-automatic-attempts")), 1);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Compare the two saved case lists in the browser fixture. data is unused.
 * RU: Сравнивает сохранённые результаты браузерного теста. data не используется. */
static gboolean verify_browser_matrix(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *pair = top("insight-ai-automatic-pair");
	if (!pair)
	{
		GtkWidget *chooser = top("insight-ai-automatic-pair-chooser");
		if (chooser)
			gtk_dialog_response(GTK_DIALOG(chooser), GTK_RESPONSE_ACCEPT);
		return G_SOURCE_CONTINUE;
	}
	GtkTreeView *table = GTK_TREE_VIEW(named(pair, "insight-ai-trial-case-comparison"));
	GtkTreeModel *model = gtk_tree_view_get_model(table);
	g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 2);
	GtkTreeIter row;
	g_assert_true(gtk_tree_model_iter_nth_child(model, &row, NULL, 1));
	gchar *name, *baseline, *candidate;
	gtk_tree_model_get(model, &row, 0, &name, 1, &baseline, 2, &candidate, -1);
	g_assert_nonnull(strstr(name, "Submit form"));
	g_assert_nonnull(strstr(baseline, "Failed"));
	g_assert_nonnull(strstr(candidate, "Passed"));
	g_free(name);
	g_free(baseline);
	g_free(candidate);
	gtk_dialog_response(GTK_DIALOG(pair), GTK_RESPONSE_CLOSE);
	return G_SOURCE_REMOVE;
}

/* EN: Run the selected language fixture and verify the saved candidate, manual debugger and AI context.
 * RU: Запускает тест выбранного языка и проверяет сохранённый вариант, ручной отладчик и контекст ИИ. */
static gboolean language_debug_step(G_GNUC_UNUSED gpointer data)
{
	static guint stage;
	static GtkWidget *assistant;
	static GtkWidget *report;
	static GtkWidget *experiment;
	static GtkWidget *manual;
	if (stage == 0)
	{
		source = document_find_by_filename(path);
		gchar *object = g_strconcat("refs/heads/project-state:files/", language_source_path(), NULL);
		gchar *saved = private_git_object(object);
		g_free(object);
		if (!DOC_VALID(source) || !saved)
		{
			g_free(saved);
			return G_SOURCE_CONTINUE;
		}
		g_free(saved);
		window = gtk_widget_get_toplevel(GTK_WIDGET(source->editor->sci));
		project_menu_action("insight-ai-edit-project", "insight-ai-window");
		assistant = review;
		experiment_click(assistant, "insight-ai-console-language-debug");
		GtkWidget *saved_debugger = top("insight-ai-language-debug");
		g_assert_nonnull(saved_debugger);
		gtk_widget_destroy(saved_debugger);
		gtk_combo_box_set_active_id(GTK_COMBO_BOX(named(assistant, "insight-ai-run-mode")), "automatic");
		g_timeout_add(50, accept_language_automatic, NULL);
		project_send(swift_fixture ? "swiftdebug-auto" : "webdebug-auto", "Repair the saved debugger fixture.");
	}
	else if (stage == 1)
	{
		report = top("insight-ai-automatic-report");
		if (!report)
			return G_SOURCE_CONTINUE;
		GtkWidget *label = named(report, "insight-ai-automatic-result");
		g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(label)), ==, "A verified candidate is ready for review.");
		gchar *evidence = report_diff_text(report, "insight-ai-automatic-output");
		g_assert_nonnull(strstr(evidence, swift_fixture ? "Score.swift:3" : "source.ts:3"));
		g_assert_nonnull(strstr(evidence, "score = 1"));
		if (browser_fixture)
		{
			g_assert_nonnull(strstr(evidence, "BROWSER-CASE\tSubmit form\t0\t"));
			g_assert_nonnull(strstr(evidence, "BROWSER-CASE\tPage title\t0\t"));
			g_assert_nonnull(strstr(evidence, "Browser step 2"));
			g_timeout_add(50, verify_browser_matrix, NULL);
			experiment_click(report, "insight-ai-automatic-compare");
			GKeyFile *record = first_automatic_record();
			gchar *correct = g_key_file_get_string(record, "trial-1", "commit", NULL);
			gchar *broken = g_key_file_get_string(record, "trial-0", "commit", NULL);
			run_fixture_investigation(report, INVESTIGATE_SCENARIO, correct, broken, "Submit form", "BROWSER-FAIL", FALSE);
			run_fixture_investigation(report, INVESTIGATE_MUTATIONS, broken, correct, "Submit form", "Double submission", FALSE);
			g_free(correct);
			g_free(broken);
			g_key_file_unref(record);
			run_fixture_investigation(report, INVESTIGATE_FLAKY, NULL, NULL, NULL, "Unavailable 0", FALSE);
		}
		g_free(evidence);
		experiment_click(report, "insight-ai-automatic-review");
		experiment = top("insight-ai-experiment-review");
		g_assert_nonnull(experiment);
		experiment_click(experiment, "insight-ai-experiment-language-debug");
		manual = top("insight-ai-language-debug");
		g_assert_nonnull(manual);
		GtkComboBox *backend = GTK_COMBO_BOX(named(manual, "insight-ai-language-backend"));
		const gchar *expected = swift_fixture ? "swift" : browser_fixture ? "chromium" : "typescript";
		g_assert_cmpstr(gtk_combo_box_get_active_id(backend), ==, expected);
		const gchar *args = gtk_entry_get_text(GTK_ENTRY(named(manual, "insight-ai-language-args")));
		if (browser_fixture)
			g_assert_nonnull(strstr(args, "browser-scenarios"));
		else
			g_assert_cmpstr(args, ==, "\"argument with spaces\"");
		gtk_entry_set_text(GTK_ENTRY(named(manual, "insight-ai-language-source")), language_source_path());
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(named(manual, "insight-ai-language-line")), 3);
		experiment_click(manual, "insight-ai-language-observe");
	}
	else if (stage == 2)
	{
		if (!gtk_widget_get_sensitive(named(manual, "insight-ai-language-explain")))
			return G_SOURCE_CONTINUE;
		gchar *output = report_diff_text(manual, "insight-ai-language-output");
		if (!strstr(output, "score = 2"))
			g_test_message("Manual debugger output:\n%s", output);
		g_assert_nonnull(strstr(output, "score = 2"));
		g_free(output);
		GtkWidget *locations = named(manual, "insight-ai-debug-locations");
		gchar *marker = g_strconcat(language_source_path(), "\t3", NULL);
		g_assert_true(gtk_combo_box_set_active_id(GTK_COMBO_BOX(locations), marker));
		g_free(marker);
		experiment_click(manual, "insight-ai-language-explain");
		review = top("insight-ai-language-assistant");
		g_assert_nonnull(review);
		g_assert_cmpstr(gtk_combo_box_get_active_id(GTK_COMBO_BOX(named(review, "insight-ai-run-mode"))), ==, "review");
		project_send(swift_fixture ? "swiftdebug-analysis" : "webdebug-analysis",
			"Explain the observation on the saved revision.");
	}
	else
	{
		if (stage == 3 && g_object_get_data(G_OBJECT(review), "insight-ai-busy"))
			return G_SOURCE_CONTINUE;
		if (stage == 3)
		{
			gchar *reply = text("insight-ai-answer");
			g_assert_nonnull(strstr(reply, "Observed repaired code at its exact commit."));
			g_free(reply);
			assert_source(swift_fixture ? swift_language_source : language_source);
			if (browser_fixture)
			{
				scintilla_send_message(source->editor->sci, SCI_APPENDTEXT, strlen("// newer work\n"), (sptr_t)"// newer work\n");
				g_assert_true(document_save_file(source, FALSE));
				run_fixture_investigation(report, INVESTIGATE_TRANSFER, NULL, NULL, NULL, "BROWSER-CASE", TRUE);
				gchar *updated = NULL;
				g_assert_true(g_file_get_contents(path, &updated, NULL, NULL));
				g_assert_nonnull(strstr(updated, "score: number = 2"));
				g_assert_nonnull(strstr(updated, "// newer work"));
				g_free(updated);
				g_timeout_add(50, fixture_pin_checks, NULL);
				experiment_click(report, "insight-ai-automatic-assurance");
				const gchar *edit = "// pinned checks rerun\n";
				scintilla_send_message(source->editor->sci, SCI_APPENDTEXT, strlen(edit), (sptr_t)edit);
				g_assert_true(document_save_file(source, FALSE));
				stage++;
				return G_SOURCE_CONTINUE;
			}
		}
		else if (stage == 4)
		{
			GtkWidget *offer = top("insight-ai-pinned-offer");
			if (!offer)
				return G_SOURCE_CONTINUE;
			gtk_dialog_response(GTK_DIALOG(offer), GTK_RESPONSE_ACCEPT);
			stage++;
			return G_SOURCE_CONTINUE;
		}
		else
		{
			GtkWidget *result = top("insight-ai-pinned-result");
			g_assert_nonnull(result);
			GtkWidget *button = gtk_dialog_get_widget_for_response(GTK_DIALOG(result), GTK_RESPONSE_CLOSE);
			if (strcmp(gtk_button_get_label(GTK_BUTTON(button)), "Close"))
				return G_SOURCE_CONTINUE;
			gchar *log = report_diff_text(result, "insight-ai-pinned-output");
			g_assert_true(g_str_has_prefix(log, "Passed · "));
			g_assert_nonnull(strstr(log, "Changes since last successful check"));
			g_assert_nonnull(strstr(log, "BROWSER-CASE\tSubmit form\t0\t"));
			g_free(log);
			gtk_widget_destroy(result);
			check_trace_import();
		}
		gtk_widget_destroy(review);
		gtk_widget_destroy(manual);
		gtk_widget_destroy(experiment);
		gtk_widget_destroy(report);
		gtk_widget_destroy(assistant);
		g_subprocess_force_exit(server);
		g_subprocess_wait(server, NULL, NULL);
		g_object_unref(server);
		gtk_main_quit();
		return G_SOURCE_REMOVE;
	}
	stage++;
	return G_SOURCE_CONTINUE;
}
