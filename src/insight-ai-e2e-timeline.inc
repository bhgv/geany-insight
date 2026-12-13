/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Draw the selected repetition's timeline and keep plotted events linked to the trace table.
 * RU: Рисует шкалу выбранного повтора и связывает события с таблицей трассы. */

typedef struct
{
	guint index, lane, elapsed;
	gboolean fail;
} TimelinePoint;

static const gchar *timeline_labels[] = {"Browser", "Server", "Worker", "Receiver", "Database", "Checks"};

/* EN: Map a report event kind to its timeline lane.
 * RU: Выбирает дорожку на шкале по типу события kind. */
static guint timeline_lane(const gchar *kind)
{
	const gchar *kinds[] = {"BROWSER", "SERVER", "WORKER", "RECEIVER", "DATABASE"};
	for (guint n = 0; n < G_N_ELEMENTS(kinds); n++)
		if (!g_strcmp0(kind, kinds[n]))
			return n;
	if (!g_strcmp0(kind, "RACE") || !g_strcmp0(kind, "DELIVERY"))
		return 2;
	return G_N_ELEMENTS(kinds);
}

/* EN: Collect plotted rows for the selected case and repetition in view, returning the time range in duration.
 * RU: Собирает видимые точки выбранного сценария и повтора view, записывая диапазон времени в duration. */
static GArray *timeline_points(TraceView *view, guint *duration)
{
	GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(view->table));
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view->table));
	GtkTreeIter row;
	gchar *name = NULL, *run = NULL;
	*duration = 1;
	if (gtk_tree_selection_get_selected(selection, NULL, &row) || gtk_tree_model_get_iter_first(model, &row))
		gtk_tree_model_get(model, &row, CASE, &name, RUN, &run, -1);

	GArray *points = g_array_new(FALSE, FALSE, sizeof(TimelinePoint));
	guint index = 0;
	for (gboolean have = gtk_tree_model_get_iter_first(model, &row); have; have = gtk_tree_model_iter_next(model, &row))
	{
		gchar *group, *repeat, *kind, *answer, *elapsed;
		gtk_tree_model_get(model, &row, CASE, &group, RUN, &repeat, KIND, &kind, RESULT, &answer, ELAPSED, &elapsed, -1);
		gchar *end = NULL;
		guint64 time = g_ascii_strtoull(elapsed, &end, 10);
		if (!g_strcmp0(name, group) && !g_strcmp0(run, repeat) && end != elapsed && !*end && time <= 1800000)
		{
			TimelinePoint point = {index, timeline_lane(kind), (guint)time,
				!g_strcmp0(answer, "fail") || (!g_strcmp0(answer, "1") && !g_strcmp0(kind, "CASE"))};
			g_array_append_val(points, point);
			*duration = MAX(*duration, point.elapsed);
		}
		index++;
		g_free(group);
		g_free(repeat);
		g_free(kind);
		g_free(answer);
		g_free(elapsed);
	}
	g_free(name);
	g_free(run);
	return points;
}

/* EN: Compute the x position for time in duration, leaving the left lane label clear.
 * RU: Вычисляет координату времени time на шкале duration, оставляя место для подписи. */
static gdouble timeline_x(GtkWidget *area, guint time, guint duration)
{
	return 104 + MAX(1, gtk_widget_get_allocated_width(area) - 128) * (time / (gdouble)duration);
}

/* EN: Render view events on area with red markers for assertion failures and theme text for labels.
 * RU: Рисует события view на area, выделяя сбои красным и используя цвет текста текущей темы. */
static gboolean timeline_draw(GtkWidget *area, cairo_t *cr, gpointer data)
{
	guint duration;
	GArray *points = timeline_points(data, &duration);
	GtkStyleContext *style = gtk_widget_get_style_context(area);
	GdkRGBA foreground;
	gtk_style_context_get_color(style, GTK_STATE_FLAG_NORMAL, &foreground);
	gdk_cairo_set_source_rgba(cr, &foreground);
	cairo_set_font_size(cr, 12);
	for (guint n = 0; n < G_N_ELEMENTS(timeline_labels); n++)
	{
		gdouble y = 18 + n * 25;
		cairo_move_to(cr, 8, y + 4);
		cairo_show_text(cr, insight_tr(timeline_labels[n]));
		cairo_set_source_rgba(cr, foreground.red, foreground.green, foreground.blue, 0.26);
		cairo_move_to(cr, timeline_x(area, 0, duration), y);
		cairo_line_to(cr, timeline_x(area, duration, duration), y);
		cairo_stroke(cr);
		gdk_cairo_set_source_rgba(cr, &foreground);
	}
	for (guint n = 0; n < points->len; n++)
	{
		const TimelinePoint *point = &g_array_index(points, TimelinePoint, n);
		cairo_set_source_rgb(cr, point->fail ? 0.84 : 0.13, point->fail ? 0.19 : 0.53, point->fail ? 0.18 : 0.84);
		cairo_arc(cr, timeline_x(area, point->elapsed, duration), 18 + point->lane * 25, point->fail ? 6 : 4, 0, G_PI * 2);
		cairo_fill(cr);
	}
	gdk_cairo_set_source_rgba(cr, &foreground);
	cairo_move_to(cr, 104, 170);
	gchar *label = g_strdup_printf("0 – %u ms", duration);
	cairo_show_text(cr, label);
	g_free(label);
	g_array_unref(points);
	return FALSE;
}

/* EN: Select the trace point nearest event on area; a second click opens its recorded source.
 * RU: Выбирает точку рядом с event на area. Двойной щелчок открывает сохранённый исходник. */
static gboolean timeline_click(GtkWidget *area, GdkEventButton *event, gpointer data)
{
	TraceView *view = data;
	guint duration;
	GArray *points = timeline_points(view, &duration);
	gdouble distance = 144;
	gint row = -1;
	for (guint n = 0; n < points->len; n++)
	{
		const TimelinePoint *point = &g_array_index(points, TimelinePoint, n);
		gdouble dx = event->x - timeline_x(area, point->elapsed, duration), dy = event->y - (18 + point->lane * 25);
		if (dx * dx + dy * dy < distance)
		{
			row = point->index;
			distance = dx * dx + dy * dy;
		}
	}
	g_array_unref(points);
	if (row < 0 || event->button != 1)
		return FALSE;
	GtkTreePath *path = gtk_tree_path_new_from_indices(row, -1);
	gtk_tree_view_set_cursor(GTK_TREE_VIEW(view->table), path, NULL, FALSE);
	gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(view->table), path, NULL, FALSE, 0, 0);
	gtk_tree_path_free(path);
	if (event->type == GDK_2BUTTON_PRESS)
		open_source(view);
	return TRUE;
}
