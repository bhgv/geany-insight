/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Materialize reviewed AI files into project drafts, editor buffers, or disk.
 * RU: Применяет просмотренные файлы ИИ в черновики проекта, буферы или на диск. */
#include "geany.h"
#include "document.h"
#include "app.h"
#include "insight-ai-changes.h"
#include "insight-ai-drafts.h"
#include "insight-ai-project.h"
#include "insight-ai-workspace.h"
#include "insight-workbench.h"
#include "project.h"
#include "../insight/desktop/ai_source_plan.h"
#include "../insight/desktop/project_files.h"

/* EN: Build absolute UTF-8 paths below root for files, for Geany project membership.
 * RU: Собирает абсолютные пути UTF-8 в root для files, чтобы записать состав проекта Geany. */
static GPtrArray *membership_paths(const gchar *root, const GPtrArray *files)
{
	GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
	for (guint i = 0; i < files->len; i++)
	{
		const InsightAiFile *file = g_ptr_array_index(files, i);
		g_ptr_array_add(paths, g_build_filename(root, file->name, NULL));
	}
	return paths;
}

/* EN: Create Geany project metadata for name and root containing paths. Return owned bytes or error.
 * RU: Создаёт сведения проекта name в root с файлами paths. Возвращает выделенные байты или error. */
static GBytes *project_config(const gchar *name, const gchar *root, const GPtrArray *paths, GError **error)
{
	GKeyFile *key = g_key_file_new();
	g_key_file_set_string(key, "project", "name", name);
	g_key_file_set_string(key, "project", "base_path", ".");
	InsightProjectFiles *membership = insight_project_files_new();
	membership->automatic = FALSE;
	GBytes *config = NULL;
	if (insight_project_files_set_batch(membership, paths, TRUE, error) &&
		insight_project_files_write(membership, key, root, error))
	{
		gsize size;
		gchar *contents = g_key_file_to_data(key, &size, NULL);
		config = g_bytes_new_take(contents, size);
	}
	insight_project_files_free(membership);
	g_key_file_unref(key);
	return config;
}

/* EN: Reject claimed paths, existing destinations and symlinks before creating a draft or new file.
 * RU: Отклоняет занятые пути, существующие файлы и ссылки перед созданием файла или черновика. */
static gboolean available(GFile *root, const InsightAiFile *file, const gchar *path, GError **error)
{
	if (document_find_by_filename(path) || insight_ai_drafts_exists(path))
	{
		g_set_error(error, G_IO_ERROR, G_IO_ERROR_EXISTS, "A document or draft already uses %s", path);
		return FALSE;
	}
	gchar **parts = g_strsplit(file->name, "/", -1);
	GFile *node = g_object_ref(root);
	gboolean ok = TRUE;
	for (guint n = 0; parts[n] && ok; n++)
	{
		GFile *child = g_file_get_child_for_display_name(node, parts[n], error);
		g_clear_object(&node);
		node = child;
		if (!node)
			ok = FALSE;
		else
		{
			GFileType type = g_file_query_file_type(node, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL);
			ok = type == G_FILE_TYPE_UNKNOWN || (parts[n + 1] && type == G_FILE_TYPE_DIRECTORY);
			if (!ok)
				g_set_error(error, G_IO_ERROR, G_IO_ERROR_EXISTS, "The generated path is occupied: %s", path);
		}
	}
	g_clear_object(&node);
	g_strfreev(parts);
	return ok;
}

/* EN: Open reviewed new files at paths from the disk or text below root. A new project opens its first source.
 * RU: Открывает новые files по paths с диска либо из текста. В новом проекте открывает первый исходник. */
static void open_sources(const gchar *root, const GPtrArray *paths, const GPtrArray *files, gboolean saved,
	gboolean new_project)
{
	guint count = new_project ? MIN(paths->len, 1) : paths->len;
	for (guint n = 0; n < count; n++)
	{
		const gchar *path = g_ptr_array_index(paths, n);
		const InsightAiFile *file = g_ptr_array_index(files, n);
		if (saved)
		{
			gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
			if (native)
				document_open_file(native, FALSE, NULL, "UTF-8");
			g_free(native);
		}
		else
		{
			gsize size;
			const gchar *data = g_bytes_get_data(file->data, &size);
			gchar *text = g_strndup(data ? data : "", size);
			insight_ai_drafts_document(root, path, text);
			g_free(text);
		}
	}
}

/* EN: Stage the reviewed project snapshots from files below root, with the original request.
 * project identifies the owning database. Return NULL without error for a no-op.
 * RU: Подготавливает снимки files под root в базе project с исходным запросом request.
 * Для пустой правки возвращает NULL, при сбое сохраняет описание в error. */
