/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Export the visible work report with opt-in AI requests and source excerpts.
 * RU: Экспортирует отчёт, при необходимости включая запросы ИИ и фрагменты исходников. */

typedef struct
{
	GString *text;
	gboolean html, requests, source;
} ReportExport;

/* EN: Append an escaped value to out; Markdown table delimiters and HTML are escaped.
 * RU: Добавляет значение в out с экранированием HTML и разделителей таблиц Markdown. */
static void export_value(ReportExport *out, const gchar *value)
{
	gchar *escaped = g_markup_escape_text(value ? value : "", -1);
	for (const gchar *c = escaped; *c; c++)
	{
		if (*c == '\n' || *c == '\r')
			g_string_append(out->text, out->html ? "<br>" : " ");
		else
		{
			if (!out->html && strchr("|\\`*_[]!#", *c))
				g_string_append_c(out->text, '\\');
			g_string_append_c(out->text, *c);
		}
	}
	g_free(escaped);
}

/* EN: Append count cells from values as one row in out, using headings when header is TRUE.
 * RU: Добавляет строку из count ячеек values в out, при header оформляет заголовки. */
static void export_row(ReportExport *out, const gchar *const *values, guint count, gboolean header)
{
	g_string_append(out->text, out->html ? "<tr>" : "|");
	for (guint n = 0; n < count; n++)
	{
		g_string_append(out->text, out->html ? (header ? "<th>" : "<td>") : " ");
		export_value(out, values[n]);
		g_string_append(out->text, out->html ? (header ? "</th>" : "</td>") : " |");
	}
	g_string_append(out->text, out->html ? "</tr>\n" : "\n");
	if (!out->html && header)
	{
		g_string_append_c(out->text, '|');
		for (guint n = 0; n < count; n++)
			g_string_append(out->text, " --- |");
		g_string_append_c(out->text, '\n');
	}
}

/* EN: Start a table in out under title with count column headings from columns.
 * RU: Открывает таблицу в out с заголовком title и count названиями столбцов columns. */
static void export_table(ReportExport *out, const gchar *title, const gchar *const *columns, guint count)
{
	g_string_append(out->text, out->html ? "<h2>" : "\n## ");
	export_value(out, insight_tr(title));
	g_string_append(out->text, out->html ? "</h2><table>\n" : "\n\n");
	export_row(out, columns, count, TRUE);
}

/* EN: Add the dated check results captured in view's report period to out.
 * RU: Добавляет в out результаты проверок за период отчёта view. */
static void export_checks(ReportExport *out, WorkReport *view)
{
	const gchar *columns[] = {insight_tr("Time"), insight_tr("Experiment"), insight_tr("Commit"),
		insight_tr("Command"), insight_tr("Status")};
	export_table(out, "Experiment checks", columns, G_N_ELEMENTS(columns));
	GPtrArray *ids = insight_experiment_records(view->directory, "checks");
	for (guint n = 0; n < ids->len; n++)
	{
		GKeyFile *record = insight_experiment_load(view->directory, "checks", ids->pdata[n]);
		if (!record)
			continue;
		gint64 timestamp = g_key_file_get_int64(record, "run", "time", NULL);
		GDateTime *time = timestamp >= view->first_time && timestamp <= view->last_time ?
			g_date_time_new_from_unix_local(timestamp) : NULL;
		if (time)
		{
			gchar *date = g_date_time_format(time, "%Y-%m-%d %H:%M:%S");
			gchar *branch = g_key_file_get_string(record, "run", "experiment", NULL);
			GKeyFile *metadata = insight_experiment_load(view->directory, "experiment-records", branch);
			gchar *name = metadata ? g_key_file_get_string(metadata, "experiment", "name", NULL) : NULL;
			gchar *command = g_key_file_get_string(record, "run", "command", NULL);
			gchar *commit = g_key_file_get_string(record, "run", "commit", NULL);
			gint status = g_key_file_get_integer(record, "run", "status", NULL);
			const gchar *cells[] = {date, name ? name : branch, commit, command,
				insight_tr(status == 0 ? "Passed" : status < 0 ? "Stopped" : "Failed")};
			export_row(out, cells, G_N_ELEMENTS(cells), FALSE);
			g_free(date);
			g_free(branch);
			g_clear_pointer(&metadata, g_key_file_unref);
			g_free(name);
			g_free(command);
			g_free(commit);
			g_date_time_unref(time);
		}
		g_key_file_unref(record);
	}
	g_ptr_array_unref(ids);
	g_string_append(out->text, out->html ? "</table>\n" : "\n");
}

