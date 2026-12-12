/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Captures indexed project permissions and protects multi-file AI edits against stale text.
 * RU: Собирает доступные исходники проекта и защищает пакет правок ИИ от устаревшего текста. */

#include "../insight/desktop/glib_compat.h"
#include "geany.h"
#include "document.h"
#include "editor.h"
#include "insight-ai-workspace.h"
#include "insight-ai-drafts.h"
#include "insight-experiment-git.h"
#include "insight-workbench.h"
#include "sciwrappers.h"
#include "../insight/desktop/ai_source_plan.h"
#include <string.h>

typedef struct
{
	GeanyDocument *doc;
	const InsightAiFile *file;
	gsize length;
} BufferEdit;

/* EN: Copy doc's bounded editor text, writing its length to length.
 * RU: Копирует ограниченный текст doc и записывает его длину в length. */
static gchar *buffer_text(GeanyDocument *doc, gsize *length)
{
	gint size = sci_get_length(doc->editor->sci);
	if (size > 131072)
		return NULL;
	gchar *text = sci_get_contents(doc->editor->sci, size + 1);
	if (!g_utf8_validate(text, size, NULL))
	{
		g_free(text);
		return NULL;
	}
	*length = size;
	return text;
}

/* EN: Return a checked project-relative name from the absolute UTF-8 path under root.
 * RU: Возвращает проверенное относительное имя абсолютного пути UTF-8 path под root. */
gchar *insight_ai_workspace_relative(const gchar *root, const gchar *path)
{
	GFile *base = g_file_new_for_path(root);
	GFile *file = g_file_new_for_path(path);
	gchar *relative = g_file_get_relative_path(base, file);
	g_object_unref(file);
	g_object_unref(base);
	if (relative)
	{
		g_strdelimit(relative, "\\", '/');
		gchar **parts = g_strsplit(relative, "/", -1);
		gboolean valid = strlen(relative) <= 512;
		for (guint i = 0; parts[i] && valid; i++)
			valid = insight_ai_source_component_valid(parts[i]);
		g_strfreev(parts);
		if (!valid)
			g_clear_pointer(&relative, g_free);
	}
	return relative;
}

/* EN: Serialize root and owned paths, capturing origin, buffers and optionally relations.
 * If editor_context is enabled, include editor state. Return the manifest or set error on overflow.
 * RU: Сериализует root и переданные во владение paths, включая origin, буферы и по выбору relations.
 * При editor_context добавляет данные редактора. Возвращает манифест либо error при превышении лимита. */
