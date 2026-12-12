/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Stores immutable applied AI changes alongside the project's index database.
 * RU: Хранит неизменяемые снимки правок ИИ рядом с базой индекса проекта. */
#include "geany.h"
#include "app.h"
#include "insight-ai-changes.h"
#include "insight-ai-rollback.h"
#include "insight-ai-change-git.h"
#include "insight-ai-drafts.h"
#include "insight-diff.h"
#include "insight-source-variants.h"
#include "insight-i18n.h"
#include "insight-workbench.h"
#include "project.h"
#include "ui_utils.h"
#include "../insight/desktop/project_db.h"
#include <errno.h>
#include <glib/gstdio.h>
#include <string.h>

enum { MAX_RECORD_SIZE = 8 * 1024 * 1024 };
static const gchar suffix[] = ".change";
static GKeyFile *load_record(const gchar *path);

/* EN: Add path and the before/after texts to batch, retaining empty newly created files.
 * RU: Добавляет path и тексты before/after в batch, включая пустые новые файлы. */
void insight_ai_changes_add(GKeyFile *batch, const gchar *path, const gchar *before,
	const gchar *after, gboolean created)
{
	if (!created && !strcmp(before, after))
		return;
	gint count = g_key_file_get_integer(batch, "change", "files", NULL);
	gchar *group = g_strdup_printf("file-%d", count);
	g_key_file_set_string(batch, group, "path", path);
	g_key_file_set_string(batch, group, "before", before);
	g_key_file_set_string(batch, group, "after", after);
	if (created)
		g_key_file_set_boolean(batch, group, "created", TRUE);
	g_key_file_set_integer(batch, "change", "files", count + 1);
	g_free(group);
}

/* EN: Stage batch and request for project. A pending file is excluded from history until applied.
 * Return its owned path or NULL with error.
 * RU: Подготавливает batch и request для project. Ожидающий файл скрыт до применения.
 * Возвращает выделенный путь либо NULL с error. */
GFile *insight_ai_changes_stage(const gchar *project, const gchar *request, GKeyFile *batch, GError **error)
{
	gchar *directory = insight_project_db_history_path(app->configdir,project);
	if (g_mkdir_with_parents(directory, 0700) != 0)
	{
		gint code = errno;
		g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(code),
			"Cannot create AI change history: %s", g_strerror(code));
		g_free(directory);
		return NULL;
	}
	gint64 time = g_get_real_time();
	g_key_file_set_integer(batch, "change", "version", 1);
	g_key_file_set_int64(batch, "change", "time", time / G_USEC_PER_SEC);
	g_key_file_set_string(batch, "change", "request", request);
	gsize length;
	gchar *data = g_key_file_to_data(batch, &length, error);
	gchar *id = g_uuid_string_random();
	gchar *name = g_strdup_printf("%020" G_GINT64_FORMAT "-%s.pending", time, id);
	gchar *path = g_build_filename(directory, name, NULL);
	GFile *pending = g_file_new_for_path(path);
	if (!data || length > MAX_RECORD_SIZE)
	{
		if (data)
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "AI change history entry is too large.");
		g_clear_object(&pending);
	}
	else if (!g_file_replace_contents(pending, data, length, NULL, FALSE, G_FILE_CREATE_PRIVATE,
		NULL, NULL, error))
		g_clear_object(&pending);
	g_free(path);
	g_free(name);
	g_free(id);
	g_free(data);
	g_free(directory);
	return pending;
}

/* EN: Publish pending after successful application or remove it after failure. Consume pending.
 * RU: Публикует pending после успешного применения или удаляет при ошибке. Освобождает pending. */