static GFile *stage_history(const gchar *root, const gchar *project, const gchar *request,
	const GPtrArray *files, GError **error)
{
	GKeyFile *batch = g_key_file_new();
	gboolean valid = TRUE;
	for (guint n = 0; valid && n < files->len; n++)
	{
		const InsightAiFile *file = g_ptr_array_index(files, n);
		gchar *before = file->base_sha256 ? insight_ai_workspace_original(root, file) : g_strdup("");
		if (!before)
		{
			g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Cannot capture the source before applying: %s", file->name);
			valid = FALSE;
			break;
		}
		gsize size;
		const gchar *raw = g_bytes_get_data(file->data, &size);
		gchar *after = g_strndup(raw ? raw : "", size);
		gchar *path = g_build_filename(root, file->name, NULL);
		insight_ai_changes_add(batch, path, before, after, !file->base_sha256);
		g_free(path);
		g_free(after);
		g_free(before);
	}
	GFile *pending = valid && g_key_file_has_group(batch, "change") ?
		insight_ai_changes_stage(project, request, batch, error) : NULL;
	g_key_file_unref(batch);
	return pending;
}

/* EN: Apply files below root according to placement. Report opened project, save_failures or an error.
 * RU: Применяет files внутри root по placement. Возвращает opened, число ошибок save_failures либо error. */
gboolean insight_ai_apply_sources(GFile *root, const GPtrArray *files,
	const InsightAiPlacement *placement, gboolean *opened, guint *save_failures, GError **error)
{
	if (!g_file_is_native(root))
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Choose a local folder for generated source files.");
		return FALSE;
	}
	gchar *native_root = g_file_get_path(root);
	gchar *utf8_root = g_filename_to_utf8(native_root, -1, NULL, NULL, error);
	g_free(native_root);
	if (!utf8_root)
		return FALSE;

	const gchar *name = placement->name;
	gboolean standalone = placement->mode == INSIGHT_AI_EDITOR_FILES;
	if (!name && g_file_query_file_type(root, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) != G_FILE_TYPE_DIRECTORY)
	{
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_DIRECTORY,
			"The project folder is unavailable or points to a different folder.");
		g_free(utf8_root);
		return FALSE;
	}
	GPtrArray *new_files = g_ptr_array_new();
	for (guint i = 0; i < files->len; i++)
	{
		const InsightAiFile *file = g_ptr_array_index(files, i);
		if (!file->base_sha256)
			g_ptr_array_add(new_files, (gpointer)file);
	}
	GPtrArray *paths = membership_paths(utf8_root, new_files);
	gboolean ok = TRUE;
	for (guint i = 0; i < paths->len && ok; i++)
	{
		const gchar *path = g_ptr_array_index(paths, i);
		ok = available(root, g_ptr_array_index(new_files, i), path, error);
		if (ok && standalone && insight_workbench_path_in_project(path))
		{
			g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
				"Choose a folder outside the current project's file rules.");
			ok = FALSE;
		}
	}
	GPtrArray *edits = ok ? insight_ai_workspace_prepare_edits(root, files, error) : NULL;
	ok = edits != NULL;
	gchar *filename = name ? g_strconcat(name, "." GEANY_PROJECT_EXT, NULL) : NULL;
	GBytes *config = ok && name ? project_config(name, utf8_root, paths, error) : NULL;
	GFile *pending = NULL;
	gchar *project = name ? g_build_filename(utf8_root, filename, NULL) :
		app->project ? g_strdup(app->project->file_name) : NULL;
	if (ok && (!name || config) && !standalone && project && placement->request && *placement->request)
	{
		GError *journal_error = NULL;
		pending = stage_history(utf8_root, project, placement->request, files, &journal_error);
		if (journal_error)
		{
			g_propagate_error(error, journal_error);
			ok = FALSE;
		}
	}
	g_free(project);
	GPtrArray *created = NULL;
	if (ok && new_files->len)
	{
		if (placement->save_new)
		{
			created = !name || config ? insight_ai_sources_write(root, new_files, filename, config, error) : NULL;
			ok = created != NULL;
			if (ok && !name && !standalone && !insight_workbench_add_ai_sources(paths, error))
			{
				insight_ai_sources_rollback(created);
				ok = FALSE;
			}
		}
		else if (!standalone)
		{
			ok = insight_ai_drafts_add(utf8_root, new_files, paths, error);
			if (ok)
				insight_workbench_drafts_refresh();
		}
	}
	if (ok)
		*save_failures = insight_ai_workspace_apply_edits(edits, placement->save_edits);
	insight_ai_changes_finish(pending, ok);
	if (ok && name && document_account_for_unsaved() && project_ask_close())
	{
		GFile *metadata = g_file_get_child_for_display_name(root, filename, NULL);
		gchar *locale = metadata ? g_file_get_path(metadata) : NULL;
		*opened = locale && project_load_file_with_session(locale);
		g_free(locale);
		g_clear_object(&metadata);
	}
	if (ok && placement->open_new && (!name || *opened))
		open_sources(utf8_root, paths, new_files, placement->save_new, name != NULL);
	if (ok && placement->analyse)
	{
		GPtrArray *affected = membership_paths(utf8_root, files);
		insight_ai_analyze_sources(affected, !standalone && (!name || *opened));
		g_ptr_array_unref(affected);
	}
	g_clear_pointer(&created, g_ptr_array_unref);
	g_clear_pointer(&config, g_bytes_unref);
	g_clear_pointer(&edits, g_ptr_array_unref);
	g_ptr_array_unref(paths);
	g_ptr_array_unref(new_files);
	g_free(filename);
	g_free(utf8_root);
	return ok;
}
