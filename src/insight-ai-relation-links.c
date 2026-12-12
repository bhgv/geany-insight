/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Publishes source links and verifies their captured text before navigating.
 * RU: Показывает ссылки на исходники и сверяет захваченный текст при переходе. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "editor.h"
#include "insight-ai-drafts.h"
#include "insight-ai-relation-links.h"
#include "insight-i18n.h"
#include "project.h"
#include "sciwrappers.h"
#include <string.h>

enum { CHECKPOINT_INTERVAL = 64, MAX_LINK_LINE = 4096, MAX_NAVIGATION_BYTES = 2 * 1024 * 1024 };

typedef struct
{
	gchar *path;
	gchar *snapshot;
	gulong line;
	gsize column;
	gsize begin, end;
	gint start_offset, end_offset;
} SourceLink;

typedef struct
{
	GtkLabel *status;
	GtkTextTag *style;
	GPtrArray *links;
	gchar *project, *root;
} LinkView;

/* EN: Release the source destination in data.
 * RU: Освобождает адрес исходника из data. */
static void free_link(gpointer data)
{
	SourceLink *link = data;
	g_free(link->path);
	g_free(link->snapshot);
	g_free(link);
}

/* EN: Allocate an owned report with heading and an empty destination list.
 * RU: Создаёт отчёт с heading и пустым списком адресов. */
InsightAiRelationReport *insight_ai_relation_report_new(const gchar *heading)
{
	InsightAiRelationReport *report = g_new0(InsightAiRelationReport, 1);
	report->text = g_string_new(heading);
	report->links = g_ptr_array_new_with_free_func(free_link);
	return report;
}

/* EN: Release report, its text and its destination list.
 * RU: Освобождает report, его текст и список адресов. */
void insight_ai_relation_report_free(InsightAiRelationReport *report)
{
	g_string_free(report->text, TRUE);
	g_ptr_array_unref(report->links);
	g_free(report);
}

/* EN: Return the first byte after the line break at end (either LF, CRLF or CR).
 * RU: Возвращает первый байт после перевода строки в end (LF, CRLF или CR). */
static const gchar *next_line(const gchar *end)
{
	return end + (*end == '\r' && end[1] == '\n' ? 2 : 1);
}

/* EN: Build offsets for every CHECKPOINT_INTERVAL-th line of source.
 * RU: Собирает смещения через CHECKPOINT_INTERVAL строк текста source. */
static GArray *line_checkpoints(const gchar *source)
{
	GArray *points = g_array_new(FALSE, FALSE, sizeof(gsize));
	const gchar *start = source;
	gulong index = 0;
	for (;;)
	{
		if (index % CHECKPOINT_INTERVAL == 0)
		{
			gsize byte = start - source;
			g_array_append_val(points, byte);
		}
		const gchar *end = strpbrk(start, "\r\n");
		if (!end)
			return points;
		start = next_line(end);
		index++;
	}
}

/* EN: Copy line from the immutable source using points, or return NULL for missing or long lines.
 * RU: Копирует строку line из снимка source с помощью points либо возвращает NULL. */
static gchar *snapshot_line(const gchar *source, GArray *points, gulong line)
{
	gulong block = (line - 1) / CHECKPOINT_INTERVAL;
	if (block >= points->len)
		return NULL;
	const gchar *start = source + g_array_index(points, gsize, block);
	for (gulong n = 0; n < (line - 1) % CHECKPOINT_INTERVAL; n++)
	{
		const gchar *end = strpbrk(start, "\r\n");
		if (!end)
			return NULL;
		start = next_line(end);
	}
	gsize length = strcspn(start, "\r\n");
	return length && length <= MAX_LINK_LINE ? g_strndup(start, length) : NULL;
}

/* EN: Append path and line to report and link them to the snapshot in source using cached checkpoints.
 * column is a zero-based byte offset. Missing snapshot locations remain plain text.
 * RU: Добавляет path и line в report со ссылкой на снимок source через checkpoints.
 * column задаёт байтовое смещение от нуля. Без снимка остаётся обычный текст. */
void insight_ai_relation_append_location(InsightAiRelationReport *report, const gchar *path,
	const gchar *source, GArray **checkpoints, gulong line, gsize column)
{
	gsize start = report->text->len;
	g_string_append_printf(report->text, "%s:%lu", path, line);
	if (!source || !line)
		return;
	if (!*checkpoints)
		*checkpoints = line_checkpoints(source);
	gchar *snapshot = snapshot_line(source, *checkpoints, line);
	if (!snapshot)
		return;
	SourceLink *link = g_new0(SourceLink, 1);
	link->path = g_strdup(path);
	link->snapshot = snapshot;
	link->line = line;
	link->column = column;
	link->begin = start;
	link->end = report->text->len;
	g_ptr_array_add(report->links, link);
}