void insight_ai_changes_finish(GFile *pending, gboolean applied)
{
	if (!pending)
		return;
	if (applied)
	{
		gchar *path = g_file_get_path(pending);
		gchar *directory = g_path_get_dirname(path);
		GKeyFile *batch = load_record(path);
		gboolean committed = batch && insight_ai_change_git_store(directory, batch);
		g_clear_pointer(&batch, g_key_file_unref);
		g_free(directory);
		g_free(path);
		if (committed)
		{
			g_file_delete(pending, NULL, NULL);
			g_object_unref(pending);
			return;
		}
		gchar *name = g_file_get_basename(pending);
		name[strlen(name) - strlen(".pending")] = '\0';
		gchar *final_name = g_strconcat(name, suffix, NULL);
		GFile *parent = g_file_get_parent(pending);
		GFile *final = g_file_get_child(parent, final_name);
		GError *error = NULL;
		if (!g_file_move(pending, final, G_FILE_COPY_NONE, NULL, NULL, NULL, &error))
		{
			ui_set_statusbar(TRUE, "%s — %s", insight_tr("Could not publish AI change history"), error->message);
			g_error_free(error);
		}
		g_object_unref(final);
		g_object_unref(parent);
		g_free(final_name);
		g_free(name);
	}
	else
		g_file_delete(pending, NULL, NULL);
	g_object_unref(pending);
}

/* EN: Store a single editor AI application in the current project when path is a member.
 * Return FALSE with error if its before/after history cannot be staged.
 * RU: Сохраняет правку буфера ИИ, если path входит в текущий проект.
 * Возвращает FALSE с error, если снимки before/after и request сохранить не удалось. */
gboolean insight_ai_changes_record(const gchar *path, const gchar *request,
	const gchar *before, const gchar *after, GError **error)
{
	if (!app->project || !path || !request || !*request || !strcmp(before, after) ||
		(!insight_workbench_path_in_project(path) && !insight_ai_drafts_project_has(path)))
		return TRUE;
	GKeyFile *batch = g_key_file_new();
	insight_ai_changes_add(batch, path, before, after, FALSE);
	GFile *pending = insight_ai_changes_stage(app->project->file_name, request, batch, error);
	g_key_file_unref(batch);
	if (!pending)
		return FALSE;
	insight_ai_changes_finish(pending, TRUE);
	return TRUE;
}

typedef struct
{
	gchar *identifier;
	gint64 time;
	guint order;
	gboolean git;
} ChangeRecord;

typedef struct
{
	GtkWidget *dialog;
	GtkComboBoxText *files;
	GtkTextBuffer *request;
	GPtrArray *records;
	const ChangeRecord *selected;
	GKeyFile *record;
	gchar *directory;
} ChangeBrowser;

/* EN: Release the history entry and its identifier in data.
 * RU: Освобождает запись истории и её идентификатор из data. */
static void free_record(gpointer data)
{
	ChangeRecord *record = data;
	g_free(record->identifier);
	g_free(record);
}

/* EN: Decode the metadata or fallback snapshot record from data and length.
 * RU: Декодирует сведения или резервный снимок из data длины length. */
static GKeyFile *decode_record(const gchar *data, gsize length)
{
	GKeyFile *record = g_key_file_new();
	if (!g_key_file_load_from_data(record, data, length, G_KEY_FILE_NONE, NULL) ||
		g_key_file_get_integer(record, "change", "version", NULL) != 1)
		g_clear_pointer(&record, g_key_file_unref);
	return record;
}

/* EN: Read no more than MAX_RECORD_SIZE bytes from a regular record file at path.
 * RU: Читает до MAX_RECORD_SIZE байт из обычного файла записи path. */
static GKeyFile *load_record(const gchar *path)
{
	GFile *file = g_file_new_for_path(path);
	GFileInfo *info = g_file_query_info(file, G_FILE_ATTRIBUTE_STANDARD_TYPE "," G_FILE_ATTRIBUTE_STANDARD_SIZE,
		G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL, NULL);
	goffset size = info ? g_file_info_get_size(info) : -1;
	GFileInputStream *stream = info && g_file_info_get_file_type(info) == G_FILE_TYPE_REGULAR &&
		size > 0 && size <= MAX_RECORD_SIZE ? g_file_read(file, NULL, NULL) : NULL;
	GKeyFile *record = NULL;
	if (stream)
	{
		gchar *bytes = g_malloc((gsize)size + 1);
		gsize read = 0;
		if (g_input_stream_read_all(G_INPUT_STREAM(stream), bytes, (gsize)size, &read, NULL, NULL) &&
			read == (gsize)size)
			record = decode_record(bytes, read);
		g_free(bytes);
	}
	g_clear_object(&stream);
	g_clear_object(&info);
	g_object_unref(file);
	return record;
}

