/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Stores shell session state in the local editor profile, keyed by source path.
 * RU: Хранит состояние оболочки в локальном профиле редактора с привязкой к пути. */

/* EN: Return whether doc is an editor buffer handled by the Bash and ash tools.
 * RU: Проверяет, поддерживается ли буфер doc инструментами Bash и ash. */
static gboolean shell_document(GeanyDocument *doc)
{
	return DOC_VALID(doc) && doc->file_type && (doc->file_type->id == GEANY_FILETYPES_SH ||
		doc->file_type == filetypes_lookup_by_name("Bash") ||
		doc->file_type == filetypes_lookup_by_name("Ash"));
}

/* EN: Return the owned state filename for doc and suffix, or NULL for an unnamed buffer.
 * RU: Возвращает выделенный путь файла состояния doc с суффиксом suffix либо NULL для буфера без имени. */
static gchar *shell_state_path(GeanyDocument *doc, const gchar *suffix)
{
	if (!doc->real_path)
		return NULL;
	gchar *id = g_compute_checksum_for_string(G_CHECKSUM_SHA256, doc->real_path, -1);
	gchar *filename = g_strconcat(id, suffix, NULL);
	gchar *path = g_build_filename(app->configdir, "insight", "shell", filename, NULL);
	g_free(filename);
	g_free(id);
	return path;
}

/* EN: Read doc's state with suffix. Return an owned key file or NULL if absent or unreadable.
 * RU: Читает состояние doc с суффиксом suffix. Возвращает файл ключей либо NULL при отсутствии или сбое. */
static GKeyFile *shell_state_read(GeanyDocument *doc, const gchar *suffix)
{
	gchar *path = shell_state_path(doc, suffix);
	GStatBuf info;
	GKeyFile *key = NULL;
	if (path && g_stat(path, &info) == 0 && S_ISREG(info.st_mode) && info.st_size <= 1024 * 1024)
	{
		key = g_key_file_new();
		if (!g_key_file_load_from_file(key, path, G_KEY_FILE_NONE, NULL))
			g_clear_pointer(&key, g_key_file_unref);
	}
	g_free(path);
	return key;
}

/* EN: Atomically replace key for doc and suffix, or remove that state when key is NULL.
 * Unnamed buffers remain in memory. Return false with error on I/O failure.
 * RU: Атомарно заменяет состояние doc с суффиксом suffix из key или удаляет при NULL.
 * Буферы без имени остаются в памяти. При сбое возвращает false с error. */
static gboolean shell_state_write(GeanyDocument *doc, const gchar *suffix, GKeyFile *key, GError **error)
{
	gchar *path = shell_state_path(doc, suffix);
	if (!path)
		return TRUE;
	gboolean saved;
	if (key)
	{
		gchar *parent = g_path_get_dirname(path);
		saved = g_mkdir_with_parents(parent, 0700) == 0;
		if (saved)
		{
			gsize length;
			gchar *contents = g_key_file_to_data(key, &length, NULL);
			saved = g_file_set_contents(path, contents, length, error);
			g_free(contents);
		}
		else
			g_set_error_literal(error, G_FILE_ERROR, g_file_error_from_errno(errno), g_strerror(errno));
		g_free(parent);
	}
	else
	{
		saved = g_unlink(path) == 0 || errno == ENOENT;
		if (!saved)
			g_set_error_literal(error, G_FILE_ERROR, g_file_error_from_errno(errno), g_strerror(errno));
	}
	g_free(path);
	return saved;
}
