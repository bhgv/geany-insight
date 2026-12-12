/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Keeps generated project drafts in memory until a normal editor save.
 * RU: Хранит сгенерированные черновики проекта в памяти до обычного сохранения. */
#include "geany.h"
#include "app.h"
#include "dialogs.h"
#include "editor.h"
#include <string.h>
#include "insight-ai-drafts.h"
#include "insight-i18n.h"
#include "insight-workbench.h"
#include "project.h"
#include "ui_utils.h"
#include "utils.h"
#include "../insight/desktop/ai_source_plan.h"

typedef struct
{
	gchar *project;
	gchar *root;
	GBytes *contents;
} Draft;

static GHashTable *drafts;

/* EN: Free the draft stored in data.
 * RU: Освобождает черновик из data. */
static void draft_free(gpointer data)
{
	Draft *draft = data;
	g_free(draft->project);
	g_free(draft->root);
	g_bytes_unref(draft->contents);
	g_free(draft);
}

/* EN: Return the borrowed draft at path if it belongs to the active project and root.
 * RU: Возвращает черновик path из текущего проекта и корневой папки. */
static Draft *active_draft(const gchar *path)
{
	Draft *draft = drafts && path ? g_hash_table_lookup(drafts, path) : NULL;
	if (!draft || !app->project || g_strcmp0(draft->project, app->project->file_name))
		return NULL;
	gchar *root = project_get_base_path();
	gboolean same = !g_strcmp0(root, draft->root);
	g_free(root);
	return same ? draft : NULL;
}

/* EN: Register reviewed files at paths under root for the active project. error reports capacity.
 * RU: Регистрирует files в paths под root в текущем проекте. error сообщает о превышении лимита. */
gboolean insight_ai_drafts_add(const gchar *root, const GPtrArray *files, const GPtrArray *paths,
	GError **error)
{
	if (!drafts)
		drafts = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, draft_free);
	if (!app->project || g_hash_table_size(drafts) + files->len > 128)
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
			"The session can hold at most 128 generated project drafts. Save some drafts first.");
		return FALSE;
	}
	for (guint i = 0; i < files->len; i++)
	{
		const InsightAiFile *file = g_ptr_array_index(files, i);
		Draft *draft = g_new0(Draft, 1);
		draft->project = g_strdup(app->project->file_name);
		draft->root = g_strdup(root);
		draft->contents = g_bytes_ref(file->data);
		g_hash_table_insert(drafts, g_strdup(g_ptr_array_index(paths, i)), draft);
	}
	return TRUE;
}

/* EN: Test whether path is reserved by a draft in any project.
 * RU: Проверяет, занят ли path черновиком какого-либо проекта. */
gboolean insight_ai_drafts_exists(const gchar *path)
{
	if (!drafts)
		return FALSE;
	GHashTableIter iter;
	gpointer candidate;
	g_hash_table_iter_init(&iter, drafts);
	while (g_hash_table_iter_next(&iter, &candidate, NULL))
		if (!utils_filenamecmp(path, candidate))
			return TRUE;
	return FALSE;
}

/* EN: Test whether path names a draft of the active project.
 * RU: Проверяет, является ли path черновиком текущего проекта. */
gboolean insight_ai_drafts_project_has(const gchar *path)
{
	return active_draft(path) != NULL;
}

/* EN: Return owned paths of the active project's drafts.
 * RU: Возвращает выделенный список путей черновиков текущего проекта. */
GPtrArray *insight_ai_drafts_project_paths(void)
{
	GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
	if (drafts && app->project)
	{
		gchar *root = project_get_base_path();
		GHashTableIter iter;
		gpointer path, value;
		g_hash_table_iter_init(&iter, drafts);
		while (g_hash_table_iter_next(&iter, &path, &value))
		{
			Draft *draft = value;
			if (!g_strcmp0(draft->project, app->project->file_name) && !g_strcmp0(draft->root, root))
				g_ptr_array_add(paths, g_strdup(path));
		}
		g_free(root);
	}
	return paths;
}

/* EN: Return an owned copy of the active project draft at path, or NULL.
 * RU: Возвращает копию черновика path текущего проекта либо NULL. */
gchar *insight_ai_drafts_text(const gchar *path)
{
	Draft *draft = active_draft(path);
	if (!draft)
		return NULL;
	gsize size;
	const gchar *data = g_bytes_get_data(draft->contents, &size);
	return g_strndup(data ? data : "", size);
}

/* EN: Open text as a UTF-8 draft named path. root bounds the directories created by Save.
 * RU: Открывает text как черновик UTF-8 с именем path. root ограничивает создание папок при сохранении. */
