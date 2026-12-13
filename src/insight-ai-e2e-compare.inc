/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Compare ordered trace rows by case and repetition, keeping original source labels.
 * RU: Сопоставляет события по сценарию и повтору, сохраняя исходные ссылки. */

static gchar *load_report(const gchar *filename);

typedef struct
{
	gchar *signature, *location;
} TraceEvent;

/* EN: Release the stored event fields in data.
 * RU: Освобождает поля события из data. */
static void free_trace_event(gpointer data)
{
	TraceEvent *event = data;
	g_free(event->signature);
	g_free(event->location);
	g_free(event);
}

/* EN: Group events from rows by case and repetition, ignoring request IDs and wall-clock offsets.
 * RU: Группирует события rows по сценарию и повтору без ID запроса и смещения времени. */
static GHashTable *trace_sequences(GtkTreeModel *rows)
{
	GHashTable *groups = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_ptr_array_unref);
	GtkTreeIter row;
	const gchar *kinds[] = {"API", "BROWSER", "CASE", "DATABASE", "INVARIANT", "RECEIVER", "SERVER", "TRANSPORT", "WORKER", NULL};
	for (gboolean have = gtk_tree_model_get_iter_first(rows, &row); have; have = gtk_tree_model_iter_next(rows, &row))
	{
		gchar *kind, *name, *run, *result, *source, *details;
		guint line;
		gtk_tree_model_get(rows, &row, KIND, &kind, CASE, &name, RUN, &run, RESULT, &result,
			SOURCE, &source, LINE, &line, DETAILS, &details, -1);
		if (g_strv_contains(kinds, kind))
		{
			gchar *key = g_strdup_printf("%s · %s", name, run);
			GPtrArray *events = g_hash_table_lookup(groups, key);
			if (!events)
			{
				events = g_ptr_array_new_with_free_func(free_trace_event);
				g_hash_table_insert(groups, g_strdup(key), events);
			}
			TraceEvent *event = g_new0(TraceEvent, 1);
			event->signature = g_strdup_printf("%s · %s · %s", kind, result, details);
			event->location = line ? g_strdup_printf("%s:%u", source, line) : g_strdup("");
			g_ptr_array_add(events, event);
			g_free(key);
		}
		g_free(kind);
		g_free(name);
		g_free(run);
		g_free(result);
		g_free(source);
		g_free(details);
	}
	return groups;
}

/* EN: Append the first divergence in case_label to out with both source locations where available.
 * RU: Добавляет в out первое расхождение case_label с расположением обоих событий, если оно известно. */
static void append_trace_difference(GString *out, const gchar *case_label, GPtrArray *left, GPtrArray *right)
{
	guint before = left ? left->len : 0, after = right ? right->len : 0;
	for (guint n = 0; n < MAX(before, after); n++)
	{
		TraceEvent *a = n < before ? left->pdata[n] : NULL;
		TraceEvent *b = n < after ? right->pdata[n] : NULL;
		if (a && b && !strcmp(a->signature, b->signature))
			continue;
		g_string_append_printf(out, "%s · %s %u\n− %s %s\n+ %s %s\n\n",
			case_label, insight_tr("First difference"), n + 1,
			a ? a->signature : "—", a ? a->location : "",
			b ? b->signature : "—", b ? b->location : "");
		break;
	}
}

/* EN: Choose another portable report and show the earliest difference in each case beside its source labels.
 * RU: Выбирает второй переносимый отчёт и показывает первое расхождение каждого сценария с путями. */
static void compare_trace(GtkWidget *parent, GtkTreeModel *current)
{
	GtkWidget *chooser = gtk_file_chooser_dialog_new(insight_tr("Compare with another trace…"), GTK_WINDOW(parent),
		GTK_FILE_CHOOSER_ACTION_OPEN, insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Open"), GTK_RESPONSE_ACCEPT, NULL);
	gchar *filename = gtk_dialog_run(GTK_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT ?
		gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser)) : NULL;
	gtk_widget_destroy(chooser);
	if (!filename)
		return;
	gchar *text = load_report(filename), *header = NULL;
	GtkListStore *other = text ? read_trace(text, TRUE, &header) : NULL;
	g_free(filename);
	g_free(text);
	g_free(header);
	if (!other)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Choose a complete end-to-end report."));
		return;
	}

	GHashTable *left = trace_sequences(current), *right = trace_sequences(GTK_TREE_MODEL(other));
	GString *differences = g_string_new(NULL);
	for (guint side = 0; side < 2; side++)
	{
		GList *keys = g_hash_table_get_keys(side ? right : left);
		keys = g_list_sort(keys, (GCompareFunc)g_strcmp0);
		for (GList *entry = keys; entry; entry = entry->next)
			if (!side || !g_hash_table_contains(left, entry->data))
				append_trace_difference(differences, entry->data,
					g_hash_table_lookup(left, entry->data), g_hash_table_lookup(right, entry->data));
		g_list_free(keys);
	}
	g_hash_table_unref(left);
	g_hash_table_unref(right);
	g_object_unref(other);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Trace comparison"), GTK_WINDOW(parent),
		GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_window_set_default_size(GTK_WINDOW(dialog), 900, 520);
	GtkWidget *view = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)),
		differences->len ? differences->str : insight_tr("The recorded events match."), -1);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), scroll, TRUE, TRUE, 0);
	gtk_widget_show_all(dialog);
	gtk_dialog_run(GTK_DIALOG(dialog));
	gtk_widget_destroy(dialog);
	g_string_free(differences, TRUE);
}
