/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Validate and apply saved project transfers with stale-file checks and compensating writes.
 * RU: Проверяет и применяет переносы проекта с защитой от устаревших снимков и обратной записью. */
#include "geany.h"
#include "document.h"
#include "insight-ai-drafts.h"
#include "insight-experiment-git.h"
#include "insight-experiment-transfer-data.h"
#include "insight-i18n.h"
#include "insight-project-git.h"
#include "insight-workbench.h"
#include "ui_utils.h"
#include <string.h>

/* EN: Resolve relative under root without following links. Return an owned native file or NULL.
 * RU: Определяет relative внутри root без перехода по ссылкам. Возвращает файл или NULL. */
static GFile *transfer_file(const gchar *root, const gchar *relative)
{
	gchar *utf8 = insight_experiment_source_path(root, relative, TRUE);
	gchar *native = utf8 ? g_filename_from_utf8(utf8, -1, NULL, NULL, NULL) : NULL;
	GFile *file = native ? g_file_new_for_path(native) : NULL;
	g_free(native);
	g_free(utf8);
	return file;
}

/* EN: Set error with the reason and relative path. Return FALSE.
 * RU: Записывает в error причину reason и путь relative. Возвращает FALSE. */
static gboolean transfer_error(GError **error, const gchar *reason, const gchar *relative)
{
	g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s — %s", insight_tr(reason), relative);
	return FALSE;
}

/* EN: Snapshot relative in root into version. A missing file has NULL text; unsafe files set error.
 * RU: Читает relative в root в version. У отсутствующего файла text равен NULL, небезопасный даёт error. */
