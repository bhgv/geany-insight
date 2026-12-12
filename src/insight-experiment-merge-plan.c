/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Plan text and path changes against the common ancestor of an experiment and project.
 * RU: Планирует правки текста и путей от общего предка проекта и эксперимента. */
#include "insight-experiment-transfer-data.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-git.h"
#include <glib/gstdio.h>
#include <string.h>

/* EN: Release text and etag and reset version to a missing file.
 * RU: Освобождает текст и etag, очищает version до отсутствующего файла. */
void insight_transfer_version_clear(TransferVersion *version)
{
	g_clear_pointer(&version->text, g_free);
	g_clear_pointer(&version->etag, g_free);
	version->mode = 0;
}

/* EN: Release a file transfer data and its snapshots.
 * RU: Освобождает запись переноса data и её снимки. */
void insight_transfer_file_free(gpointer data)
{
	TransferFile *file = data;
	if (file)
	{
		g_free(file->relative);
		insight_transfer_version_clear(&file->before);
		insight_transfer_version_clear(&file->after);
		g_free(file);
	}
}

/* EN: Free a preview change data, including both endpoints of a rename.
 * RU: Освобождает правку data, включая обе стороны переименования. */
void insight_transfer_change_free(gpointer data)
{
	TransferChange *change = data;
	insight_transfer_file_free(change->primary);
	insight_transfer_file_free(change->destination);
	g_free(change);
}

/* EN: Read a regular UTF-8 Git blob object in directory within the transfer limit.
 * zero mode means absent. Return FALSE for unsupported types or unreadable objects.
 * RU: Читает обычный blob UTF-8 object в directory в пределах лимита.
 * Нулевой mode означает отсутствие. Для неподдерживаемых объектов возвращает FALSE. */
static gboolean read_blob(const gchar *directory, const gchar *object, const gchar *mode, TransferVersion *version)
{
	if (!strcmp(mode, "000000"))
		return TRUE;
	if (strcmp(mode, "100644") && strcmp(mode, "100755"))
		return FALSE;
	const gchar *size_args[] = {"cat-file", "-s", object, NULL};
	gchar *size = insight_private_git_run(directory, size_args, NULL);
	guint64 length = size ? g_ascii_strtoull(size, NULL, 10) : G_MAXUINT64;
	g_free(size);
	if (length > TRANSFER_FILE_LIMIT)
		return FALSE;
	const gchar *read_args[] = {"cat-file", "blob", object, NULL};
	version->text = insight_private_git_run(directory, read_args, NULL);
	version->mode = !strcmp(mode, "100755") ? 0755 : 0644;
#ifdef G_OS_WIN32
	version->mode = 0644;
#endif
	return version->text && strlen(version->text) == length;
}

/* EN: Merge ours, base and theirs with Git in directory. Return UTF-8 result and report conflict markers.
 * Return NULL on I/O or Git failure.
 * RU: Сливает ours, base и theirs через Git в directory. Возвращает текст UTF-8, отмечает конфликты.
 * При ошибке ввода-вывода или Git возвращает NULL. */
gchar *insight_transfer_merge_text(const gchar *directory, const gchar *ours, const gchar *base,
	const gchar *theirs, gboolean *conflict)
{
	if (!strcmp(ours, base) || !strcmp(ours, theirs))
		return g_strdup(theirs);
	if (!strcmp(theirs, base))
		return g_strdup(ours);
	gchar *folder = g_build_filename(directory, "merge-XXXXXX", NULL);
	gchar *result = NULL;
	if (g_mkdtemp(folder))
	{
		gchar *paths[] = {g_build_filename(folder, "ours", NULL), g_build_filename(folder, "base", NULL),
			g_build_filename(folder, "theirs", NULL)};
		if (g_file_set_contents(paths[0], ours, -1, NULL) && g_file_set_contents(paths[1], base, -1, NULL) &&
			g_file_set_contents(paths[2], theirs, -1, NULL))
		{
			const gchar *args[] = {"merge-file", "-p", "--diff3", "-L", "Working project", "-L", "Common ancestor",
				"-L", "Experiment", "--", paths[0], paths[1], paths[2], NULL};
			GSubprocess *child = insight_private_git_spawn(directory, args, G_SUBPROCESS_FLAGS_STDOUT_PIPE |
				G_SUBPROCESS_FLAGS_STDERR_SILENCE);
			if (child && g_subprocess_communicate_utf8(child, NULL, NULL, &result, NULL, NULL) &&
				g_subprocess_get_if_exited(child) && g_subprocess_get_exit_status(child) <= 127 &&
				result && strlen(result) <= 4 * TRANSFER_FILE_LIMIT)
				*conflict = !g_subprocess_get_successful(child);
			else
				g_clear_pointer(&result, g_free);
			g_clear_object(&child);
		}
		for (guint n = 0; n < G_N_ELEMENTS(paths); n++)
		{
			g_unlink(paths[n]);
			g_free(paths[n]);
		}
		g_rmdir(folder);
	}
	g_free(folder);
	return result;
}

/* EN: Allocate a file candidate for path under files/ in the private Git tree.
 * RU: Создаёт запись для пути path под files/ в закрытом дереве Git. */