/* EN: Release view state from data and all owned source links.
 * RU: Освобождает состояние вида из data и все ссылки на исходники. */
static void link_view_free(gpointer data)
{
	LinkView *state = data;
	g_clear_pointer(&state->links, g_ptr_array_unref);
	g_object_unref(state->status);
	g_free(state->project);
	g_free(state->root);
	g_free(state);
}

/* EN: Return the destination at offset in state, if the offset is inside a link.
 * RU: Возвращает адрес в offset из state, если смещение находится внутри ссылки. */
static const SourceLink *find_link(const LinkView *state, gint offset)
{
	for (guint n = 0; state->links && n < state->links->len; n++)
	{
		const SourceLink *link = g_ptr_array_index(state->links, n);
		if (offset < link->start_offset)
			break;
		if (offset < link->end_offset)
			return link;
	}
	return NULL;
}

/* EN: Select link's exact line in sci or relocate its unique unchanged text. Return -1 if stale or ambiguous.
 * RU: Ищет строку link в sci либо её единственное неизменившееся местоположение. При сомнении возвращает -1. */
static gint locate_source_line(ScintillaObject *sci, const SourceLink *link)
{
	gsize length = strlen(link->snapshot);
	gint count = sci_get_line_count(sci);
	if (link->line <= (gulong)count)
	{
		gint original = (gint)link->line - 1;
		gint start = sci_get_position_from_line(sci, original);
		gint end = sci_get_line_end_position(sci, original);
		if (end - start == (gint)length)
		{
			gchar *text = sci_get_contents_range(sci, start, end);
			gboolean exact = !strcmp(text, link->snapshot);
			g_free(text);
			if (exact)
				return original;
		}
	}
	gint size = sci_get_length(sci);
	if (size <= 0 || size > MAX_NAVIGATION_BYTES)
		return -1;
	gchar *text = sci_get_contents(sci, size + 1);
	const gchar *start = text;
	gint found = -1;
	for (gint line = 0; line < count; line++)
	{
		gsize line_length = strcspn(start, "\r\n");
		if (line_length == length && !memcmp(start, link->snapshot, length))
		{
			if (found >= 0)
			{
				found = -1;
				break;
			}
			found = line;
		}
		if (!start[line_length])
			break;
		start = next_line(start + line_length);
	}
	g_free(text);
	return found;
}

/* EN: Check whether state still refers to the same project and base folder.
 * RU: Проверяет, относится ли state к тому же проекту и корневой папке. */
static gboolean current_project(const LinkView *state)
{
	if (!state->project)
		return TRUE;
	gchar *root = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && !g_strcmp0(state->project, app->project->file_name) &&
		!g_strcmp0(state->root, root);
	g_free(root);
	return same;
}

/* EN: Navigate to link in the editor, showing an error in state's report if its source cannot be verified.
 * RU: Переходит к link и показывает ошибку в отчёте state, если исходник нельзя подтвердить. */
static void open_link(LinkView *state, const SourceLink *link)
{
	if (!current_project(state))
	{
		gtk_label_set_text(state->status, insight_tr("The project changed. Start a new source analysis."));
		return;
	}
	gchar *native = g_filename_from_utf8(link->path, -1, NULL, NULL, NULL);
	GeanyDocument *doc = document_find_by_filename(link->path);
	if (!doc && native)
	{
		GFile *file = g_file_new_for_path(native);
		if (insight_ai_drafts_project_has(link->path) ||
			g_file_query_file_type(file, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) == G_FILE_TYPE_REGULAR)
			doc = document_open_file(native, FALSE, NULL, NULL);
		g_object_unref(file);
	}
	g_free(native);
	if (!DOC_VALID(doc))
	{
		gtk_label_set_text(state->status, insight_tr("The linked source is unavailable."));
		return;
	}
	ScintillaObject *sci = doc->editor->sci;
	gint line = locate_source_line(sci, link);
	if (line < 0)
	{
		gtk_label_set_text(state->status, insight_tr("The linked source line changed. Analyze again before navigating."));
		return;
	}
	gint beginning = sci_get_position_from_line(sci, line);
	gint end = sci_get_line_end_position(sci, line);
	document_show_tab(doc);
	editor_goto_pos(doc->editor, beginning + (gint)MIN(link->column, (gsize)(end - beginning)), TRUE);
	gtk_label_set_text(state->status, "");
}

/* EN: Activate a report link at offset in state. Keep its snapshot alive during document opening.
 * RU: Открывает ссылку по offset в state, сохраняя снимок до завершения открытия документа. */
