/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Choose investigation modes, show evidence and confirm transfer of the exact rehearsed result.
 * RU: Выбирает режим расследования, показывает результаты и подтверждает перенос проверенного снимка. */
#include "geany.h"
#include "insight-ai-investigation.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-git.h"
#include "insight-ai-language-debug.h"
#include "insight-experiment-graph.h"
#include "insight-i18n.h"
#include "insight-project-git.h"
#include "ui_utils.h"
#include <string.h>

static const gchar *labels[] = {"Reduce browser scenario", "Isolate regression fragments", "Reduce repair patch",
	"Rehearse transfer to current project", "Measure intermittent failures", "Compare browser scenario variants"};
enum { INVESTIGATION_COMPARE = 3, INVESTIGATION_REHEARSE, INVESTIGATION_EXPORT, INVESTIGATION_HISTORY, INVESTIGATION_IMPACT };

typedef struct { GtkWidget *dialog, *status, *output, *sources; } ResultView;

/* EN: Return a text view packed in a scroll container into box, initialized with text.
 * RU: Добавляет к box прокручиваемое текстовое поле и заполняет его значением text. */
static GtkWidget *log_view(GtkWidget *box, const gchar *text)
{
	GtkWidget *view = gtk_text_view_new();
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), text, -1);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	return view;
}

/* EN: Show title and read-only text under parent until close.
 * RU: Показывает title и текст text в окне parent до закрытия. */
static void show_text(GtkWidget *parent, const gchar *title, const gchar *text)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr(title), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_window_set_default_size(GTK_WINDOW(dialog), 900, 520);
	log_view(gtk_dialog_get_content_area(GTK_DIALOG(dialog)), text);
	gtk_widget_show_all(dialog);
	gtk_dialog_run(GTK_DIALOG(dialog));
	gtk_widget_destroy(dialog);
}

/* EN: Add a labeled child at row of grid.
 * RU: Добавляет child с подписью label в строку row таблицы grid. */
static void field(GtkGrid *grid, guint row, const gchar *label, GtkWidget *child)
{
	GtkWidget *name = gtk_label_new(insight_tr(label));
	gtk_widget_set_halign(name, GTK_ALIGN_START);
	gtk_widget_set_hexpand(child, TRUE);
	gtk_grid_attach(grid, name, 0, row, 1, 1);
	gtk_grid_attach(grid, child, 1, row, 1, 1);
}

/* EN: Add each saved trial commit from record to a fillable selector initialized with initial.
 * RU: Добавляет коммиты попыток record в редактируемый список с начальным значением initial. */
static GtkWidget *commit_choices(GKeyFile *record, const gchar *initial)
{
	GtkWidget *combo = gtk_combo_box_text_new_with_entry();
	gint count = CLAMP(g_key_file_get_integer(record, "run", "count", NULL), 0, 4);
	for (gint n = 0; n < count; n++)
	{
		gchar *group = g_strdup_printf("trial-%d", n);
		gchar *commit = g_key_file_get_string(record, group, "commit", NULL);
		if (commit)
			gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), commit);
		g_free(commit);
		g_free(group);
	}
	gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(combo))), initial ? initial : "");
	gtk_widget_set_size_request(combo, 375, -1);
	return combo;
}

/* EN: Resolve an exact or abbreviated hexadecimal commit from combo in directory; reject arbitrary revisions.
 * RU: Разрешает полный или сокращённый шестнадцатеричный коммит из combo в directory, отклоняя другие ссылки. */
static gchar *commit_value(GtkWidget *combo, const gchar *directory)
{
	const gchar *value = gtk_entry_get_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(combo))));
	if (strlen(value) < 7 || strlen(value) > 40 || strspn(value, "0123456789abcdefABCDEF") != strlen(value))
		return NULL;
	gchar *selector = g_strconcat(value, "^{commit}", NULL);
	const gchar *args[] = {"rev-parse", "--verify", selector, NULL};
	gchar *commit = insight_private_git_run(directory, args, NULL);
	g_free(selector);
	if (commit && !insight_private_git_object_id(g_strstrip(commit)))
		g_clear_pointer(&commit, g_free);
	return commit;
}

/* EN: Return whether phase has a configured command or an already frozen regression in job's recipe.
 * RU: Проверяет наличие команды этапа phase или закреплённого регрессионного теста в схеме job. */