gboolean insight_transfer_read(const gchar *root, const gchar *relative, TransferVersion *version, GError **error)
{
	GFile *file = transfer_file(root, relative);
	if (!file)
		return transfer_error(error, "Unsafe transfer path", relative);
	GError *problem = NULL;
	GFileInfo *info = g_file_query_info(file, "standard::type,standard::size,etag::value,unix::mode",
		G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL, &problem);
	gboolean ok = g_error_matches(problem, G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
	if (info && g_file_info_get_file_type(info) == G_FILE_TYPE_REGULAR &&
		g_file_info_get_size(info) <= TRANSFER_FILE_LIMIT)
	{
		GFileInputStream *stream = g_file_read(file, NULL, NULL);
		gsize size = 0;
		gchar *text = stream ? g_malloc(TRANSFER_FILE_LIMIT + 2) : NULL;
		ok = stream && g_input_stream_read_all(G_INPUT_STREAM(stream), text, TRANSFER_FILE_LIMIT + 1,
			&size, NULL, NULL) && size <= TRANSFER_FILE_LIMIT && g_utf8_validate(text, size, NULL);
		if (ok)
		{
			text[size] = '\0';
			version->text = g_steal_pointer(&text);
			version->etag = g_strdup(g_file_info_get_etag(info));
			version->mode = g_file_info_has_attribute(info, "unix::mode") ?
				g_file_info_get_attribute_uint32(info, "unix::mode") & 0777 : 0644;
		}
		g_free(text);
		g_clear_object(&stream);
	}
	g_clear_error(&problem);
	g_clear_object(&info);
	g_object_unref(file);
	return ok || transfer_error(error, "Only regular UTF-8 files up to 1 MiB can be transferred", relative);
}

/* EN: Return whether versions a and b have identical existence, text and permissions.
 * RU: Проверяет совпадение наличия, текста и прав версий a и b. */
static gboolean same_version(const TransferVersion *a, const TransferVersion *b)
{
	return a->mode == b->mode && !g_strcmp0(a->text, b->text);
}

/* EN: Check file against expected, or wanted for recovery, under root. editor checks open buffers.
 * Return current and report conflicting state through error.
 * RU: Сверяет file с expected или wanted при восстановлении в root. editor проверяет открытые буферы.
 * Возвращает current и записывает конфликт в error. */
static gboolean check_target(const gchar *root, TransferFile *file, const TransferVersion *expected,
	const TransferVersion *wanted, gboolean allow_done, gboolean editor, TransferVersion *current, GError **error)
{
	if (editor)
	{
		gchar *path = insight_experiment_source_path(root, file->relative, TRUE);
		GeanyDocument *doc = path ? document_find_by_filename(path) : NULL;
		gboolean busy = path && (insight_ai_drafts_project_has(path) ||
			(DOC_VALID(doc) && (doc->changed || doc->readonly)));
		g_free(path);
		if (busy)
			return transfer_error(error, "Save or close the open source before transferring", file->relative);
	}
	if (!insight_transfer_read(root, file->relative, current, error))
		return FALSE;
	return same_version(current, expected) || (allow_done && same_version(current, wanted)) ||
		transfer_error(error, "The project file changed since the transfer snapshot", file->relative);
}

/* EN: Write target exclusively into a new file, creating missing parent folders.
 * Roll back an incomplete write and return FALSE with error.
 * RU: Записывает target в новый файл с созданием недостающих каталогов.
 * При неполной записи удаляет её результат и возвращает FALSE с error. */
static gboolean create_target(GFile *file, const TransferVersion *target, GError **error)
{
	GFile *parent = g_file_get_parent(file);
	GError *problem = NULL;
	gboolean ok = g_file_make_directory_with_parents(parent, NULL, &problem) ||
		g_error_matches(problem, G_IO_ERROR, G_IO_ERROR_EXISTS);
	g_object_unref(parent);
	if (!ok)
	{
		g_propagate_error(error, problem);
		return FALSE;
	}
	g_clear_error(&problem);
	GFileOutputStream *stream = g_file_create(file, G_FILE_CREATE_NONE, NULL, error);
	if (!stream)
		return FALSE;
	ok = g_output_stream_write_all(G_OUTPUT_STREAM(stream), target->text, strlen(target->text),
		NULL, NULL, error) && g_output_stream_close(G_OUTPUT_STREAM(stream), NULL, error);
	g_object_unref(stream);
	if (!ok)
		g_file_delete(file, NULL, NULL);
	return ok;
}

/* EN: Write target over current at file; applied reports a disk mutation even if permissions fail.
 * error describes a failed operation. Existing files are replaced with their captured etag.
 * RU: Записывает target вместо current в file; applied отмечает запись даже при ошибке прав.
 * При ошибке заполняет error. Существующий файл заменяется с проверкой etag. */
static gboolean write_target(GFile *file, const TransferVersion *current, const TransferVersion *target,
	gboolean *applied, GError **error)
{
	gboolean ok;
	if (!target->text)
		ok = g_file_delete(file, NULL, error);
	else if (!current->text)
		ok = create_target(file, target, error);
	else
		ok = g_file_replace_contents(file, target->text, strlen(target->text), current->etag,
			FALSE, G_FILE_CREATE_NONE, NULL, NULL, error);
	*applied = ok;
#ifndef G_OS_WIN32
	if (ok && target->text && current->mode != target->mode)
		ok = g_file_set_attribute_uint32(file, "unix::mode", target->mode,
			G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL, error);
#endif
	return ok;
}

/* EN: Transfer files in root, reversing them if restore. editor enables open-buffer checks.
 * Report failures through error and recover previously written files when possible.
 * RU: Переносит files в root в обратном направлении при restore. editor включает проверку буферов.
 * Записывает сбои в error и по возможности восстанавливает записанные файлы. */
static gboolean transfer_files(const gchar *root, GPtrArray *files, gboolean restore, gboolean editor, GError **error)
{
	GArray *written = g_array_new(FALSE, FALSE, sizeof(guint));
	gboolean ok = TRUE;
	for (guint pass = 0; pass < 2 && ok; pass++)
	{
		for (guint n = 0; n < files->len && ok; n++)
		{
			TransferFile *file = files->pdata[n];
			const TransferVersion *expected = restore ? &file->after : &file->before;
			const TransferVersion *target = restore ? &file->before : &file->after;
			TransferVersion current = {0};
			ok = check_target(root, file, expected, target, restore, editor, &current, error);
			if (ok && pass && !same_version(&current, target))
			{
				GFile *native = transfer_file(root, file->relative);
				gboolean applied = FALSE;
				ok = native ? write_target(native, &current, target, &applied, error) :
					transfer_error(error, "Unsafe transfer path", file->relative);
				if (applied)
					g_array_append_val(written, n);
				g_clear_object(&native);
			}
			insight_transfer_version_clear(&current);
		}
	}
	for (guint n = written->len; !ok && n > 0; n--)
	{
		TransferFile *file = files->pdata[g_array_index(written, guint, n - 1)];
		const TransferVersion *expected = restore ? &file->before : &file->after;
		const TransferVersion *target = restore ? &file->after : &file->before;
		TransferVersion current = {0};
		GFile *native = transfer_file(root, file->relative);
		gboolean applied;
		gboolean recovered = native && insight_transfer_read(root, file->relative, &current, NULL) &&
			!g_strcmp0(current.text, expected->text) && write_target(native, &current, target, &applied, NULL);
		if (!recovered)
			g_warning("Could not recover experiment transfer path %s", file->relative);
		insight_transfer_version_clear(&current);
		g_clear_object(&native);
	}
	g_array_unref(written);
	return ok;
}

/* EN: Transfer files under root with editor checks; restore reverses the write. Report error on failure.
 * RU: Переносит files под root с проверкой редактора; restore меняет направление. При сбое задаёт error. */
gboolean insight_transfer_files(const gchar *root, GPtrArray *files, gboolean restore, GError **error)
{
	return transfer_files(root, files, restore, TRUE, error);
}

/* EN: Transfer files in a private unopened root without GTK. restore reverses the write; error reports failures.
 * RU: Переносит files под root в новой закрытой копии без GTK. restore меняет направление; error описывает сбой. */
gboolean insight_transfer_files_background(const gchar *root, GPtrArray *files, gboolean restore, GError **error)
{
	return transfer_files(root, files, restore, FALSE, error);
}

/* EN: Refresh open buffers and project Git after files were transferred under root; restore reverses direction.
 * RU: Обновляет буферы и Git проекта после переноса files в root; restore меняет направление. */
void insight_transfer_publish(GPtrArray *files, const gchar *root, gboolean restore)
{
	GPtrArray *additions = g_ptr_array_new_with_free_func(g_free);
	GPtrArray *removed = g_ptr_array_new_with_free_func(g_free);
	for (guint n = 0; n < files->len; n++)
	{
		TransferFile *file = files->pdata[n];
		const TransferVersion *before = restore ? &file->after : &file->before;
		const TransferVersion *after = restore ? &file->before : &file->after;
		gchar *path = insight_experiment_source_path(root, file->relative, TRUE);
		GeanyDocument *doc = path ? document_find_by_filename(path) : NULL;
		if (DOC_VALID(doc))
		{
			if (after->text)
				document_reload_force(doc, "UTF-8");
			else
				document_close(doc);
		}
		if (path && !before->text && after->text && !insight_workbench_path_in_project(path))
			g_ptr_array_add(additions, g_strdup(path));
		if (path && before->text && !after->text)
			g_ptr_array_add(removed, g_strdup(path));
		g_free(path);
	}
	if (additions->len)
	{
		GError *error = NULL;
		if (!insight_workbench_add_ai_sources(additions, &error))
		{
			ui_set_statusbar(TRUE, "%s", error->message);
			g_clear_error(&error);
		}
	}
	if (removed->len)
		insight_workbench_drafts_removed(removed);
	insight_project_git_transfer(files, restore);
	insight_workbench_index_changed();
	g_ptr_array_unref(additions);
	g_ptr_array_unref(removed);
}