static gboolean activate_offset(LinkView *state, gint offset)
{
	const SourceLink *link = find_link(state, offset);
	if (!link)
		return FALSE;
	GPtrArray *links = g_ptr_array_ref(state->links);
	open_link(state, link);
	g_ptr_array_unref(links);
	return TRUE;
}

/* EN: Open the clicked location in view on a left-button release. data is the link view state.
 * RU: Открывает адрес из view при отпускании левой кнопки. data хранит состояние ссылок. */
static gboolean release_link(GtkTextView *view, GdkEventButton *event, gpointer data)
{
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
	if (event->button != 1 || gtk_text_buffer_get_has_selection(buffer))
		return FALSE;
	GtkTextWindowType type = gtk_text_view_get_window_type(view, event->window);
	if (type != GTK_TEXT_WINDOW_TEXT)
		return FALSE;
	GtkTextIter iter;
	gint x, y;
	gtk_text_view_window_to_buffer_coords(view, type, (gint)event->x, (gint)event->y, &x, &y);
	if (!gtk_text_view_get_iter_at_location(view, &iter, x, y))
		return FALSE;
	return activate_offset(data, gtk_text_iter_get_offset(&iter));
}

/* EN: Open the location under view's caret on Enter. data is the link view state.
 * RU: Открывает адрес под курсором view по Enter. data хранит состояние ссылок. */
static gboolean key_link(GtkTextView *view, GdkEventKey *event, gpointer data)
{
	if (event->keyval != GDK_KEY_Return && event->keyval != GDK_KEY_KP_Enter)
		return FALSE;
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
	GtkTextIter caret;
	gtk_text_buffer_get_iter_at_mark(buffer, &caret, gtk_text_buffer_get_insert(buffer));
	return activate_offset(data, gtk_text_iter_get_offset(&caret));
}

/* EN: Install report navigation on view, reporting errors via status within project and root when set.
 * RU: Подключает к view переходы в пределах project и root и выводит ошибки в status. */
void insight_ai_relation_view_bind(GtkTextView *view, GtkLabel *status,
	const gchar *project, const gchar *root)
{
	LinkView *state = g_new0(LinkView, 1);
	state->status = g_object_ref(status);
	state->project = g_strdup(project);
	state->root = g_strdup(root);
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
	GdkRGBA color;
	gboolean themed = gtk_style_context_lookup_color(gtk_widget_get_style_context(GTK_WIDGET(view)),
		"link_color", &color);
	state->style = gtk_text_buffer_create_tag(buffer, "insight-ai-source-location",
		"underline", PANGO_UNDERLINE_SINGLE, NULL);
	if (themed)
		g_object_set(state->style, "foreground-rgba", &color, NULL);
	g_object_set_data_full(G_OBJECT(view), "insight-ai-source-links", state, link_view_free);
	g_signal_connect(view, "button-release-event", G_CALLBACK(release_link), state);
	g_signal_connect(view, "key-press-event", G_CALLBACK(key_link), state);
}

/* EN: Display report in view and style the ranges of its source links.
 * RU: Показывает report в view и выделяет диапазоны ссылок. */
void insight_ai_relation_view_report(GtkTextView *view, const InsightAiRelationReport *report)
{
	LinkView *state = g_object_get_data(G_OBJECT(view), "insight-ai-source-links");
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
	g_clear_pointer(&state->links, g_ptr_array_unref);
	state->links = g_ptr_array_ref(report->links);
	gtk_text_buffer_set_text(buffer, report->text->str, -1);
	gint chars = 0;
	gsize previous = 0;
	for (guint n = 0; n < report->links->len; n++)
	{
		SourceLink *link = g_ptr_array_index(report->links, n);
		chars += g_utf8_strlen(report->text->str + previous, link->begin - previous);
		link->start_offset = chars;
		chars += g_utf8_strlen(report->text->str + link->begin, link->end - link->begin);
		link->end_offset = chars;
		previous = link->end;
		GtkTextIter start, end;
		gtk_text_buffer_get_iter_at_offset(buffer, &start, link->start_offset);
		gtk_text_buffer_get_iter_at_offset(buffer, &end, link->end_offset);
		gtk_text_buffer_apply_tag(buffer, state->style, &start, &end);
	}
	gtk_label_set_text(state->status, report->links->len ?
		insight_tr("Click a source location or press Enter on it.") : "");
}

/* EN: Clear stale destinations from view and replace its report body with status.
 * RU: Удаляет прежние адреса из view и заменяет тело отчёта сообщением status. */
void insight_ai_relation_view_reset(GtkTextView *view, const gchar *status)
{
	LinkView *state = g_object_get_data(G_OBJECT(view), "insight-ai-source-links");
	g_clear_pointer(&state->links, g_ptr_array_unref);
	gtk_label_set_text(state->status, "");
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(view), status, -1);
}