static gboolean phase_configured(const Investigation *job)
{
	const InsightAiAutomatic *recipe = job->recipe;
	if (job->mode == INVESTIGATE_REPAIR || job->mode == INVESTIGATE_TRANSFER)
		return *recipe->build || *recipe->test || *recipe->executable || recipe->fixed_regression_text;
	if (job->mode == INVESTIGATE_SCENARIO || job->mode == INVESTIGATE_MUTATIONS)
		return !g_strcmp0(recipe->language, "chromium") && *recipe->executable;
	if (job->phase == INVESTIGATE_BUILD)
		return *recipe->build;
	if (job->phase == INVESTIGATE_DEBUG)
		return *recipe->executable;
	if (job->phase == INVESTIGATE_TEST)
		return *recipe->test;
	return recipe->fixed_regression_path && recipe->fixed_regression_text;
}

/* EN: Offer to export text as a JSON scenario. Only the user's chosen destination is written.
 * RU: Предлагает сохранить text как сценарий JSON. Записывает только выбранный пользователем путь. */
static void export_scenario(GtkWidget *parent, const gchar *text)
{
	GtkWidget *dialog = gtk_file_chooser_dialog_new(insight_tr("Save reduced scenario"), GTK_WINDOW(parent),
		GTK_FILE_CHOOSER_ACTION_SAVE, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Save"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), "reduced-scenario.json");
	gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		gchar *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
		GError *error = NULL;
		if (!g_file_set_contents(path, text, -1, &error))
			ui_set_statusbar(TRUE, "%s", error->message);
		g_clear_error(&error);
		g_free(path);
	}
	gtk_widget_destroy(dialog);
}

/* EN: Display the saved project journal, including any reduced scenario. parent owns the dialog.
 * RU: Показывает сохранённый журнал проекта и сокращённый сценарий при наличии. parent владеет окном. */
static void show_saved(GtkWidget *parent, const gchar *directory)
{
	GPtrArray *ids = insight_experiment_records(directory, "automatic-investigations");
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Investigation history"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE,
		insight_tr("Open"), GTK_RESPONSE_ACCEPT, NULL);
	GtkWidget *choices = gtk_combo_box_text_new();
	for (guint n = 0; ids && n < ids->len; n++)
	{
		const gchar *id = g_ptr_array_index(ids, n);
		GKeyFile *item = insight_experiment_load(directory, "automatic-investigations", id);
		if (!item)
			continue;
		gint mode = CLAMP(g_key_file_get_integer(item, "investigation", "mode", NULL), 0, INVESTIGATE_MUTATIONS);
		gchar *tip = g_key_file_get_string(item, "investigation", "tip", NULL);
		GDateTime *date = g_date_time_new_from_unix_local(g_key_file_get_int64(item, "investigation", "time", NULL) / G_USEC_PER_SEC);
		gchar *when = date ? g_date_time_format(date, "%x %X") : g_strdup("");
		gchar *label = g_strdup_printf("%s · %.12s · %s", insight_tr(labels[mode]), tip ? tip : "", when);
		gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(choices), id, label);
		g_free(label);
		g_free(when);
		g_clear_pointer(&date, g_date_time_unref);
		g_free(tip);
		g_key_file_unref(item);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(choices), 0);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), choices, TRUE, TRUE, 10);
	gtk_widget_show_all(dialog);
	while (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		const gchar *id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(choices));
		GKeyFile *item = id ? insight_experiment_load(directory, "automatic-investigations", id) : NULL;
		if (!item)
			break;
		gchar *log = g_key_file_get_string(item, "investigation", "log", NULL);
		gchar *plan = g_key_file_get_string(item, "investigation", "scenario", NULL);
		gchar *text = g_strconcat(log ? log : "", "\n", plan ? plan : "", NULL);
		show_text(dialog, "Investigation history", text);
		g_free(text);
		g_free(plan);
		g_free(log);
		g_key_file_unref(item);
	}
	gtk_widget_destroy(dialog);
	g_clear_pointer(&ids, g_ptr_array_unref);
}

/* EN: Cancel data when its result dialog closes and mark it as unsafe to update.
 * RU: Отменяет data при закрытии окна dialog и запрещает последующее обновление. */