/* EN: Append a preformatted value to out, preserving line breaks in either format.
 * RU: Добавляет значение в out с сохранением переносов строк в обоих форматах. */
static void export_verbatim(ReportExport *out, const gchar *text)
{
	if (out->html)
	{
		gchar *escaped = g_markup_escape_text(text, -1);
		g_string_append_printf(out->text, "<pre>%s</pre>\n", escaped);
		g_free(escaped);
	}
	else
	{
		gchar **lines = g_strsplit(text, "\n", -1);
		g_string_append_c(out->text, '\n');
		for (guint n = 0; lines[n]; n++)
			g_string_append_printf(out->text, "    %s\n", lines[n]);
		g_string_append_c(out->text, '\n');
		g_strfreev(lines);
	}
}

/* EN: Return up to 400 characters of text around the common byte prefix shared with its peer.
 * RU: Возвращает до 400 символов text вокруг позиции общего префикса длиной prefix байт. */
static gchar *changed_excerpt(const gchar *text, gsize prefix)
{
	const gchar *point = text + MIN(prefix, strlen(text));
	while (point > text && ((guchar)*point & 0xC0) == 0x80)
		point--;
	glong position = g_utf8_pointer_to_offset(text, point);
	glong start = MAX(0, position - 60);
	glong length = g_utf8_strlen(text, -1);
	glong end = MIN(length, start + 400);
	gchar *excerpt = g_utf8_substring(text, start, end);
	gchar *result = g_strconcat(start ? "…\n" : "", excerpt, end < length ? "\n…" : "", NULL);
	g_free(excerpt);
	return result;
}

/* EN: Append opted-in request and before/after excerpts for AI events in view to out.
 * RU: Добавляет в out разрешённые запросы и фрагменты до и после правок ИИ из view. */
static void export_ai_details(ReportExport *out, WorkReport *view)
{
	if (!out->requests && !out->source)
		return;
	g_string_append(out->text, out->html ? "<h2>" : "\n## ");
	export_value(out, insight_tr("AI changes"));
	g_string_append(out->text, out->html ? "</h2>\n" : "\n\n");
	for (guint n = 0; n < view->events->len; n++)
	{
		ReportEvent *event = view->events->pdata[n];
		if (!event->ai)
			continue;
		g_string_append(out->text, out->html ? "<h3>" : "### ");
		export_value(out, event->commit);
		g_string_append(out->text, out->html ? "</h3>\n" : "\n\n");
		if (out->requests)
		{
			GKeyFile *record = insight_ai_changes_git_metadata(view->directory, event->commit);
			gchar *prompt = record ? g_key_file_get_string(record, "change", "request", NULL) : NULL;
			if (prompt)
				export_verbatim(out, prompt);
			g_free(prompt);
			g_clear_pointer(&record, g_key_file_unref);
		}
		for (guint k = 0; out->source && event->files && k < event->files->len; k++)
		{
			ReportEventFile file = g_array_index(event->files, ReportEventFile, k);
			gchar *before_key = g_strdup_printf("before/%u", file.ai_file_index);
			gchar *after_key = g_strdup_printf("after/%u", file.ai_file_index);
			gchar *source[] = {insight_ai_change_git_show(view->directory, event->commit, before_key),
				insight_ai_change_git_show(view->directory, event->commit, after_key)};
			g_free(before_key);
			g_free(after_key);
			gsize prefix = 0;
			while (source[0] && source[1] && source[0][prefix] && source[0][prefix] == source[1][prefix])
				prefix++;
			for (guint side = 0; side < G_N_ELEMENTS(source); side++)
			{
				if (!source[side])
					continue;
				gchar *detail = changed_excerpt(source[side], prefix);
				g_string_append(out->text, out->html ? "<p>" : "");
				export_value(out, file.path);
				g_string_append(out->text, " · ");
				export_value(out, insight_tr(side ? "After" : "Before"));
				g_string_append(out->text, out->html ? "</p>\n" : "\n");
				export_verbatim(out, detail);
				g_free(detail);
				g_free(source[side]);
			}
		}
	}
}

