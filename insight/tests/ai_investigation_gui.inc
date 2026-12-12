/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Drive each native investigation through its real configuration and results.
 * RU: Запускает каждое исследование через штатные настройки и окно результатов. */

typedef struct
{
	InvestigationMode mode;
	const gchar *base, *tip, *case_name, *evidence;
	gboolean apply, started, checked;
} FixtureInvestigation;

/* EN: Complete the options and result dialogs for the fixture in data.
 * RU: Заполняет параметры и проверяет окно результата для теста data. */
static gboolean fixture_investigation_step(gpointer data)
{
	FixtureInvestigation *fixture = data;
	GtkWidget *result = top("insight-ai-investigation-result");
	if (result)
	{
		GtkWidget *label = named(result, "insight-ai-investigation-status");
		const gchar *status = gtk_label_get_text(GTK_LABEL(label));
		if (!strcmp(status, "Checking saved revisions…"))
			return G_SOURCE_CONTINUE;
		gchar *log = report_diff_text(result, "insight-ai-investigation-log");
		if (strcmp(status, "Investigation completed"))
			g_test_message("Investigation %d: %s", fixture->mode, log);
		g_assert_cmpstr(status, ==, "Investigation completed");
		g_assert_nonnull(strstr(log, fixture->evidence));
		if (fixture->mode == INVESTIGATE_SCENARIO)
		{
			g_assert_nonnull(strstr(log, "Retained fragments\n2\n"));
			g_assert_nonnull(strstr(log, "BROWSER-TOOL\tChromium\t"));
		}
		if (fixture->mode == INVESTIGATE_MUTATIONS)
		{
			g_assert_nonnull(strstr(log, "Executed changed function"));
			g_assert_nonnull(strstr(log, "SOURCE\tsource.ts\t"));
		}
		g_free(log);
		fixture->checked = TRUE;
		gtk_dialog_response(GTK_DIALOG(result), fixture->apply ? GTK_RESPONSE_APPLY : GTK_RESPONSE_CLOSE);
		return G_SOURCE_CONTINUE;
	}
	GtkWidget *options = top("insight-ai-investigation-options");
	if (!options)
		return G_SOURCE_CONTINUE;
	if (fixture->checked)
	{
		gtk_dialog_response(GTK_DIALOG(options), GTK_RESPONSE_CANCEL);
		return G_SOURCE_REMOVE;
	}
	if (fixture->started)
		return G_SOURCE_CONTINUE;
	gtk_combo_box_set_active(GTK_COMBO_BOX(named(options, "insight-ai-investigation-mode")), fixture->mode);
	gtk_combo_box_set_active(GTK_COMBO_BOX(named(options, "insight-ai-investigation-check")),
		fixture->mode == INVESTIGATE_CAUSE ? INVESTIGATE_TEST : INVESTIGATE_DEBUG);
	const gchar *names[] = {"insight-ai-investigation-base", "insight-ai-investigation-tip"};
	const gchar *values[] = {fixture->base, fixture->tip};
	for (guint n = 0; n < G_N_ELEMENTS(names); n++)
		if (values[n])
			gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(named(options, names[n])))), values[n]);
	if (fixture->case_name)
		gtk_entry_set_text(GTK_ENTRY(named(options, "insight-ai-investigation-case")), fixture->case_name);
	fixture->started = TRUE;
	gtk_dialog_response(GTK_DIALOG(options), GTK_RESPONSE_ACCEPT);
	return G_SOURCE_CONTINUE;
}

/* EN: Open investigation from report, select mode and optional endpoints/case, verify evidence, and optionally apply.
 * RU: Открывает исследование из report, задаёт mode и необязательные границы и сценарий, проверяет результат и перенос. */
static void run_fixture_investigation(GtkWidget *report, InvestigationMode mode, const gchar *base,
	const gchar *tip, const gchar *case_name, const gchar *evidence, gboolean apply)
{
	FixtureInvestigation fixture = {mode, base, tip, case_name, evidence, apply, FALSE, FALSE};
	g_timeout_add(50, fixture_investigation_step, &fixture);
	experiment_click(report, "insight-ai-automatic-investigate");
	g_assert_true(fixture.checked);
}
