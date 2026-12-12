/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Open source locations from debugger evidence at the exact saved commit.
 * RU: Открывает строки из отладочных наблюдений на точном сохранённом коммите. */
#include "geany.h"
#include "insight-ai-language-debug.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include "ui_utils.h"

typedef struct
{
	GtkWindow *parent;
	GtkComboBoxText *locations;
	gchar *directory, *commit;
} DebugSources;

/* EN: Release revisions and path owned by data.
 * RU: Освобождает коммит и путь, принадлежащие data. */
static void free_sources(gpointer data)
{
	DebugSources *sources = data;
	g_free(sources->directory);
	g_free(sources->commit);
	g_free(sources);
}

/* EN: Display line of path from commit in Git directory under parent.
 * RU: Показывает line файла path из commit репозитория directory под окном parent. */
void insight_ai_debug_source_show(GtkWindow *parent, const gchar *directory, const gchar *commit,
	const gchar *path, guint line)
{
	if (!directory || !insight_private_git_object_id(commit) || !insight_ai_language_relative(path, FALSE) || !line)
		return;
	gchar *entry = g_strconcat("files/", path, NULL);
	gchar *code = insight_ai_change_git_show(directory, commit, entry);
	if (code)
	{
		gchar *title = g_strdup_printf("%.12s · %s:%u", commit, path, line);
		GtkWidget *dialog = gtk_dialog_new_with_buttons(title, parent,
			GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_MODAL, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
		gtk_window_set_default_size(GTK_WINDOW(dialog), 840, 500);
		gtk_widget_set_name(dialog, "insight-ai-debug-source");
		GtkWidget *view = gtk_text_view_new();
		gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
		gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
		GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
		gtk_text_buffer_set_text(buffer, code, -1);
		GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
		gtk_container_add(GTK_CONTAINER(scroll), view);
		gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), scroll, TRUE, TRUE, 0);
		GtkTextIter start, end;
		gtk_text_buffer_get_iter_at_line(buffer, &start, MIN(line, (guint)gtk_text_buffer_get_line_count(buffer)) - 1);
		end = start;
		gtk_text_iter_forward_to_line_end(&end);
		gtk_text_buffer_select_range(buffer, &start, &end);
		gtk_widget_show_all(dialog);
		gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(view), gtk_text_buffer_get_insert(buffer), 0.1, TRUE, 0, 0.4);
		gtk_dialog_run(GTK_DIALOG(dialog));
		gtk_widget_destroy(dialog);
		g_free(title);
	}
	else
		ui_set_statusbar(TRUE, "%s", insight_tr("The committed source is unavailable."));
	g_free(code);
	g_free(entry);
}

/* EN: Open data's selected location in its immutable source. button is unused.
 * RU: Открывает выбранную строку data в сохранённом исходнике. button не используется. */
static void open_location(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
	DebugSources *sources = data;
	const gchar *item = gtk_combo_box_get_active_id(GTK_COMBO_BOX(sources->locations));
	if (item)
	{
		gchar **fields = g_strsplit(item, "\t", 2);
		if (fields[1])
			insight_ai_debug_source_show(sources->parent, sources->directory, sources->commit,
				fields[0], (guint)g_ascii_strtoull(fields[1], NULL, 10));
		g_strfreev(fields);
	}
}

/* EN: Create an initially hidden source picker for parent and private Git directory.
 * RU: Создаёт изначально скрытый выбор исходника для parent и закрытого Git directory. */
GtkWidget *insight_ai_debug_sources(GtkWindow *parent, const gchar *directory)
{
	DebugSources *sources = g_new0(DebugSources, 1);
	sources->parent = parent;
	sources->directory = g_strdup(directory);
	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_widget_set_no_show_all(bar, TRUE);
	sources->locations = GTK_COMBO_BOX_TEXT(gtk_combo_box_text_new());
	gtk_widget_show(GTK_WIDGET(sources->locations));
	gtk_widget_set_name(GTK_WIDGET(sources->locations), "insight-ai-debug-locations");
	gtk_box_pack_start(GTK_BOX(bar), GTK_WIDGET(sources->locations), TRUE, TRUE, 0);
	GtkWidget *open = gtk_button_new_with_label(insight_tr("Open recorded source"));
	gtk_widget_set_name(open, "insight-ai-debug-open-location");
	gtk_widget_show(open);
	gtk_box_pack_start(GTK_BOX(bar), open, FALSE, FALSE, 0);
	g_object_set_data_full(G_OBJECT(bar), "debug-sources", sources, free_sources);
	g_signal_connect(open, "clicked", G_CALLBACK(open_location), sources);
	return bar;
}

/* EN: Replace bar's entries with validated source markers from output, pinned to commit.
 * RU: Заменяет записи bar проверенными метками из output и привязывает их к commit. */
void insight_ai_debug_sources_update(GtkWidget *bar, const gchar *commit, const gchar *output)
{
	DebugSources *sources = g_object_get_data(G_OBJECT(bar), "debug-sources");
	g_free(sources->commit);
	sources->commit = g_strdup(commit);
	gtk_combo_box_text_remove_all(sources->locations);
	gchar **rows = g_strsplit(output ? output : "", "\n", -1);
	GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
	for (guint n = 0; rows[n] && g_hash_table_size(seen) < 60; n++)
	{
		if (!g_str_has_prefix(rows[n], "SOURCE\t") || g_hash_table_contains(seen, rows[n]))
			continue;
		gchar **fields = g_strsplit(rows[n] + 7, "\t", 2);
		gchar *end = NULL;
		gint64 line = fields[1] ? g_ascii_strtoll(fields[1], &end, 10) : 0;
		if (line > 0 && line <= 2000000 && !*end && insight_ai_language_relative(fields[0], FALSE))
		{
			gchar *label = g_strdup_printf("%s:%s", fields[0], fields[1]);
			gtk_combo_box_text_append(sources->locations, rows[n] + 7, label);
			g_hash_table_add(seen, rows[n]);
			g_free(label);
		}
		g_strfreev(fields);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(sources->locations), 0);
	gtk_widget_set_visible(bar, insight_private_git_object_id(commit) && g_hash_table_size(seen) > 0);
	g_hash_table_unref(seen);
	g_strfreev(rows);
}