static TransferFile *new_file(const gchar *path)
{
	TransferFile *file = g_new0(TransferFile, 1);
	file->relative = g_strdup(path + strlen("files/"));
	return file;
}

/* EN: Populate change from raw Git fields in directory, resolving candidates against files in root.
 * RU: Заполняет change по полям fields Git в directory, сопоставляя их с файлами root. */
static void plan_change(TransferChange *change, const gchar *directory, const gchar *root, gchar **fields)
{
	TransferVersion base = {0}, theirs = {0};
	TransferFile *from = change->primary;
	TransferFile *to = change->destination ? change->destination : from;
	gboolean supported = strchr("ADMR", change->kind) &&
		read_blob(directory, fields[2], fields[0], &base) &&
		read_blob(directory, fields[3], fields[1], &theirs) &&
		insight_transfer_read(root, from->relative, &from->before, NULL) &&
		(to == from || insight_transfer_read(root, to->relative, &to->before, NULL));
	if (!supported || (to != from && to->before.text))
		change->unavailable = TRUE;
	else if (!theirs.text)
		change->conflict = from->before.text && (g_strcmp0(from->before.text, base.text) ||
			((from->before.mode ^ base.mode) & 0111));
	else
	{
		guint ours = from->before.mode;
		to->after.mode = ours ? ours : theirs.mode;
		if (((theirs.mode ^ base.mode) & 0111) && base.mode)
			to->after.mode = (to->after.mode & ~0111u) | (theirs.mode & 0111);
		if (!from->before.text)
		{
			to->after.text = g_strdup(theirs.text);
			change->conflict = base.text != NULL;
		}
		else if (!base.text)
		{
			to->after.text = insight_transfer_merge_text(directory, from->before.text, "", theirs.text, &change->conflict);
			change->unavailable = !to->after.text;
		}
		else
		{
			to->after.text = insight_transfer_merge_text(directory, from->before.text, base.text, theirs.text, &change->conflict);
			change->unavailable = !to->after.text;
		}
	}
	change->enabled = !change->conflict && !change->unavailable &&
		(to != from || g_strcmp0(from->before.text, to->after.text) || from->before.mode != to->after.mode);
	insight_transfer_version_clear(&base);
	insight_transfer_version_clear(&theirs);
}

/* EN: Consume one NUL-terminated token at cursor before end, advancing cursor, or return NULL.
 * RU: Читает поле с нулевым окончанием из cursor до end, сдвигает cursor либо возвращает NULL. */
static const gchar *next_token(const gchar **cursor, const gchar *end)
{
	const gchar *start = *cursor;
	const gchar *zero = start < end ? memchr(start, 0, end - start) : NULL;
	if (!zero)
		return NULL;
	*cursor = zero + 1;
	return start;
}

/* EN: Review all changes from base to tip in directory against root. Return owned plan or NULL.
 * RU: Сравнивает все изменения base и tip из directory с root. Возвращает план либо NULL. */
GPtrArray *insight_transfer_plan(const gchar *directory, const gchar *root, const gchar *base, const gchar *tip)
{
	const gchar *args[] = {"diff-tree", "-r", "--raw", "--no-abbrev", "-z", "-M", "-l128",
		base, tip, "--", "files", NULL};
	GSubprocess *child = insight_private_git_spawn(directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	GBytes *output = NULL;
	GPtrArray *plan = NULL;
	if (child && g_subprocess_communicate(child, NULL, NULL, &output, NULL, NULL) &&
		g_subprocess_get_successful(child))
	{
		gsize size;
		const gchar *cursor = g_bytes_get_data(output, &size);
		const gchar *end = size ? cursor + size : cursor;
		plan = g_ptr_array_new_with_free_func(insight_transfer_change_free);
		while (size && cursor < end)
		{
			const gchar *header = next_token(&cursor, end);
			const gchar *path = next_token(&cursor, end);
			gchar **fields = header && *header == ':' ? g_strsplit(header + 1, " ", 5) : NULL;
			gchar kind = fields && g_strv_length(fields) == 5 ? fields[4][0] : 0;
			const gchar *destination = kind == 'R' ? next_token(&cursor, end) : NULL;
			if (!kind || !path || !g_str_has_prefix(path, "files/") ||
				(kind == 'R' && (!destination || !g_str_has_prefix(destination, "files/"))) ||
				plan->len == TRANSFER_LIMIT)
			{
				g_strfreev(fields);
				g_clear_pointer(&plan, g_ptr_array_unref);
				break;
			}
			TransferChange *change = g_new0(TransferChange, 1);
			change->kind = kind;
			change->primary = new_file(path);
			change->destination = destination ? new_file(destination) : NULL;
			if (g_utf8_validate(path, -1, NULL) && (!destination || g_utf8_validate(destination, -1, NULL)))
				plan_change(change, directory, root, fields);
			else
				change->unavailable = TRUE;
			g_ptr_array_add(plan, change);
			g_strfreev(fields);
		}
	}
	g_clear_pointer(&output, g_bytes_unref);
	g_clear_object(&child);
	return plan;
}
