/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Validates AI project paths and writes only newly created source files.
 * RU: Проверяет пути проекта ИИ и записывает только новые исходники. */

#include "ai_source_plan.h"
#include <string.h>

/* EN: Check one path component name for portability and reserved metadata names.
 * RU: Проверяет компонент пути name на переносимость и зарезервированные имена. */
gboolean insight_ai_source_component_valid(const gchar *name)
{
	if (!name || !*name || strlen(name) > 160 || !g_utf8_validate(name, -1, NULL) ||
		!strcmp(name, ".") || !strcmp(name, "..") || name[0] == ' ' ||
		g_str_has_suffix(name, ".") || g_str_has_suffix(name, " "))
		return FALSE;
	for (const guchar *p = (const guchar *)name; *p; p++)
		if (*p < 32 || *p == 127 || strchr("/\\:<>\"|?*", *p))
			return FALSE;

	gchar *lower = g_ascii_strdown(name, -1);
	gboolean valid = !g_str_equal(lower, ".git") && !g_str_equal(lower, ".hg") &&
		!g_str_equal(lower, ".svn");
	lower[strcspn(lower, ".")] = '\0';
	static const gchar *const devices[] = {"con", "prn", "aux", "nul", "conin$", "conout$"};
	for (guint i = 0; i < G_N_ELEMENTS(devices); i++)
		if (g_str_equal(lower, devices[i]))
			valid = FALSE;
	if (strlen(lower) == 4 && (g_str_has_prefix(lower, "com") || g_str_has_prefix(lower, "lpt")) &&
		g_ascii_isdigit(lower[3]))
		valid = FALSE;
	g_free(lower);
	return valid;
}

/* EN: Validate a relative source path and return its owned case-folded key, or NULL.
 * RU: Проверяет относительный путь path и возвращает ключ без учёта регистра либо NULL. */
static gchar *path_key(const gchar *path)
{
	if (!path || strlen(path) > 512 || !g_utf8_validate(path, -1, NULL))
		return NULL;
	gchar **parts = g_strsplit(path, "/", -1);
	gboolean valid = g_strv_length(parts) <= 16;
	for (guint i = 0; parts[i] && valid; i++)
	{
		gchar *lower = g_ascii_strdown(parts[i], -1);
		valid = insight_ai_source_component_valid(parts[i]) && !g_str_has_suffix(lower, ".geany");
		g_free(lower);
	}
	g_strfreev(parts);
	if (!valid)
		return NULL;
	gchar *folded = g_utf8_casefold(path, -1);
	gchar *key = g_utf8_normalize(folded, -1, G_NORMALIZE_ALL_COMPOSE);
	g_free(folded);
	return key;
}

/* EN: Check files for valid text, safe unique paths, and file/directory conflicts. Report errors in error.
 * RU: Проверяет текст files, допустимость и уникальность путей, а также конфликты файлов и папок. */
gboolean insight_ai_sources_validate(const GPtrArray *files, GError **error)
{
	if (!files || files->len < 1 || files->len > 16)
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
			"Review between one and sixteen generated source files.");
		return FALSE;
	}
	GHashTable *keys = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	gsize total = 0;
	gboolean valid = TRUE;
	for (guint i = 0; i < files->len && valid; i++)
	{
		const InsightAiFile *file = g_ptr_array_index(files, i);
		gchar *key = path_key(file->name);
		gsize size = 0;
		const gchar *text = g_bytes_get_data(file->data, &size);
		valid = key && !g_hash_table_contains(keys, key) && size <= 131072 && size <= 262144 - total &&
			(!size || (!memchr(text, 0, size) && g_utf8_validate(text, size, NULL)));
		if (valid)
		{
			g_hash_table_add(keys, key);
			total += size;
		}
		else
		{
			g_free(key);
			g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
				"Invalid, duplicate or oversized generated file: %s", file->name);
		}
	}
	GHashTableIter iter;
	gpointer key;
	g_hash_table_iter_init(&iter, keys);
	while (valid && g_hash_table_iter_next(&iter, &key, NULL))
	{
		gchar *parent = g_strdup(key);
		gchar *slash;
		while ((slash = strrchr(parent, '/')))
		{
			*slash = '\0';
			if (g_hash_table_contains(keys, parent))
			{
				g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
					"A generated path is both a file and a folder: %s", parent);
				valid = FALSE;
				break;
			}
		}
		g_free(parent);
	}
	g_hash_table_unref(keys);
	return valid;
}