static void result_closed(GtkWidget *dialog, gpointer data)
{
	g_object_set_data(G_OBJECT(dialog), "investigation-closed", GINT_TO_POINTER(1));
	g_cancellable_cancel(data);
}

/* EN: Publish the completed result to a still-open object, using its view in data.
 * RU: Выводит завершённый result в открытое окно object через представление data. */
static void result_ready(GObject *object, GAsyncResult *result, gpointer data)
{
	Investigation *job = g_task_get_task_data(G_TASK(result));
	const gboolean success = g_task_propagate_boolean(G_TASK(result), NULL);
	if (g_object_get_data(object, "investigation-closed"))
		return;
	ResultView *view = data;
	gtk_label_set_text(GTK_LABEL(view->status), insight_tr(success ? "Investigation completed" : "No verified result"));
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view->output)), job->log->str, -1);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(view->dialog), GTK_RESPONSE_APPLY, success && job->mode == INVESTIGATE_TRANSFER);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(view->dialog), INVESTIGATION_COMPARE, success && job->candidate);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(view->dialog), INVESTIGATION_REHEARSE, success && job->branch && job->mode == INVESTIGATE_REPAIR &&
		g_strcmp0(job->candidate, job->base));
	gtk_dialog_set_response_sensitive(GTK_DIALOG(view->dialog), INVESTIGATION_EXPORT, success && job->scenario &&
		(job->mode == INVESTIGATE_SCENARIO || job->mode == INVESTIGATE_MUTATIONS));
	insight_ai_debug_sources_update(view->sources, job->tip, job->log->str);
}

/* EN: Open the raw diff of job's saved variant against its full original or the rehearsed starting snapshot.
 * RU: Показывает diff сохранённого варианта job с полным оригиналом либо исходным снимком репетиции. */
static void compare_result(GtkWidget *parent, const Investigation *job)
{
	const gchar *before = job->mode == INVESTIGATE_TRANSFER ? job->recipe->base : job->tip;
	const gchar *args[] = {"diff", "--no-color", "--no-ext-diff", "--no-textconv", before, job->candidate,
		"--", "files", NULL};
	gchar *diff = insight_private_git_run(job->recipe->directory, args, NULL);
	if (diff)
		show_text(parent, "Compare investigation result", *diff ? diff : insight_tr("No differences"));
	g_free(diff);
}

/* EN: Run job under parent, let the user review or explicitly transfer it, and return a reduced tip for rehearsal.
 * RU: Выполняет job в окне parent, позволяет просмотреть или явно перенести результат и возвращает сокращённый коммит. */