static gchar *capture_paths(const gchar *root, const gchar *origin, GPtrArray *paths,
	gboolean include_relations, gboolean editor_context, GError **error)
{
	GHashTable *eligible = g_hash_table_new(g_str_hash, g_str_equal);
	GHashTable *added = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	if (origin)
		g_hash_table_add(eligible, (gpointer)origin);
	for (guint i = 0; i < paths->len; i++)
		g_hash_table_add(eligible, g_ptr_array_index(paths, i));
	GKeyFile *manifest = g_key_file_new();
	gchar *encoded_root = g_base64_encode((const guchar *)root, strlen(root));
	g_key_file_set_string(manifest, "workspace", "root", encoded_root);
	g_free(encoded_root);
	GString *list = g_string_new(NULL);
	gsize editor_bytes = 0;
	GeanyDocument *selected_doc = origin ? document_find_by_filename(origin) : NULL;
	for (guint index = 0; editor_context && index <= documents_array->len; index++)
	{
		GeanyDocument *doc = index == 0 ? selected_doc : g_ptr_array_index(documents_array, index - 1);
		if (!DOC_VALID(doc))
			continue;
		if (!doc->file_name || !g_hash_table_contains(eligible, doc->file_name))
			continue;
		gchar *name = insight_ai_workspace_relative(root, doc->file_name);
		if (!name || g_hash_table_contains(added, name))
		{
			g_free(name);
			continue;
		}
		gchar *path = g_base64_encode((const guchar *)name, strlen(name));
		if (list->len + strlen(path) + 1 > 160000)
		{
			g_free(path);
			g_free(name);
			break;
		}
		g_string_append_printf(list, "%s ", path);
		g_hash_table_add(added, name);
		g_free(path);
		gsize size = 0;
		gchar *text = buffer_text(doc, &size);
		gchar *key = g_compute_checksum_for_string(G_CHECKSUM_SHA256, name, -1);
		gchar *body = text && editor_bytes + size <= 360 * 1024 ?
			g_base64_encode((const guchar *)text, size) : NULL;
		g_key_file_set_string(manifest, "buffers", key, body ? body : "!");
		if (body)
			editor_bytes += size;
		g_free(body);
		g_free(key);
		g_free(text);
	}
	for (guint i = 0; i < paths->len && list->len < 160000; i++)
	{
		gchar *name = insight_ai_workspace_relative(root, g_ptr_array_index(paths, i));
		if (name && !g_hash_table_contains(added, name))
		{
			gchar *encoded = g_base64_encode((const guchar *)name, strlen(name));
			g_string_append_printf(list, "%s ", encoded);
			g_free(encoded);
			g_hash_table_add(added, name);
			gchar *draft = editor_context ? insight_ai_drafts_text(g_ptr_array_index(paths, i)) : NULL;
			if (draft)
			{
				gsize size = strlen(draft);
				gchar *key = g_compute_checksum_for_string(G_CHECKSUM_SHA256, name, -1);
				gchar *body = editor_bytes + size <= 360 * 1024 ?
					g_base64_encode((const guchar *)draft, size) : NULL;
				g_key_file_set_string(manifest, "buffers", key, body ? body : "!");
				if (body)
					editor_bytes += size;
				g_free(body);
				g_free(key);
				g_free(draft);
			}
		}
		else
			g_free(name);
	}
	g_key_file_set_string(manifest, "workspace", "paths", list->str);
	gchar *relations = include_relations ? insight_workbench_ai_relations(root, added, origin) : NULL;
	if (relations && *relations)
	{
		gchar *encoded = g_base64_encode((const guchar *)relations, strlen(relations));
		g_key_file_set_string(manifest, "workspace", "relations", encoded);
		g_free(encoded);
	}
	g_free(relations);
	gchar *result = g_key_file_to_data(manifest, NULL, NULL);
	if (strlen(result) > 786432)
	{
		g_clear_pointer(&result, g_free);
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "The AI project manifest exceeds its limit.");
	}
	g_string_free(list, TRUE);
	g_key_file_unref(manifest);
	g_hash_table_unref(eligible);
	g_hash_table_unref(added);
	g_ptr_array_unref(paths);
	return result;
}

/* EN: Capture the indexed workspace below root with optional origin and overflow error.
 * RU: Возвращает индексированную область root с origin и возможной ошибкой лимита error. */
gchar *insight_ai_workspace_capture(const gchar *root, const gchar *origin, GError **error)
{
	return capture_paths(root, origin, insight_workbench_source_paths(NULL, 10000), TRUE, TRUE, error);
}

/* EN: Capture existing source paths in directory/id under root, using open buffers if editor_context is set.
 * Return the manifest or set error. With editor_context off, only disk I/O is used.
 * RU: Собирает файлы directory/id под root, с буферами при editor_context. Возвращает манифест либо error.
 * При выключенном editor_context используются только данные диска. */
static gchar *capture_experiment(const gchar *root, const gchar *directory, const gchar *id,
	gboolean editor_context, GError **error)
{
	GPtrArray *names = insight_experiment_paths(directory, id, NULL, FALSE);
	GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
	for (guint n = 0; n < names->len; n++)
	{
		gchar *path = insight_experiment_source_path(root, names->pdata[n], FALSE);
		if (path)
			g_ptr_array_add(paths, path);
	}
	g_ptr_array_unref(names);
	return capture_paths(root, NULL, paths, FALSE, editor_context, error);
}

/* EN: Return a manifest of directory/id rooted at root with open buffers, or set error.
 * RU: Возвращает манифест directory/id из root с открытыми буферами либо задаёт error. */
gchar *insight_ai_workspace_experiment(const gchar *root, const gchar *directory, const gchar *id, GError **error)
{
	return capture_experiment(root, directory, id, TRUE, error);
}