/* EN: Add a self-contained activity chart for view to the HTML output out.
 * RU: Добавляет в HTML out диаграмму активности view без внешних ресурсов. */
static void export_chart(ReportExport *out, WorkReport *view)
{
	if (!out->html || !view->rows->len)
		return;
	guint maximum = 1;
	for (guint n = 0; n < view->rows->len; n++)
	{
		ReportDay *day = view->rows->pdata[n];
		for (guint s = 0; s < SERIES_COUNT; s++)
			maximum = MAX(maximum, day->counts[s]);
	}
	g_string_append(out->text, "<figure style=\"margin:1em 0\"><figcaption>");
	export_value(out, insight_tr("Daily overview"));
	g_string_append(out->text, "</figcaption>\n");
	for (guint n = 0; n < view->rows->len; n++)
	{
		ReportDay *day = view->rows->pdata[n];
		g_string_append(out->text, "<div><b>");
		export_value(out, day->date);
		g_string_append(out->text, "</b> ");
		for (guint s = 0; s < SERIES_COUNT; s++)
		{
			g_string_append(out->text, "<label style=\"display:inline-block;margin:.4em\">");
			export_value(out, insight_tr(series_names[s]));
			g_string_append_printf(out->text, " <meter max=\"%u\" value=\"%u\">%u</meter> %u</label>",
				maximum, day->counts[s], day->counts[s], day->counts[s]);
		}
		g_string_append(out->text, "</div>\n");
	}
	g_string_append(out->text, "</figure>\n");
}

/* EN: Write view's report into out, using the current report snapshot and export options.
 * RU: Записывает отчёт view в out из текущего снимка с выбранными параметрами экспорта. */
static void export_report(ReportExport *out, WorkReport *view)
{
	if (out->html)
		g_string_append(out->text, "<!doctype html><meta charset=\"utf-8\"><title>Geany Insight</title>"
			"<style>body{font:16px system-ui;margin:2em}table{border-collapse:collapse}"
			"td,th{border:1px solid #999;padding:.4em;text-align:left;overflow-wrap:anywhere}</style><h1>");
	else
		g_string_append(out->text, "# ");
	export_value(out, insight_tr("Project work report"));
	g_string_append(out->text, out->html ? "</h1><p>" : "\n\n");
	export_value(out, view->range);
	g_string_append(out->text, out->html ? "</p><p>" : "\n\n");
	export_value(out, gtk_label_get_text(GTK_LABEL(view->status)));
	g_string_append(out->text, out->html ? "</p>\n" : "\n");
	const gchar *daily[] = {insight_tr("Date"), insight_tr(series_names[0]), insight_tr(series_names[1]),
		insight_tr(series_names[2]), insight_tr(series_names[3])};
	export_table(out, "Daily overview", daily, G_N_ELEMENTS(daily));
	for (guint n = 0; n < view->rows->len; n++)
	{
		ReportDay *day = view->rows->pdata[n];
		gchar values[SERIES_COUNT][16];
		for (guint s = 0; s < SERIES_COUNT; s++)
			g_snprintf(values[s], sizeof values[s], "%u", day->counts[s]);
		const gchar *cells[] = {day->date, values[0], values[1], values[2], values[3]};
		export_row(out, cells, G_N_ELEMENTS(cells), FALSE);
	}
	g_string_append(out->text, out->html ? "</table>\n" : "\n");
	export_chart(out, view);
	const gchar *journal[] = {insight_tr("Date"), insight_tr("Commit"), insight_tr("Type"), insight_tr("Files")};
	export_table(out, "Activity journal", journal, G_N_ELEMENTS(journal));
	for (guint n = 0; n < view->events->len; n++)
	{
		ReportEvent *event = view->events->pdata[n];
		GString *paths = g_string_new(NULL);
		for (guint k = 0; event->files && k < event->files->len; k++)
		{
			ReportEventFile file = g_array_index(event->files, ReportEventFile, k);
			g_string_append_printf(paths, "%s%s", k ? ", " : "", file.path);
		}
		const gchar *cells[] = {event->day->date, event->commit,
			insight_tr(event->ai ? "AI changes" : "Project files"), paths->str};
		export_row(out, cells, G_N_ELEMENTS(cells), FALSE);
		g_string_free(paths, TRUE);
	}
	g_string_append(out->text, out->html ? "</table>\n" : "\n");
	export_checks(out, view);
	export_ai_details(out, view);
}