/* EN: Remove entries created during a failed write in reverse order.
 * RU: Удаляет созданные записи created при сбое в обратном порядке. */
void insight_ai_sources_rollback(const GPtrArray *created)
{
	for (guint i = created->len; i > 0; i--)
		g_file_delete(g_ptr_array_index(created, i - 1), NULL, NULL);
}

/* EN: Keep an existing real directory at folder, or create it and append it to created.
 * RU: Использует существующую папку folder или создаёт её и добавляет в created. */
static gboolean ensure_folder(GFile *folder, GPtrArray *created, GError **error)
{
	if (g_file_query_file_type(folder, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) == G_FILE_TYPE_DIRECTORY)
		return TRUE;
	if (!g_file_make_directory(folder, NULL, error))
		return FALSE;
	g_ptr_array_add(created, g_object_ref(folder));
	return TRUE;
}

/* EN: Create path under root exclusively, adding new directories and the file to created.
 * RU: Создаёт новый path в root и добавляет новые папки и файл в created. */
static gboolean write_file(GFile *root, const gchar *path, GBytes *bytes,
	GPtrArray *created, GError **error)
{
	gchar **parts = g_strsplit(path, "/", -1);
	GFile *parent = g_object_ref(root);
	gboolean ok = TRUE;
	for (guint i = 0; parts[i] && ok; i++)
	{
		GFile *child = g_file_get_child_for_display_name(parent, parts[i], error);
		g_object_unref(parent);
		parent = child;
		ok = child && (!parts[i + 1] || ensure_folder(child, created, error));
	}
	if (ok)
	{
		GFileOutputStream *stream = g_file_create(parent, G_FILE_CREATE_NONE, NULL, error);
		ok = stream != NULL;
		if (stream)
		{
			g_ptr_array_add(created, g_object_ref(parent));
			gsize size = 0;
			const gchar *text = g_bytes_get_data(bytes, &size);
			ok = g_output_stream_write_all(G_OUTPUT_STREAM(stream), text ? text : "", size,
				NULL, NULL, error);
			gboolean closed = g_output_stream_close(G_OUTPUT_STREAM(stream), NULL, ok ? error : NULL);
			ok = ok && closed;
			g_object_unref(stream);
		}
	}
	g_strfreev(parts);
	g_clear_object(&parent);
	return ok;
}

/* EN: Write reviewed files inside root. Optional project_filename and project_config create a new project.
 * Return owned GFile entries in creation order, or roll back and set error on failure.
 * RU: Записывает просмотренные files в root, при наличии project_filename и project_config создаёт проект.
 * Возвращает GFile в порядке создания либо откатывает запись и устанавливает error. */
GPtrArray *insight_ai_sources_write(GFile *root, const GPtrArray *files,
	const gchar *project_filename, GBytes *project_config, GError **error)
{
	if (!insight_ai_sources_validate(files, error))
		return NULL;
	if (!g_file_is_native(root))
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
			"Choose a local folder for generated source files.");
		return NULL;
	}
	GPtrArray *created = g_ptr_array_new_with_free_func(g_object_unref);
	gboolean ok;
	if (project_filename)
	{
		ok = g_file_make_directory(root, NULL, error);
		if (ok)
			g_ptr_array_add(created, g_object_ref(root));
	}
	else
	{
		ok = g_file_query_file_type(root, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) == G_FILE_TYPE_DIRECTORY;
		if (!ok)
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_DIRECTORY,
				"The project folder is unavailable or points to a different folder.");
	}
	for (guint i = 0; i < files->len && ok; i++)
	{
		const InsightAiFile *file = g_ptr_array_index(files, i);
		ok = write_file(root, file->name, file->data, created, error);
	}
	if (ok && project_filename)
		ok = write_file(root, project_filename, project_config, created, error);
	if (!ok)
	{
		insight_ai_sources_rollback(created);
		g_ptr_array_unref(created);
		return NULL;
	}
	return created;
}
