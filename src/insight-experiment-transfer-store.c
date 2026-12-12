/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Store both sides of reviewed transfers as one durable private Git commit per batch.
 * RU: Хранит обе стороны переноса в одном закрытом коммите Git на пакет. */
#include "insight-experiment-transfer-data.h"
#include "insight-ai-change-git.h"
#include <string.h>

/* EN: Append size-delimited text for entry to a fast-import stream.
 * RU: Добавляет текст text для entry с указанием длины в поток fast-import. */
static void snapshot_blob(GString *stream, const gchar *entry, const gchar *text)
{
	g_string_append_printf(stream, "M 100644 inline %s\ndata %" G_GSIZE_FORMAT "\n%s\n",
		entry, strlen(text), text);
}

/* EN: Save files from review of base and tip in directory's Git, returning the transfer ref id.
 * RU: Сохраняет files из просмотра base и tip в Git-хранилище directory, возвращая ID переноса. */
gchar *insight_transfer_save(const gchar *directory, const gchar *base, const gchar *tip, GPtrArray *files)
{
	gchar *id = g_uuid_string_random();
	GString *stream = g_string_new(NULL);
	gint64 time = g_get_real_time();
	g_string_append_printf(stream, "commit refs/heads/experiment-transfers/%s\n"
		"committer Geany Insight <insight@localhost> %" G_GINT64_FORMAT " +0000\n"
		"data 19\nExperiment transfer\n", id, time / G_USEC_PER_SEC);
	GKeyFile *record = g_key_file_new();
	g_key_file_set_int64(record, "transfer", "time-us", time);
	g_key_file_set_string(record, "transfer", "base", base);
	g_key_file_set_string(record, "transfer", "tip", tip);
	g_key_file_set_integer(record, "transfer", "files", files->len);
	for (guint n = 0; n < files->len; n++)
	{
		TransferFile *file = files->pdata[n];
		gchar *group = g_strdup_printf("file-%u", n);
		g_key_file_set_string(record, group, "path", file->relative);
		const TransferVersion *versions[] = {&file->before, &file->after};
		const gchar *names[] = {"before", "after"};
		for (guint s = 0; s < G_N_ELEMENTS(versions); s++)
		{
			if (!versions[s]->text)
				continue;
			gchar *entry = g_strdup_printf("%s/%u", names[s], n);
			snapshot_blob(stream, entry, versions[s]->text);
			g_key_file_set_integer(record, group, names[s], versions[s]->mode);
			g_free(entry);
		}
		g_free(group);
	}
	gchar *data = g_key_file_to_data(record, NULL, NULL);
	snapshot_blob(stream, "record", data);
	const gchar *args[] = {"fast-import", "--quiet", NULL};
	gchar *output = insight_private_git_run(directory, args, g_string_append(stream, "\ndone\n")->str);
	if (!output)
		g_clear_pointer(&id, g_free);
	g_free(output);
	g_free(data);
	g_key_file_unref(record);
	g_string_free(stream, TRUE);
	return id;
}

/* EN: Load the full restore point for commit in directory. Return NULL if any recorded blob is missing.
 * RU: Загружает точку восстановления commit из directory. При отсутствии снимка возвращает NULL. */
GPtrArray *insight_transfer_load(const gchar *directory, const gchar *commit)
{
	gchar *metadata = insight_ai_change_git_show(directory, commit, "record");
	GKeyFile *record = g_key_file_new();
	GPtrArray *files = NULL;
	if (metadata && g_key_file_load_from_data(record, metadata, -1, 0, NULL))
	{
		gint count = g_key_file_get_integer(record, "transfer", "files", NULL);
		if (count > 0 && count <= 2 * TRANSFER_LIMIT)
			files = g_ptr_array_new_with_free_func(insight_transfer_file_free);
		for (gint n = 0; files && n < count; n++)
		{
			TransferFile *file = g_new0(TransferFile, 1);
			gchar *group = g_strdup_printf("file-%d", n);
			file->relative = g_key_file_get_string(record, group, "path", NULL);
			gboolean valid = file->relative != NULL;
			TransferVersion *versions[] = {&file->before, &file->after};
			const gchar *names[] = {"before", "after"};
			for (guint s = 0; valid && s < G_N_ELEMENTS(versions); s++)
			{
				if (!g_key_file_has_key(record, group, names[s], NULL))
					continue;
				gchar *entry = g_strdup_printf("%s/%d", names[s], n);
				versions[s]->text = insight_ai_change_git_show(directory, commit, entry);
				versions[s]->mode = g_key_file_get_integer(record, group, names[s], NULL);
				valid = versions[s]->text && strlen(versions[s]->text) <= TRANSFER_FILE_LIMIT &&
					versions[s]->mode <= 0777;
				g_free(entry);
			}
			g_ptr_array_add(files, file);
			g_free(group);
			if (!valid)
				g_clear_pointer(&files, g_ptr_array_unref);
		}
	}
	g_key_file_unref(record);
	g_free(metadata);
	return files;
}