/* EN: Return a disk-only manifest of a fresh worktree directory/id rooted at root, or set error.
 * RU: Возвращает дисковый манифест новой копии directory/id из root либо задаёт error. */
gchar *insight_ai_workspace_experiment_disk(const gchar *root, const gchar *directory, const gchar *id, GError **error)
{
	return capture_experiment(root, directory, id, FALSE, error);
}

/* EN: Resolve file under root through real directories only. Return an owned file or NULL.
 * RU: Определяет file в root через реальные папки. Возвращает выделенный объект либо NULL. */
static GFile *source_file(GFile *root, const InsightAiFile *file)
{
	gchar **parts = g_strsplit(file->name, "/", -1);
	GFile *current = g_object_ref(root);
	for (guint i = 0; parts[i] && current; i++)
	{
		GFile *parent = current;
		current = g_file_get_child_for_display_name(parent, parts[i], NULL);
		g_object_unref(parent);
		GFileType type = parts[i + 1] ? G_FILE_TYPE_DIRECTORY : G_FILE_TYPE_REGULAR;
		if (current && g_file_query_file_type(current, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) != type)
			g_clear_object(&current);
	}
	g_strfreev(parts);
	return current;
}

/* EN: Read the current source for file below root for the review pane. Return owned text or NULL.
 * RU: Читает текущий file из root для просмотра. Возвращает выделенный текст либо NULL. */
gchar *insight_ai_workspace_original(const gchar *root, const InsightAiFile *file)
{
	if (!root || !file->base_sha256)
		return NULL;
	gchar *path = g_build_filename(root, file->name, NULL);
	GeanyDocument *doc = document_find_by_filename(path);
	gsize size = 0;
	gchar *text = DOC_VALID(doc) ? buffer_text(doc, &size) : insight_ai_drafts_text(path);
	g_free(path);
	if (!DOC_VALID(doc) && !text)
	{
		gchar *native = g_filename_from_utf8(root, -1, NULL, NULL, NULL);
		GFile *folder = native ? g_file_new_for_path(native) : NULL;
		GFile *source = folder ? source_file(folder, file) : NULL;
		GFileInputStream *stream = source ? g_file_read(source, NULL, NULL) : NULL;
		if (stream)
		{
			text = g_malloc(131074);
			if (g_input_stream_read_all(G_INPUT_STREAM(stream), text, 131073, &size, NULL, NULL) &&
				size <= 131072 && g_utf8_validate(text, size, NULL))
				text[size] = '\0';
			else
				g_clear_pointer(&text, g_free);
		}
		g_clear_object(&stream);
		g_clear_object(&source);
		g_clear_object(&folder);
		g_free(native);
	}
	return text;
}

/* EN: Open and validate each edited file in files under root before mutating any buffer.
 * RU: Открывает и проверяет изменяемые files в root до любой правки буферов. */
GPtrArray *insight_ai_workspace_prepare_edits(GFile *root, const GPtrArray *files, GError **error)
{
	GPtrArray *edits = g_ptr_array_new_with_free_func(g_free);
	for (guint i = 0; i < files->len; i++)
	{
		const InsightAiFile *file = g_ptr_array_index(files, i);
		if (!file->base_sha256)
			continue;
		GFile *source = source_file(root, file);
		gchar *path = source ? g_file_get_path(source) : NULL;
		gchar *utf8 = path ? g_filename_to_utf8(path, -1, NULL, NULL, NULL) : NULL;
		GeanyDocument *doc = utf8 ? document_find_by_filename(utf8) : NULL;
		if (!doc && path)
			doc = document_open_file(path, FALSE, NULL, NULL);
		if (!source)
		{
			gchar *native_root = g_file_get_path(root);
			gchar *utf8_root = g_filename_to_utf8(native_root, -1, NULL, NULL, NULL);
			gchar *draft_path = utf8_root ? g_build_filename(utf8_root, file->name, NULL) : NULL;
			gchar *draft = insight_ai_drafts_text(draft_path);
			if (draft)
			{
				doc = document_find_by_filename(draft_path);
				if (!doc)
					doc = insight_ai_drafts_open(draft_path);
			}
			g_free(draft);
			g_free(draft_path);
			g_free(utf8_root);
			g_free(native_root);
		}
		g_clear_object(&source);
		g_free(path);
		g_free(utf8);
		gsize size = 0;
		gchar *text = DOC_VALID(doc) && !doc->readonly && !SSM(doc->editor->sci, SCI_GETREADONLY, 0, 0) ?
			buffer_text(doc, &size) : NULL;
		gchar *digest = text ? g_compute_checksum_for_string(G_CHECKSUM_SHA256, text, size) : NULL;
		gboolean same = !g_strcmp0(digest, file->base_sha256);
		g_free(digest);
		g_free(text);
		if (!same)
		{
			g_set_error(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG,
				"Source changed, is unavailable or is read-only: %s", file->name);
			g_ptr_array_unref(edits);
			return NULL;
		}
		BufferEdit *edit = g_new0(BufferEdit, 1);
		edit->doc = doc;
		edit->file = file;
		edit->length = size;
		g_ptr_array_add(edits, edit);
	}
	return edits;
}