/* EN: Sort pointers a and b by newest change first and preserve traversal order on ties.
 * RU: Сортирует указатели a и b по времени, сохраняя исходный порядок при совпадении. */
static gint newest_first(gconstpointer a, gconstpointer b)
{
	const ChangeRecord *left = *(ChangeRecord *const *)a;
	const ChangeRecord *right = *(ChangeRecord *const *)b;
	if (left->time != right->time)
		return left->time > right->time ? -1 : 1;
	if (left->order == right->order)
		return 0;
	return left->order < right->order ? -1 : 1;
}

/* EN: Collect Git commits and fallback records from directory in a single history list.
 * RU: Собирает коммиты Git и резервные записи directory в единый список истории. */
static GPtrArray *collect_records(const gchar *directory)
{
	GPtrArray *records = g_ptr_array_new_with_free_func(free_record);
	gchar *log = insight_ai_change_git_log(directory);
	gchar **rows = log ? g_strsplit(log, "\n", -1) : NULL;
	for (guint n = 0; rows && rows[n]; n++)
	{
		gchar *tab = strchr(rows[n], '\t');
		if (!tab)
			continue;
		ChangeRecord *record = g_new0(ChangeRecord, 1);
		record->time = g_ascii_strtoll(rows[n], NULL, 10);
		record->identifier = g_strdup(tab + 1);
		record->order = records->len;
		record->git = TRUE;
		g_ptr_array_add(records, record);
	}
	g_strfreev(rows);
	g_free(log);
	GDir *dir = g_dir_open(directory, 0, NULL);
	const gchar *name;
	while (dir && (name = g_dir_read_name(dir)))
	{
		if (!g_str_has_suffix(name, suffix) || strlen(name) != 64)
			continue;
		ChangeRecord *record = g_new0(ChangeRecord, 1);
		record->time = g_ascii_strtoll(name, NULL, 10) / G_USEC_PER_SEC;
		record->identifier = g_build_filename(directory, name, NULL);
		record->order = records->len;
		g_ptr_array_add(records, record);
	}
	if (dir)
		g_dir_close(dir);
	g_ptr_array_sort(records, newest_first);
	return records;
}

/* EN: Return owned metadata for commit in directory, or NULL if the record is unavailable.
 * RU: Возвращает метаданные коммита commit из directory во владение вызывающего либо NULL. */
GKeyFile *insight_ai_changes_git_metadata(const gchar *directory, const gchar *commit)
{
	gchar *text = insight_ai_change_git_show(directory, commit, "record");
	GKeyFile *metadata = text ? decode_record(text, strlen(text)) : NULL;
	g_free(text);
	return metadata;
}

/* EN: Load record metadata from either internal Git or the fallback file in browser.
 * RU: Загружает сведения о record из внутреннего Git или резервного файла в browser. */
static GKeyFile *record_metadata(const ChangeBrowser *browser, const ChangeRecord *record)
{
	return record->git ? insight_ai_changes_git_metadata(browser->directory, record->identifier) :
		load_record(record->identifier);
}

/* EN: Read group’s before or after snapshot from the selected entry in browser.
 * RU: Читает снимок before или after для group из выбранной записи browser. */
static gchar *record_snapshot(const ChangeBrowser *browser, const gchar *group, const gchar *side)
{
	if (!browser->selected->git)
		return g_key_file_get_string(browser->record, group, side, NULL);
	gchar *entry = g_strconcat(side, "/", group + strlen("file-"), NULL);
	gchar *text = insight_ai_change_git_show(browser->directory, browser->selected->identifier, entry);
	g_free(entry);
	return text;
}

/* EN: Read the selected snapshot group/side from history browser data for inverse review.
 * RU: Читает снимок group/side из выбранной записи истории data для обратного просмотра. */
static gchar *inverse_snapshot(gpointer data, const gchar *group, const gchar *side)
{
	return record_snapshot(data, group, side);
}

/* EN: Open the archived file group in browser under parent. Return FALSE if snapshots are missing.
 * RU: Открывает снимки файла group из browser в окне parent. Возвращает FALSE при отсутствии снимков. */
