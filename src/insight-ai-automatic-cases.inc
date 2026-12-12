/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Render outcomes and measured samples for browser and command cases of two saved trials.
 * RU: Показывает результаты и замеры браузерных и командных сценариев двух сохранённых попыток. */

/* EN: Collect case rows from group in record into the matching side of table.
 * RU: Собирает строки сценариев group из record в соответствующую сторону table. */
static void case_side(GHashTable *table, GKeyFile *record, const gchar *group, guint side)
{
	gchar *text = g_key_file_get_string(record, group, "cases", NULL);
	gchar **rows = g_strsplit(text ? text : "", "\n", -1);
	for (guint n = 0; rows[n] && n < 24; n++)
	{
		gchar **fields = g_strsplit(rows[n], "\t", 4);
		if (g_strv_length(fields) == 4 && *fields[1])
		{
			gchar *name = g_strdup_printf("%s · %s", insight_tr(fields[0]), fields[1]);
			gchar **sides = g_hash_table_lookup(table, name);
			if (!sides)
			{
				sides = g_new0(gchar *, 3);
				sides[0] = g_strdup("—");
				sides[1] = g_strdup("—");
				g_hash_table_insert(table, g_strdup(name), sides);
			}
			g_free(sides[side]);
			const gchar *status = !strcmp(fields[2], "0") ? "Passed" :
				!strcmp(fields[2], "124") ? "Timed out" : "Failed";
			sides[side] = *fields[3] ? g_strdup_printf("%s · %s ms", insight_tr(status), fields[3]) :
				g_strdup(insight_tr(status));
			g_free(name);
		}
		g_strfreev(fields);
	}
	g_strfreev(rows);
	g_free(text);
}

/* EN: Put a scenario comparison in box for the two groups in record, when cases have been recorded.
 * RU: Добавляет к box сравнение сценариев двух groups из record, если результаты сохранены. */
static void pair_cases(GtkWidget *box, GKeyFile *record, const gchar **groups)
{
	GHashTable *table = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_strfreev);
	case_side(table, record, groups[0], 0);
	case_side(table, record, groups[1], 1);
	if (g_hash_table_size(table))
	{
		GtkListStore *rows = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
		GList *names = g_list_sort(g_hash_table_get_keys(table), (GCompareFunc)g_strcmp0);
		for (GList *row = names; row; row = row->next)
		{
			gchar **sides = g_hash_table_lookup(table, row->data);
			gtk_list_store_insert_with_values(rows, NULL, -1, 0, row->data, 1, sides[0], 2, sides[1], -1);
		}
		GtkWidget *view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(rows));
		gtk_widget_set_name(view, "insight-ai-trial-case-comparison");
		const gchar *headings[] = {"Scenario", "First revision", "Second revision"};
		for (guint n = 0; n < G_N_ELEMENTS(headings); n++)
			gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view), -1, insight_tr(headings[n]),
				gtk_cell_renderer_text_new(), "text", n, NULL);
		GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
		gtk_widget_set_size_request(scroll, -1, 112);
		gtk_container_add(GTK_CONTAINER(scroll), view);
		gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
		g_list_free(names);
		g_object_unref(rows);
	}
	g_hash_table_unref(table);
}
