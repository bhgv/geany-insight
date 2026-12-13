/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Display the worker's journal in the assistant and hand its saved revision to manual GDB.
 * RU: Показывает журнал потока в помощнике и передаёт сохранённую версию в ручной GDB. */

typedef struct
{
	GtkWidget *journal, *pause, *manual, *state;
	GTask *task;
	guint timer;
	gchar *shown;
} LiveAutomation;

/* EN: Return whether versioned manual replay supports the debugger backend.
 * RU: Проверяет, поддерживает ли ручной повтор отладчик backend. */
static gboolean manual_language(const gchar *backend)
{
	const gchar *ids[] = {"swift", "javascript", "typescript", "chromium", "java", "python", "lua", "bash", "ash", NULL};
	return backend && g_strv_contains(ids, backend);
}

/* EN: Refresh data's journal and actions from the worker on the GTK thread.
 * RU: Обновляет журнал и действия data из потока в GTK. */
static gboolean refresh_automatic(gpointer data)
{
	LiveAutomation *live = data;
	InsightAiAutomatic *job = g_task_get_task_data(live->task);
	gchar *commit = NULL;
	gboolean waiting, paused;
	gchar *journal = insight_ai_control_snapshot(job->control, &commit, &waiting, &paused);
	if (g_strcmp0(journal, live->shown))
	{
		set_text(live->journal, journal);
		GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(live->journal));
		GtkTextIter end;
		gtk_text_buffer_get_end_iter(buffer, &end);
		gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(live->journal), &end, 0, FALSE, 0, 0);
		g_free(live->shown);
		live->shown = g_steal_pointer(&journal);
	}
	const gchar *label = paused ? "Paused on a saved revision" : waiting ? "Pausing after the current step…" : "Automatic run in progress";
	gtk_label_set_text(GTK_LABEL(live->state), insight_tr(label));
	gtk_button_set_label(GTK_BUTTON(live->pause), insight_tr(waiting ? "Resume automatic run" : "Pause automatic run"));
	gboolean native = !g_strcmp0(job->language, "gdb");
	gtk_button_set_label(GTK_BUTTON(live->manual), insight_tr(native ? "Open manual GDB" : "Open manual debugger"));
	gtk_widget_set_sensitive(live->manual, paused && commit && *job->executable && (native || manual_language(job->language)));
	g_free(journal);
	g_free(commit);
	return G_SOURCE_CONTINUE;
}

/* EN: Stop the UI timer and release its task reference in data.
 * RU: Удаляет таймер интерфейса и освобождает ссылку на задачу в data. */
static void detach_automatic(LiveAutomation *live)
{
	if (live->timer)
	{
		g_source_remove(live->timer);
		live->timer = 0;
	}
	g_clear_object(&live->task);
}

/* EN: Detach data when panel is destroyed. RU: Отключает data при закрытии panel. */
static void destroy_automatic(G_GNUC_UNUSED GtkWidget *panel, gpointer data)
{
	detach_automatic(data);
}

/* EN: Release data's journal after panel has been destroyed.
 * RU: Освобождает журнал data после закрытия панели. */
static void free_automatic_live(gpointer data)
{
	LiveAutomation *live = data;
	g_free(live->shown);
	g_free(live);
}

/* EN: Toggle pause for data's task and refresh its display. button is unused.
 * RU: Переключает паузу задачи data и обновляет её отображение. button не используется. */
static void toggle_automatic(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	LiveAutomation *live = data;
	if (!live->task)
		return;
	InsightAiAutomatic *job = g_task_get_task_data(live->task);
	gboolean waiting;
	g_free(insight_ai_control_snapshot(job->control, NULL, &waiting, NULL));
	insight_ai_control_pause(job->control, !waiting);
	insight_ai_control_event(job->control, waiting ? "The user resumed the automatic run" : "The user requested a pause", NULL);
	refresh_automatic(live);
}

/* EN: Open data's paused checkpoint in a manual debugger using its launch recipe; button determines parent.
 * RU: Открывает остановленный снимок data в ручном отладчике с теми же параметрами; button задаёт окно. */