/* EN: Update the extension of the save name in data when button selects HTML or Markdown.
 * RU: Меняет расширение имени в data при переключении button между HTML и Markdown. */
static void export_format_changed(GtkToggleButton *button, gpointer data)
{
	GtkFileChooser *chooser = data;
	gchar *name = gtk_file_chooser_get_current_name(chooser);
	if (!name)
		name = g_strdup("work-report");
	gsize length = strlen(name);
	if (g_str_has_suffix(name, ".md"))
		name[length - 3] = '\0';
	else if (g_str_has_suffix(name, ".html"))
		name[length - 5] = '\0';
	gchar *updated = g_strconcat(name, gtk_toggle_button_get_active(button) ? ".html" : ".md", NULL);
	gtk_file_chooser_set_current_name(chooser, updated);
	g_free(updated);
	g_free(name);
}

/* EN: Export the report in data after button opens the save and content options.
 * RU: Экспортирует отчёт data после выбора пути и содержимого по кнопке button. */
static void save_report(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	WorkReport *view = data;
	GtkWidget *dialog = gtk_file_chooser_dialog_new(insight_tr("Export work report…"),
		GTK_WINDOW(view->window), GTK_FILE_CHOOSER_ACTION_SAVE, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Save"), GTK_RESPONSE_ACCEPT, NULL);
	g_object_ref(view->window);
	gtk_window_set_destroy_with_parent(GTK_WINDOW(dialog), TRUE);
	GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
	gtk_widget_set_name(dialog, "insight-work-report-export-dialog");
	gtk_file_chooser_set_do_overwrite_confirmation(chooser, TRUE);
	gtk_file_chooser_set_current_name(chooser, "work-report.md");
	GtkWidget *options = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	GtkWidget *format = gtk_check_button_new_with_label(insight_tr("Export as HTML"));
	GtkWidget *requests = gtk_check_button_new_with_label(insight_tr("Include original AI requests"));
	GtkWidget *source = gtk_check_button_new_with_label(insight_tr("Include AI source excerpts"));
	gtk_widget_set_name(format, "insight-work-report-export-html");
	gtk_widget_set_name(requests, "insight-work-report-export-requests");
	gtk_widget_set_name(source, "insight-work-report-export-source");
	g_signal_connect(format, "toggled", G_CALLBACK(export_format_changed), chooser);
	gtk_container_add(GTK_CONTAINER(options), format);
	gtk_container_add(GTK_CONTAINER(options), requests);
	gtk_container_add(GTK_CONTAINER(options), source);
	gtk_file_chooser_set_extra_widget(chooser, options);
	gtk_widget_show_all(options);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT && !view->closed)
	{
		ReportExport out = {g_string_new(NULL), gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(format)),
			gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(requests)),
			gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(source))};
		GFile *file = gtk_file_chooser_get_file(chooser);
		GError *error = NULL;
		export_report(&out, view);
		if (!g_file_replace_contents(file, out.text->str, out.text->len, NULL, FALSE,
			G_FILE_CREATE_NONE, NULL, NULL, &error))
			ui_set_statusbar(TRUE, "%s", error->message);
		else
			ui_set_statusbar(FALSE, "%s", insight_tr("Work report exported."));
		g_clear_error(&error);
		g_object_unref(file);
		g_string_free(out.text, TRUE);
	}
	gtk_widget_destroy(dialog);
	g_object_unref(view->window);
}