/* EN: Apply validated edits as one undo per buffer. When save is set, return the number of failed saves.
 * RU: Применяет проверенные edits с одной отменой на буфер. При save возвращает число ошибок сохранения. */
guint insight_ai_workspace_apply_edits(const GPtrArray *edits, gboolean save)
{
	guint failures = 0;
	for (guint i = 0; i < edits->len; i++)
	{
		BufferEdit *edit = g_ptr_array_index(edits, i);
		ScintillaObject *sci = edit->doc->editor->sci;
		gsize size;
		const gchar *text = g_bytes_get_data(edit->file->data, &size);
		SSM(sci, SCI_BEGINUNDOACTION, 0, 0);
		SSM(sci, SCI_SETTARGETRANGE, 0, edit->length);
		SSM(sci, SCI_REPLACETARGET, size, (sptr_t)(text ? text : ""));
		SSM(sci, SCI_ENDUNDOACTION, 0, 0);
		if (save && !document_save_file(edit->doc, FALSE) && edit->doc->changed)
			failures++;
	}
	return failures;
}

/* EN: Match a source in text relative to directory and within root if given.
 * Return the allocated filename and set line for compiler messages or Python tracebacks.
 * RU: Находит исходник в text относительно directory и внутри root, если указан.
 * Возвращает выделенный путь и задаёт line по сообщению компилятора или трассировке Python. */
gchar *insight_ai_diagnostics_anchor(const gchar *text, const gchar *directory,
	const gchar *root, gint *line)
{
	GRegex *regex = g_regex_new("(?m)^\\h*(?|File \"([^\"\\r\\n]+)\", line ([1-9][0-9]*)|"
		"([^\\r\\n]+?\\.[-[:alnum:]_]+)[:(]([1-9][0-9]*))(?=[:),\\s]|$)", 0, 0, NULL);
	GMatchInfo *match = NULL;
	g_regex_match(regex, text ? text : "", 0, &match);
	GFile *project = root ? g_file_new_for_path(root) : NULL;
	const gchar *base = directory && g_path_is_absolute(directory) ? directory : root;
	gchar *found = NULL;
	*line = 0;
	while (g_match_info_matches(match) && !found)
	{
		gchar *name = g_match_info_fetch(match, 1);
		gchar *number = g_match_info_fetch(match, 2);
		guint64 position = 0;
		gchar *path = insight_canonicalize_filename(name, base);
		GFile *source = g_file_new_for_path(path);
		gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
		if ((!project || g_file_has_prefix(source, project)) &&
			g_ascii_string_to_unsigned(number, 10, 1, G_MAXINT, &position, NULL) &&
			(document_find_by_filename(path) || (native && g_file_test(native, G_FILE_TEST_IS_REGULAR))))
		{
			found = g_steal_pointer(&path);
			*line = position;
		}
		g_object_unref(source);
		g_free(native);
		g_free(path);
		g_free(number);
		g_free(name);
		g_match_info_next(match, NULL);
	}
	g_clear_object(&project);
	g_match_info_free(match);
	g_regex_unref(regex);
	return found;
}