static gchar *run_investigation(GtkWidget *parent, Investigation *job)
{
	ResultView view;
	view.dialog = gtk_dialog_new_with_buttons(insight_tr(labels[job->mode]), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_widget_set_name(view.dialog, "insight-ai-investigation-result");
	gtk_window_set_default_size(GTK_WINDOW(view.dialog), 900, 530);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(view.dialog));
	view.status = gtk_label_new(insight_tr("Checking saved revisions…"));
	gtk_widget_set_name(view.status, "insight-ai-investigation-status");
	gtk_box_pack_start(GTK_BOX(box), view.status, FALSE, FALSE, 8);
	view.output = log_view(box, "");
	gtk_widget_set_name(view.output, "insight-ai-investigation-log");
	view.sources = insight_ai_debug_sources(GTK_WINDOW(view.dialog), job->recipe->directory);
	gtk_box_pack_start(GTK_BOX(box), view.sources, FALSE, TRUE, 0);
	gboolean scenario = job->mode == INVESTIGATE_SCENARIO || job->mode == INVESTIGATE_MUTATIONS;
	const gchar *buttons[] = {"Transfer rehearsed changes", "Compare investigation result", "Rehearse this repair…", "Save browser scenario"};
	const gint responses[] = {GTK_RESPONSE_APPLY, INVESTIGATION_COMPARE, INVESTIGATION_REHEARSE, INVESTIGATION_EXPORT};
	const gboolean visible[] = {job->mode == INVESTIGATE_TRANSFER, !scenario && job->mode != INVESTIGATE_FLAKY,
		job->mode == INVESTIGATE_REPAIR, scenario};
	if (job->mode == INVESTIGATE_MUTATIONS)
		gtk_dialog_add_button(GTK_DIALOG(view.dialog), insight_tr("Review impact…"), INVESTIGATION_IMPACT);
	for (guint n = 0; n < G_N_ELEMENTS(responses); n++)
		if (visible[n])
			gtk_dialog_add_button(GTK_DIALOG(view.dialog), insight_tr(buttons[n]), responses[n]);
	for (guint n = 0; n < G_N_ELEMENTS(responses); n++)
		gtk_dialog_set_response_sensitive(GTK_DIALOG(view.dialog), responses[n], FALSE);
	GCancellable *cancel = g_cancellable_new();
	g_signal_connect(view.dialog, "destroy", G_CALLBACK(result_closed), cancel);
	GTask *task = g_task_new(view.dialog, cancel, result_ready, &view);
	g_task_set_task_data(task, job, insight_ai_investigation_free);
	g_task_run_in_thread(task, insight_ai_investigation_worker);
	gtk_widget_show_all(view.dialog);
	gchar *tip = NULL;
	for (gint response = gtk_dialog_run(GTK_DIALOG(view.dialog)); ; response = gtk_dialog_run(GTK_DIALOG(view.dialog)))
	{
		if (response == GTK_RESPONSE_APPLY && job->success)
		{
			GError *error = NULL;
			if (insight_investigation_transfer(job, &error))
			{
				ui_set_statusbar(TRUE, "%s", insight_tr("Rehearsed changes transferred."));
				break;
			}
			show_text(view.dialog, "Transfer rehearsed changes", error ? error->message : insight_tr("No verified result"));
			g_clear_error(&error);
			gtk_dialog_set_response_sensitive(GTK_DIALOG(view.dialog), GTK_RESPONSE_APPLY, FALSE);
		}
		else if (response == INVESTIGATION_COMPARE && job->candidate)
			compare_result(view.dialog, job);
		else if (response == INVESTIGATION_EXPORT && job->success)
			export_scenario(view.dialog, job->scenario);
		else if (response == INVESTIGATION_IMPACT)
			insight_experiment_graph_show(view.dialog, job->recipe->directory, job->base, job->tip, NULL, job->recipe->root, TRUE);
		else
		{
			if (response == INVESTIGATION_REHEARSE && job->candidate)
				tip = g_strdup(job->candidate);
			break;
		}
	}
	gtk_widget_destroy(view.dialog);
	g_object_unref(task);
	g_object_unref(cancel);
	return tip;
}

/* EN: Update the phase, repeat limit and case-name fields in data for the selected mode.
 * RU: Обновляет этап, предел повторов и поле имени сценария из data по выбранному режиму. */
static void mode_changed(GtkComboBox *mode, gpointer data)
{
	GtkWidget **fields = data;
	gint active = gtk_combo_box_get_active(mode);
	gtk_widget_set_sensitive(fields[0], active == INVESTIGATE_CAUSE || active == INVESTIGATE_FLAKY);
	gtk_spin_button_set_range(GTK_SPIN_BUTTON(fields[1]), 2, active == INVESTIGATE_FLAKY ? 20 : 5);
	gtk_widget_set_sensitive(fields[2], active == INVESTIGATE_SCENARIO || active == INVESTIGATE_MUTATIONS);
}

/* EN: Choose an investigation for two saved revisions from record in the active project.
 * phase selects a bisect check by default, or -1 for a general report. parent owns the dialogs.
 * RU: Выбирает исследование двух сохранённых версий record открытого проекта.
 * phase задаёт начальную проверку из поиска регрессии либо -1 для общего отчёта. parent владеет окнами. */