static gboolean compare_change_file(GtkWidget *parent, const ChangeBrowser *browser, const gchar *group)
{
	gchar *path = g_key_file_get_string(browser->record, group, "path", NULL);
	gchar *before = record_snapshot(browser, group, "before");
	gchar *after = record_snapshot(browser, group, "after");
	gchar *request = g_key_file_get_string(browser->record, "change", "request", NULL);
	gboolean available = path && before && after;
	if (available)
	{
		GtkWidget *diff = insight_diff_show_ai_change(parent, path, before, after, request);
		const gchar *commit = browser->selected->git ? browser->selected->identifier : NULL;
		insight_source_variants_attach(diff, browser->directory, path, before, after, commit, commit);
	}
	g_free(request);
	g_free(after);
	g_free(before);
	g_free(path);
	return available;
}

/* EN: Load the selected change in combo into browser in data and display its original request.
 * RU: Загружает выбранную в combo правку в browser из data и показывает исходный запрос. */
static void change_selected(GtkComboBox *combo, gpointer data)
{
	ChangeBrowser *browser = data;
	gint n = gtk_combo_box_get_active(combo);
	g_clear_pointer(&browser->record, g_key_file_unref);
	gtk_combo_box_text_remove_all(browser->files);
	browser->selected = n >= 0 && (guint)n < browser->records->len ?
		g_ptr_array_index(browser->records, n) : NULL;
	if (browser->selected)
		browser->record = record_metadata(browser, browser->selected);
	gchar *request = browser->record ? g_key_file_get_string(browser->record, "change", "request", NULL) : NULL;
	gtk_text_buffer_set_text(browser->request, request ? request : "", -1);
	g_free(request);
	gint count = browser->record ? g_key_file_get_integer(browser->record, "change", "files", NULL) : 0;
	for (gint f = 0; f < MIN(count, 16); f++)
	{
		gchar *group = g_strdup_printf("file-%d", f);
		gchar *path = g_key_file_get_string(browser->record, group, "path", NULL);
		if (path)
			gtk_combo_box_text_append(browser->files, group, path);
		g_free(path);
		g_free(group);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(browser->files), 0);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(browser->dialog), GTK_RESPONSE_ACCEPT, count > 0);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(browser->dialog), GTK_RESPONSE_APPLY, count > 0);
}

/* EN: Show owned records from directory in a dialog attached to parent, preselect file_index if nonnegative, and compare the selected file.
 * RU: Показывает записи records из directory в диалоге parent, выбирает file_index при неотрицательном значении и сравнивает выбранный файл. */