static void manual_automatic(GtkButton *button, gpointer data)
{
	LiveAutomation *live = data;
	if (!live->task)
		return;
	InsightAiAutomatic *job = g_task_get_task_data(live->task);
	gchar *commit = NULL;
	gboolean paused;
	g_free(insight_ai_control_snapshot(job->control, &commit, NULL, &paused));
	if (paused && commit)
	{
		GtkWidget *parent = gtk_widget_get_toplevel(GTK_WIDGET(button));
		insight_ai_control_event(job->control, "Opened the saved revision in the manual debugger", commit);
		if (manual_language(job->language))
			insight_ai_language_debug(parent, job->directory, commit, job->location, NULL, NULL, job);
		else
			insight_experiment_debug_revision(parent, job->directory, commit,
				job->executable, job->cwd, job->build, job->argument_text);
	}
	g_free(commit);
}

/* EN: Attach the journal for task to assistant a above its prompt controls.
 * RU: Добавляет журнал задачи task в помощник a над полем ввода. */
static void show_automatic_live(Assistant *a, GTask *task)
{
	GtkWidget *previous = g_object_get_data(G_OBJECT(a->window), "insight-automatic-live-panel");
	if (previous)
		gtk_widget_destroy(previous);
	GtkWidget *panel = gtk_expander_new(insight_tr("Automatic run journal"));
	gtk_widget_set_name(panel, "insight-ai-automatic-live");
	gtk_expander_set_expanded(GTK_EXPANDER(panel), TRUE);
	GtkWidget *console = gtk_widget_get_parent(a->answer);
	GtkWidget *box = gtk_widget_get_parent(console);
	gint position = 0;
	gtk_container_child_get(GTK_CONTAINER(box), console, "position", &position, NULL);
	gtk_box_pack_start(GTK_BOX(box), panel, FALSE, FALSE, 0);
	gtk_box_reorder_child(GTK_BOX(box), panel, position);

	LiveAutomation *live = g_new0(LiveAutomation, 1);
	live->task = g_object_ref(task);
	GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_container_add(GTK_CONTAINER(panel), content);
	live->state = gtk_label_new("");
	gtk_widget_set_name(live->state, "insight-ai-automatic-live-state");
	gtk_box_pack_start(GTK_BOX(content), live->state, FALSE, FALSE, 0);
	live->journal = gtk_text_view_new();
	gtk_widget_set_name(live->journal, "insight-ai-automatic-live-log");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(live->journal), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(live->journal), TRUE);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_size_request(scroll, -1, 105);
	gtk_container_add(GTK_CONTAINER(scroll), live->journal);
	gtk_box_pack_start(GTK_BOX(content), scroll, FALSE, FALSE, 0);
	GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
	gtk_box_pack_start(GTK_BOX(content), actions, FALSE, FALSE, 0);
	live->pause = gtk_button_new();
	gtk_widget_set_name(live->pause, "insight-ai-automatic-pause");
	g_signal_connect(live->pause, "clicked", G_CALLBACK(toggle_automatic), live);
	gtk_box_pack_start(GTK_BOX(actions), live->pause, FALSE, FALSE, 0);
	live->manual = gtk_button_new_with_label(insight_tr("Open manual GDB"));
	gtk_widget_set_name(live->manual, "insight-ai-automatic-manual");
	g_signal_connect(live->manual, "clicked", G_CALLBACK(manual_automatic), live);
	gtk_box_pack_start(GTK_BOX(actions), live->manual, FALSE, FALSE, 0);
	g_signal_connect(panel, "destroy", G_CALLBACK(destroy_automatic), live);
	g_object_set_data_full(G_OBJECT(panel), "live-automation", live, free_automatic_live);
	g_object_set_data(G_OBJECT(a->window), "insight-automatic-live-panel", panel);
	live->timer = g_timeout_add(140, refresh_automatic, live);
	refresh_automatic(live);
	gtk_widget_show_all(panel);
}

/* EN: Freeze a's finished journal, disconnecting controls from the worker.
 * RU: Сохраняет вид завершённого журнала a и отключает управляющие кнопки от потока. */
static void finish_automatic_live(Assistant *a)
{
	GtkWidget *panel = g_object_get_data(G_OBJECT(a->window), "insight-automatic-live-panel");
	LiveAutomation *live = panel ? g_object_get_data(G_OBJECT(panel), "live-automation") : NULL;
	if (live && live->task)
	{
		refresh_automatic(live);
		detach_automatic(live);
		gtk_widget_set_sensitive(live->pause, FALSE);
		gtk_widget_set_sensitive(live->manual, FALSE);
		gtk_label_set_text(GTK_LABEL(live->state), insight_tr("Automatic run ended"));
	}
}