void insight_ai_investigation_show(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, GKeyFile *record, const gchar *base, const gchar *tip, gint phase)
{
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Investigate saved revisions…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Investigation history"), INVESTIGATION_HISTORY, insight_tr("Run"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-ai-investigation-options");
	GtkWidget *grid = gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
	gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
	gtk_container_set_border_width(GTK_CONTAINER(grid), 10);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), grid, TRUE, TRUE, 0);
	GtkWidget *mode = gtk_combo_box_text_new();
	gtk_widget_set_name(mode, "insight-ai-investigation-mode");
	for (guint n = 0; n < G_N_ELEMENTS(labels); n++)
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(mode), insight_tr(labels[n]));
	gtk_combo_box_set_active(GTK_COMBO_BOX(mode), phase >= 0 ? INVESTIGATE_CAUSE : INVESTIGATE_REPAIR);
	field(GTK_GRID(grid), 0, "Mode", mode);
	GtkWidget *from = commit_choices(record, base);
	GtkWidget *to = commit_choices(record, tip);
	gtk_widget_set_name(from, "insight-ai-investigation-base");
	gtk_widget_set_name(to, "insight-ai-investigation-tip");
	field(GTK_GRID(grid), 1, "Base revision", from);
	field(GTK_GRID(grid), 2, "Candidate revision", to);
	GtkWidget *check = gtk_combo_box_text_new();
	const gchar *phases[] = {"Build", "Debugger", "Test", "Regression test"};
	for (guint n = 0; n < G_N_ELEMENTS(phases); n++)
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(check), insight_tr(phases[n]));
	gtk_combo_box_set_active(GTK_COMBO_BOX(check), phase >= 0 ? phase : INVESTIGATE_TEST);
	gtk_widget_set_name(check, "insight-ai-investigation-check");
	field(GTK_GRID(grid), 3, "Check", check);
	GtkWidget *repeat = gtk_spin_button_new_with_range(2, 20, 1);
	field(GTK_GRID(grid), 4, "Repeats", repeat);
	GtkWidget *case_name = gtk_entry_new();
	gtk_widget_set_name(case_name, "insight-ai-investigation-case");
	field(GTK_GRID(grid), 5, "Browser case name (for suites)", case_name);
	GtkWidget *fields[] = {check, repeat, case_name};
	g_signal_connect(mode, "changed", G_CALLBACK(mode_changed), fields);
	mode_changed(GTK_COMBO_BOX(mode), fields);
	gtk_widget_show_all(dialog);
	for (gint response = gtk_dialog_run(GTK_DIALOG(dialog)); ; response = gtk_dialog_run(GTK_DIALOG(dialog)))
	{
		if (response == INVESTIGATION_HISTORY)
		{
			show_saved(dialog, directory);
			continue;
		}
		if (response != GTK_RESPONSE_ACCEPT)
			break;
		Investigation *job = g_new0(Investigation, 1);
		job->recipe = g_new0(InsightAiAutomatic, 1);
		job->recipe->project = g_strdup(project);
		job->recipe->root = g_strdup(root);
		job->recipe->directory = g_strdup(directory);
		job->recipe->question = g_key_file_get_string(record, "run", "question", NULL);
		job->id = g_uuid_string_random();
		job->log = g_string_new(NULL);
		job->base = commit_value(from, directory);
		job->tip = commit_value(to, directory);
		job->mode = gtk_combo_box_get_active(GTK_COMBO_BOX(mode));
		job->phase = job->mode == INVESTIGATE_SCENARIO ? INVESTIGATE_DEBUG : gtk_combo_box_get_active(GTK_COMBO_BOX(check));
		job->repeats = MIN(gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(repeat)),
			job->mode == INVESTIGATE_FLAKY ? 20 : 5);
		job->scenario_case = g_strdup(gtk_entry_get_text(GTK_ENTRY(case_name)));
		if (job->mode == INVESTIGATE_TRANSFER)
		{
			insight_project_git_flush();
			job->recipe->base = insight_experiment_tip(directory, NULL);
		}
		GError *error = NULL;
		gboolean valid = job->base && job->tip && strcmp(job->base, job->tip) &&
			insight_ai_automatic_restore_recipe(job->recipe, record, &error) && phase_configured(job);
		if (!valid)
		{
			show_text(dialog, "Investigate saved revisions…", error ? error->message :
				insight_tr("Choose two different saved commits and a configured check."));
			g_clear_error(&error);
			insight_ai_investigation_free(job);
			continue;
		}
		insight_ai_automatic_local_recipe(job->recipe);
		gchar *rehearse = run_investigation(dialog, job);
		if (rehearse)
		{
			gtk_combo_box_set_active(GTK_COMBO_BOX(mode), INVESTIGATE_TRANSFER);
			gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(to))), rehearse);
			g_free(rehearse);
		}
	}
	gtk_widget_destroy(dialog);
}
