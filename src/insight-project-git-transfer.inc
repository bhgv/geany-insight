/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Serialize a reviewed transfer as one commit of the project's saved-source history.
 * RU: Записывает проверенный перенос одним коммитом в историю сохранённых исходников проекта. */

typedef struct
{
	gchar *path;
	GBytes *contents;
	gboolean executable;
} TransferEntry;

/* EN: Release entry data and the immutable contents used by the Git worker.
 * RU: Освобождает data и снимок содержимого для обработчика Git. */
static void free_transfer_entry(gpointer data)
{
	TransferEntry *entry = data;
	g_free(entry->path);
	g_clear_pointer(&entry->contents, g_bytes_unref);
	g_free(entry);
}

/* EN: Copy files in the chosen restore direction into entries owned by the history job.
 * RU: Копирует files с учётом restore в записи для задачи истории. */
static GPtrArray *copy_transfer(const GPtrArray *files, gboolean restore)
{
	GPtrArray *entries = g_ptr_array_new_with_free_func(free_transfer_entry);
	for (guint n = 0; n < files->len; n++)
	{
		TransferFile *file = files->pdata[n];
		const TransferVersion *version = restore ? &file->before : &file->after;
		TransferEntry *entry = g_new0(TransferEntry, 1);
		entry->path = g_strconcat("files/", file->relative, NULL);
		entry->contents = version->text ? g_bytes_new(version->text, strlen(version->text)) : NULL;
		entry->executable = (version->mode & 0111) != 0;
		g_ptr_array_add(entries, entry);
	}
	return entries;
}

/* EN: Write all job entries in one private Git commit. Return whether Git accepted it.
 * RU: Записывает все записи job в один закрытый коммит Git и возвращает результат. */
static gboolean save_transfer(StateJob *job)
{
	StateImport state = start_import(job, job->restore ? "Restore experiment transfer\n" : "Apply reviewed project transfer\n");
	for (guint n = 0; n < job->transfer->len; n++)
	{
		TransferEntry *entry = job->transfer->pdata[n];
		insight_version_set(&state, entry->path, entry->contents, entry->executable);
	}
	return insight_version_finish(&state);
}