GeanyDocument *insight_ai_drafts_document(const gchar *root, const gchar *path, const gchar *text)
{
	GeanyDocument *doc = document_new_file(path, NULL, text);
	document_set_encoding(doc, "UTF-8");
	g_object_set_data_full(G_OBJECT(doc->editor->sci), "insight-ai-draft-root", g_strdup(root), g_free);
	g_object_set_data_full(G_OBJECT(doc->editor->sci), "insight-ai-draft-path", g_strdup(path), g_free);
	document_set_text_changed(doc, TRUE);
	return doc;
}

/* EN: Open a project draft at path from memory. Return NULL if it is absent.
 * RU: Открывает черновик проекта path из памяти. При отсутствии возвращает NULL. */
GeanyDocument *insight_ai_drafts_open(const gchar *path)
{
	Draft *draft = active_draft(path);
	gchar *text = draft ? insight_ai_drafts_text(path) : NULL;
	GeanyDocument *doc = text ? insight_ai_drafts_document(draft->root, path, text) : NULL;
	g_free(text);
	return doc;
}

/* EN: Write length bytes of text exclusively at path under root; append new entries to created.
 * Return FALSE and set error on failure. The caller rolls back created entries if needed.
 * RU: Эксклюзивно записывает length байтов text в path под root и добавляет записи в created.
 * При ошибке возвращает FALSE и задаёт error. Созданные записи откатывает вызывающий код. */
static gboolean write_draft(const gchar *root, const gchar *path, const gchar *text, gsize length,
	GPtrArray *created, GError **error)
{
	gchar *native_root = g_filename_from_utf8(root, -1, NULL, NULL, NULL);
	gchar *native_path = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
	GFile *base = native_root ? g_file_new_for_path(native_root) : NULL;
	GFile *dest = native_path ? g_file_new_for_path(native_path) : NULL;
	gchar *relative = base && dest ? g_file_get_relative_path(base, dest) : NULL;
	gchar **parts = relative ? g_strsplit_set(relative, "/\\", -1) : NULL;
	GFile *node = base ? g_object_ref(base) : NULL;
	gboolean ok = parts && g_file_query_file_type(base, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) == G_FILE_TYPE_DIRECTORY;
	for (guint n = 0; ok && parts[n + 1]; n++)
	{
		GFile *child = g_file_get_child(node, parts[n]);
		g_object_unref(node);
		node = child;
		GFileType type = g_file_query_file_type(node, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL);
		if (type != G_FILE_TYPE_DIRECTORY)
		{
			ok = type == G_FILE_TYPE_UNKNOWN && g_file_make_directory(node, NULL, error);
			if (ok)
				g_ptr_array_add(created, g_object_ref(node));
		}
	}
	if (ok)
	{
		GFileOutputStream *stream = g_file_create(dest, G_FILE_CREATE_NONE, NULL, error);
		ok = stream != NULL;
		if (stream)
		{
			g_ptr_array_add(created, g_object_ref(dest));
			ok = g_output_stream_write_all(G_OUTPUT_STREAM(stream), text, length, NULL, NULL, error);
			gboolean closed = g_output_stream_close(G_OUTPUT_STREAM(stream), NULL, ok ? error : NULL);
			ok = ok && closed;
			g_object_unref(stream);
		}
	}
	if (!ok && error && !*error)
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_DIRECTORY,
			"The draft destination changed or is unavailable. Use Save As to choose another path.");
	g_clear_object(&node);
	g_strfreev(parts);
	g_free(relative);
	g_clear_object(&dest);
	g_clear_object(&base);
	g_free(native_path);
	g_free(native_root);
	return ok;
}

/* EN: Handle a first save of doc at its unchanged draft path. text and length supply bytes.
 * Returns whether the request was handled. error distinguishes success and failure.
 * RU: Выполняет первое сохранение doc по прежнему пути. text и length задают содержимое.
 * Возвращает признак обработки. error указывает на сбой. */
gboolean insight_ai_drafts_save_new(GeanyDocument *doc, const gchar *text, gsize length, GError **error)
{
	GObject *editor = G_OBJECT(doc->editor->sci);
	const gchar *root = g_object_get_data(editor, "insight-ai-draft-root");
	const gchar *path = g_object_get_data(editor, "insight-ai-draft-path");
	if (!root || doc->real_path || g_strcmp0(path, doc->file_name))
		return FALSE;
	GPtrArray *created = g_ptr_array_new_with_free_func(g_object_unref);
	if (!write_draft(root, path, text, length, created, error))
		insight_ai_sources_rollback(created);
	g_ptr_array_unref(created);
	return TRUE;
}

/* EN: Check that every requested path is still an unopened draft of the active project.
 * Return FALSE with error if any file changed scope or has an open tab.
 * RU: Проверяет, что paths по-прежнему закрытые черновики текущего проекта.
 * Возвращает FALSE с error при смене проекта или открытой вкладке. */
