/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Drive real TypeScript debugging through automatic trials and the semi-automatic review workflow.
 * RU: Проверяет реальную отладку TypeScript в автоматических попытках и полуавтоматическом просмотре. */

static const gchar language_source[] = "function compute() {\n"
	"    const score: number = 1;\n"
	"    if (score !== 2) throw new Error('fixture before repair');\n"
	"    console.log(score);\n"
	"}\ncompute();\n";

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

/* EN: Save the original TypeScript as the fixture's active file.
 * RU: Сохраняет исходный TypeScript как активный файл теста. */
static void language_prepare(void)
{
	g_free(path);
	path = g_build_filename(root, "source.ts", NULL);
	g_assert_true(g_file_set_contents(path, language_source, -1, NULL));
}

/* EN: Choose TypeScript for the automatic recipe. data is unused.
 * RU: Выбирает TypeScript для автоматического запуска. data не используется. */
static gboolean accept_language_automatic(G_GNUC_UNUSED gpointer data)
{
	GtkWidget *dialog = top("insight-ai-automatic-options");
	if (!dialog)
		return G_SOURCE_CONTINUE;
	GtkComboBox *language = GTK_COMBO_BOX(named(dialog, "insight-ai-automatic-language"));
	g_assert_cmpstr(gtk_combo_box_get_active_id(language), ==, "typescript");
	GtkWidget *entry = named(dialog, "insight-ai-automatic-executable");
	g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(entry)), ==, "source.ts");
	gtk_entry_set_text(GTK_ENTRY(named(dialog, "insight-ai-automatic-arguments")), "\"argument with spaces\"");
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(named(dialog, "insight-ai-automatic-attempts")), 1);
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_REMOVE;
}

/* EN: Run the TypeScript fixture and verify the saved candidate, manual debugger and AI context.
 * RU: Запускает тест TypeScript и проверяет сохранённый вариант, ручной отладчик и контекст ИИ. */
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
		gchar *saved = private_git_object("refs/heads/project-state:files/source.ts");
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
		project_send("webdebug-auto", "Repair the TypeScript fixture.");
	}
	else if (stage == 1)
	{
		report = top("insight-ai-automatic-report");
		if (!report)
			return G_SOURCE_CONTINUE;
		GtkWidget *label = named(report, "insight-ai-automatic-result");
		g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(label)), ==, "A verified candidate is ready for review.");
		gchar *evidence = report_diff_text(report, "insight-ai-automatic-output");
		g_assert_nonnull(strstr(evidence, "source.ts:3"));
		g_assert_nonnull(strstr(evidence, "score = 1"));
		g_free(evidence);
		experiment_click(report, "insight-ai-automatic-review");
		experiment = top("insight-ai-experiment-review");
		g_assert_nonnull(experiment);
		experiment_click(experiment, "insight-ai-experiment-language-debug");
		manual = top("insight-ai-language-debug");
		g_assert_nonnull(manual);
		GtkComboBox *backend = GTK_COMBO_BOX(named(manual, "insight-ai-language-backend"));
		g_assert_cmpstr(gtk_combo_box_get_active_id(backend), ==, "typescript");
		g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(named(manual, "insight-ai-language-args"))), ==,
			"\"argument with spaces\"");
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(named(manual, "insight-ai-language-line")), 3);
		experiment_click(manual, "insight-ai-language-observe");
	}
	else if (stage == 2)
	{
		if (!gtk_widget_get_sensitive(named(manual, "insight-ai-language-explain")))
			return G_SOURCE_CONTINUE;
		gchar *output = report_diff_text(manual, "insight-ai-language-output");
		g_assert_nonnull(strstr(output, "score = 2"));
		g_free(output);
		experiment_click(manual, "insight-ai-language-explain");
		review = top("insight-ai-language-assistant");
		g_assert_nonnull(review);
		g_assert_cmpstr(gtk_combo_box_get_active_id(GTK_COMBO_BOX(named(review, "insight-ai-run-mode"))), ==, "review");
		project_send("webdebug-analysis", "Explain the observation on the saved revision.");
	}
	else
	{
		if (g_object_get_data(G_OBJECT(review), "insight-ai-busy"))
			return G_SOURCE_CONTINUE;
		gchar *reply = text("insight-ai-answer");
		g_assert_nonnull(strstr(reply, "Observed the repaired TypeScript at its exact commit."));
		g_free(reply);
		assert_source(language_source);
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