static void show_change_records(GtkWidget *parent, gchar *directory, GPtrArray *records, gint file_index)
{
	ChangeBrowser browser = {.directory = directory, .records = records};
	browser.dialog = gtk_dialog_new_with_buttons(insight_tr("AI project changes"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE,
		insight_tr("Compare applied change"), GTK_RESPONSE_ACCEPT,
		insight_tr("Reverse selected AI changes…"), GTK_RESPONSE_APPLY, NULL);
	gtk_widget_set_name(browser.dialog, "insight-ai-change-history");
	gtk_window_set_default_size(GTK_WINDOW(browser.dialog), 660, 350);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(browser.dialog));
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	GtkWidget *changes = gtk_combo_box_text_new();
	gtk_widget_set_name(changes, "insight-ai-change-records");
	browser.files = GTK_COMBO_BOX_TEXT(gtk_combo_box_text_new());
	gtk_widget_set_name(GTK_WIDGET(browser.files), "insight-ai-change-files");
	gtk_box_pack_start(GTK_BOX(box), changes, FALSE, FALSE, 4);
	gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(browser.files), FALSE, FALSE, 4);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *view = gtk_text_view_new();
	gtk_widget_set_name(view, "insight-ai-change-request");
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 4);
	browser.request = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
	for (guint n = 0; n < browser.records->len; n++)
	{
		const ChangeRecord *record = g_ptr_array_index(browser.records, n);
		GDateTime *date = g_date_time_new_from_unix_local(record->time);
		gchar *label = date ? g_date_time_format(date, "%Y-%m-%d %H:%M:%S") : g_strdup(record->identifier);
		gchar *row = g_strdup_printf("%u. %s", n + 1, label);
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(changes), row);
		g_free(row);
		g_free(label);
		g_clear_pointer(&date, g_date_time_unref);
	}
	g_signal_connect(changes, "changed", G_CALLBACK(change_selected), &browser);
	gtk_combo_box_set_active(GTK_COMBO_BOX(changes), 0);
	if (file_index >= 0)
	{
		gchar *group = g_strdup_printf("file-%d", file_index);
		gtk_combo_box_set_active_id(GTK_COMBO_BOX(browser.files), group);
		g_free(group);
	}
	if (!browser.records->len)
	{
		gtk_text_buffer_set_text(browser.request, insight_tr("This project has no applied AI changes."), -1);
		gtk_dialog_set_response_sensitive(GTK_DIALOG(browser.dialog), GTK_RESPONSE_ACCEPT, FALSE);
		gtk_dialog_set_response_sensitive(GTK_DIALOG(browser.dialog), GTK_RESPONSE_APPLY, FALSE);
	}
	gtk_widget_show_all(browser.dialog);
	gint response = gtk_dialog_run(GTK_DIALOG(browser.dialog));
	if (response == GTK_RESPONSE_ACCEPT && browser.record)
	{
		const gchar *group = gtk_combo_box_get_active_id(GTK_COMBO_BOX(browser.files));
		if (group)
		{
			compare_change_file(parent, &browser, group);
		}
	}
	else if (response == GTK_RESPONSE_APPLY && browser.record)
		insight_ai_rollback_show(browser.dialog, browser.directory,
			browser.selected->git ? browser.selected->identifier : NULL, browser.record, inverse_snapshot, &browser);
	g_signal_handlers_disconnect_by_data(changes, &browser);
	gtk_widget_destroy(browser.dialog);
	g_clear_pointer(&browser.record, g_key_file_unref);
	g_ptr_array_unref(browser.records);
	g_free(browser.directory);
}

/* EN: Show the active project's immutable AI change history and compare a selected snapshot.
 * RU: Показывает историю правок ИИ текущего проекта и сравнивает выбранный снимок. */
void insight_ai_changes_show(void)
{
	if (!app->project)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("Open a project to view AI change history."));
		return;
	}
	gchar *directory = insight_project_db_history_path(app->configdir, app->project->file_name);
	show_change_records(main_widgets.window, directory, collect_records(directory), -1);
}

/* EN: Show only commit from directory with its timestamp in a dialog attached to parent. file_index preselects a file, or -1 uses the default.
 * RU: Показывает только коммит commit из directory с временем timestamp в диалоге parent. file_index задаёт файл или -1 для выбора по умолчанию. */
void insight_ai_changes_show_commit(GtkWidget *parent, const gchar *directory, const gchar *commit,
	gint64 timestamp, gint file_index)
{
	GPtrArray *records = g_ptr_array_new_with_free_func(free_record);
	ChangeRecord *record = g_new0(ChangeRecord, 1);
	record->identifier = g_strdup(commit);
	record->time = timestamp;
	record->git = TRUE;
	g_ptr_array_add(records, record);
	show_change_records(parent, g_strdup(directory), records, file_index);
}

/* EN: Compare file_index of commit in directory under parent. Return FALSE if the record is unavailable.
 * RU: Сравнивает файл file_index коммита commit из directory в окне parent. При отсутствии записи возвращает FALSE. */
gboolean insight_ai_changes_compare_commit(GtkWidget *parent, const gchar *directory, const gchar *commit,
	guint file_index)
{
	ChangeRecord record = {.git = TRUE, .identifier = g_strdup(commit)};
	ChangeBrowser browser = {.directory = g_strdup(directory), .selected = &record};
	browser.record = record_metadata(&browser, &record);
	gchar *group = g_strdup_printf("file-%u", file_index);
	gboolean available = browser.record && compare_change_file(parent, &browser, group);
	g_free(group);
	g_clear_pointer(&browser.record, g_key_file_unref);
	g_free(browser.directory);
	g_free(record.identifier);
	return available;
}