static gboolean closed_drafts(const GPtrArray *paths, GError **error)
{
	for (guint n = 0; n < paths->len; n++)
	{
		const gchar *path = g_ptr_array_index(paths, n);
		if (!active_draft(path) || document_find_by_filename(path))
		{
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_BUSY,
				"Select closed drafts from the current project.");
			return FALSE;
		}
	}
	return paths->len > 0;
}

/* EN: Persist closed drafts at paths as one batch. Retain the drafts and roll back new files if error occurs.
 * RU: Сохраняет закрытые черновики paths одним пакетом. При error сохраняет черновики и откатывает файлы. */
gboolean insight_ai_drafts_publish(const GPtrArray *paths, GError **error)
{
	if (!closed_drafts(paths, error))
		return FALSE;
	GPtrArray *created = g_ptr_array_new_with_free_func(g_object_unref);
	gboolean ok = TRUE;
	for (guint n = 0; ok && n < paths->len; n++)
	{
		const gchar *path = g_ptr_array_index(paths, n);
		const Draft *draft = active_draft(path);
		gsize size;
		const gchar *text = g_bytes_get_data(draft->contents, &size);
		ok = write_draft(draft->root, path, text ? text : "", size, created, error);
	}
	if (ok)
		ok = insight_workbench_add_ai_sources(paths, error);
	if (ok)
		for (guint n = 0; n < paths->len; n++)
			g_hash_table_remove(drafts, g_ptr_array_index(paths, n));
	else
		insight_ai_sources_rollback(created);
	g_ptr_array_unref(created);
	return ok;
}

/* EN: Drop closed drafts at paths and remove them from the workspace overlay. Validate all before removal.
 * RU: Удаляет закрытые черновики paths и их временные записи проекта. Сначала проверяет весь набор. */
gboolean insight_ai_drafts_discard(const GPtrArray *paths, GError **error)
{
	if (!closed_drafts(paths, error))
		return FALSE;
	for (guint n = 0; n < paths->len; n++)
		g_hash_table_remove(drafts, g_ptr_array_index(paths, n));
	insight_workbench_drafts_removed(paths);
	return TRUE;
}

/* EN: Make a saved draft doc a persistent project member, then drop its memory copy.
 * RU: Включает сохранённый черновик doc в постоянный состав проекта и удаляет копию из памяти. */
void insight_ai_drafts_saved(GeanyDocument *doc)
{
	if (!DOC_VALID(doc) || !active_draft(doc->file_name))
		return;
	GPtrArray *paths = g_ptr_array_new();
	g_ptr_array_add(paths, doc->file_name);
	GError *error = NULL;
	if (insight_workbench_add_ai_sources(paths, &error))
		g_hash_table_remove(drafts, doc->file_name);
	else
	{
		ui_set_statusbar(TRUE, "%s", insight_tr(error->message));
		g_clear_error(&error);
	}
	g_ptr_array_unref(paths);
}

/* EN: Ask before closing the session if project drafts exist only in the project list.
 * RU: Спрашивает перед выходом, если черновики существуют только в списке проекта. */
gboolean insight_ai_drafts_confirm_quit(void)
{
	if (!drafts)
		return TRUE;
	GHashTableIter iter;
	gpointer path;
	g_hash_table_iter_init(&iter, drafts);
	while (g_hash_table_iter_next(&iter, &path, NULL))
		if (!document_find_by_filename(path))
			return dialogs_show_question("%s", insight_tr("Some generated project drafts are only in memory. Quit and discard them?"));
	return TRUE;
}

/* EN: Release the in-memory draft registry when the editor shuts down.
 * RU: Освобождает реестр черновиков из памяти при закрытии редактора. */
void insight_ai_drafts_cleanup(void)
{
	g_clear_pointer(&drafts, g_hash_table_unref);
}


/* EN: Parse text as parser at virtual path and add native tags to index. Return whether parsing succeeded.
 * RU: Разбирает text парсером parser по виртуальному path и добавляет теги в index. Сообщает успех. */
gboolean insight_ai_index_text(InsightIndex *index, const gchar *path, TMParserType parser, const gchar *text)
{
	TMSourceFile *source = tm_source_file_new(NULL, NULL);
	if (!source)
		return FALSE;
	source->lang = parser;
	source->file_name = g_strdup(path);
	source->short_name = strrchr(source->file_name, G_DIR_SEPARATOR);
	source->short_name = source->short_name ? source->short_name + 1 : source->file_name;
	gboolean ok = insight_native_parse(index, source, path, text, strlen(text));
	tm_source_file_free(source);
	return ok;
}
