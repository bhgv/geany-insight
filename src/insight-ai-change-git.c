/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Stores AI snapshots as Git objects in a private bare repository in the editor profile.
 * RU: Хранит снимки правок ИИ в закрытом bare-репозитории внутри профиля редактора. */
#include "insight-ai-change-git.h"
#include "insight-version-store.h"
#include <gio/gio.h>
#include <string.h>

static const gchar history_ref[] = "refs/heads/ai-changes";

typedef struct
{
	gchar *directory, *worktree;
	gchar **args;
	GBytes *output;
	GInputStream *stream;
	gchar *error;
	gint status;
	gboolean ran;
} VersionOperation;

/* EN: Release the operation and its buffered result.
 * RU: Освобождает операцию и её результат. */
static void free_operation(gpointer data)
{
	VersionOperation *operation = data;
	g_free(operation->directory);
	g_free(operation->worktree);
	g_strfreev(operation->args);
	g_clear_pointer(&operation->output, g_bytes_unref);
	g_clear_object(&operation->stream);
	g_free(operation->error);
	g_free(operation);
}

/* EN: Create a lazy in-process operation. flags are retained for call-site compatibility.
 * RU: Создаёт отложенную операцию внутри процесса. flags сохранены для совместимости вызовов. */
static InsightVersionOperation *version_operation(const gchar *directory, const gchar *worktree,
	const gchar *const *args, G_GNUC_UNUSED GSubprocessFlags flags)
{
	if (!directory)
		return NULL;
	InsightVersionOperation *handle = g_object_new(G_TYPE_OBJECT, NULL);
	VersionOperation *operation = g_new0(VersionOperation, 1);
	operation->directory = g_strdup(directory);
	operation->worktree = g_strdup(worktree);
	operation->args = g_strdupv((gchar **)args);
	g_object_set_data_full(handle, "version-operation", operation, free_operation);
	return handle;
}

/* EN: Create a read or branch operation in the project version database.
 * RU: Создаёт операцию чтения или ветки в базе версий проекта. */
InsightVersionOperation *insight_private_git_spawn(const gchar *directory, const gchar *const *args, GSubprocessFlags flags)
{
	return version_operation(directory, NULL, args, flags);
}

/* EN: Create an operation scoped to this linked checkout.
 * RU: Создаёт операцию, ограниченную связанной рабочей копией. */
InsightVersionOperation *insight_private_git_worktree(const gchar *directory, const gchar *worktree,
	const gchar *const *args, GSubprocessFlags flags)
{
	return version_operation(directory, worktree, args, flags);
}

/* EN: Execute once, preserving binary output and native status for the existing consumers.
 * RU: Выполняет операцию один раз, сохраняя двоичные данные и код результата для вызывающего кода. */
static VersionOperation *execute(InsightVersionOperation *handle, const gchar *input)
{
	VersionOperation *operation = g_object_get_data(handle, "version-operation");
	if (!operation->ran)
	{
		GString *out = g_string_new(NULL);
		operation->status = insight_version_execute(operation->directory, operation->worktree,
			(const gchar *const *)operation->args, input, out);
		const git_error *error = git_error_last();
		operation->error = g_strdup(operation->status < 0 ?
			(error && error->message ? error->message : "Local version operation failed.") : "");
		gsize size = out->len;
		operation->output = g_bytes_new_take(g_string_free(out, FALSE), size);
		operation->ran = TRUE;
	}
	return operation;
}

/* EN: Read the binary result of handle. Input is a size-delimited immutable buffer.
 * RU: Читает двоичный результат handle. input представляет неизменяемый буфер заданной длины. */
gboolean insight_version_communicate(InsightVersionOperation *handle, GBytes *input, GCancellable *cancel,
	GBytes **output, G_GNUC_UNUSED GBytes **diagnostic, GError **error)
{
	if (g_cancellable_set_error_if_cancelled(cancel, error))
		return FALSE;
	gsize size = 0;
	const gchar *data = input ? g_bytes_get_data(input, &size) : NULL;
	gchar *text = data ? g_strndup(data, size) : NULL;
	VersionOperation *operation = execute(handle, text);
	g_free(text);
	if (output)
		*output = g_bytes_ref(operation->output);
	return TRUE;
}

/* EN: Read the textual result and diagnostic of handle, allowing an optional input message.
 * RU: Возвращает текстовый результат handle и диагностику, при необходимости передавая input. */
gboolean insight_version_communicate_utf8(InsightVersionOperation *handle, const gchar *input, GCancellable *cancel,
	gchar **output, gchar **diagnostic, GError **error)
{
	if (g_cancellable_set_error_if_cancelled(cancel, error))
		return FALSE;
	VersionOperation *operation = execute(handle, input);
	if (output)
	{
		gsize size;
		const gchar *bytes = g_bytes_get_data(operation->output, &size);
		*output = size ? g_strndup(bytes, size) : g_strdup("");
	}
	if (diagnostic)
		*diagnostic = g_strdup(operation->error);
	return TRUE;
}

/* EN: Provide a read stream over handle's already computed output.
 * RU: Возвращает поток чтения результата handle. */
GInputStream *insight_version_stdout(InsightVersionOperation *handle)
{
	VersionOperation *operation = execute(handle, NULL);
	if (!operation->stream)
		operation->stream = g_memory_input_stream_new_from_bytes(operation->output);
	return operation->stream;
}

/* EN: Return the operation's status, mapping native failures outside the conflict count range.
 * RU: Возвращает код операции, отделяя ошибки от числа конфликтов. */
gint insight_version_status(InsightVersionOperation *handle)
{
	gint code = execute(handle, NULL)->status;
	return code < 0 ? 128 : code;
}

/* EN: Run a local version operation synchronously and return its textual result on success.
 * RU: Выполняет локальную операцию версий и возвращает текст при успехе. */
gchar *insight_private_git_run(const gchar *directory, const gchar *const *args, const gchar *input)
{
	InsightVersionOperation *op = insight_private_git_spawn(directory, args, 0);
	gchar *out = NULL;
	if (op && (!insight_version_communicate_utf8(op, input, NULL, &out, NULL, NULL) || insight_version_status(op)))
		g_clear_pointer(&out, g_free);
	g_clear_object(&op);
	return out;
}

/* EN: Create directory's bare Git database if needed. Serializes first use across editor jobs.
 * RU: Создаёт bare-базу Git в directory при необходимости. Синхронизирует первое открытие из разных задач. */
gboolean insight_private_git_ensure(const gchar *directory)
{
	git_repository *repo = insight_version_open(directory, NULL, TRUE);
	gboolean ready = repo != NULL;
	git_repository_free(repo);
	return ready;
}

/* EN: Recognize a full hexadecimal Git object id in text.
 * RU: Проверяет полный шестнадцатеричный идентификатор объекта Git в text. */
gboolean insight_private_git_object_id(const gchar *text)
{
	return text && (strlen(text) == 40 || strlen(text) == 64) &&
		strspn(text, "0123456789abcdef") == strlen(text);
}

/* EN: Append a length-prefixed UTF-8 value to a fast-import stream.
 * RU: Добавляет к потоку fast-import значение value UTF-8 с указанием длины. */
static void import_data(GString *stream, const gchar *value)
{
	gsize size = strlen(value);
	g_string_append_printf(stream, "data %" G_GSIZE_FORMAT "\n", size);
	g_string_append_len(stream, value, size);
	g_string_append_c(stream, '\n');
}

/* EN: Append before/after blobs for batch, replacing old tree entries. Store smaller metadata at record.
 * Return FALSE if a source snapshot is missing.
 * RU: Добавляет снимки before/after из batch с заменой записей дерева и компактное описание в record.
 * Возвращает FALSE при отсутствии снимка. */
static gboolean import_files(GString *stream, GKeyFile *batch)
{
	gint files = g_key_file_get_integer(batch, "change", "files", NULL);
	if (files < 1 || files > 16)
		return FALSE;
	GKeyFile *metadata = g_key_file_new();
	g_key_file_set_integer(metadata, "change", "files", files);
	g_key_file_set_integer(metadata, "change", "version", 1);
	g_key_file_set_int64(metadata, "change", "time", g_key_file_get_int64(batch, "change", "time", NULL));
	gchar *request = g_key_file_get_string(batch, "change", "request", NULL);
	g_key_file_set_string(metadata, "change", "request", request ? request : "");
	g_free(request);
	gboolean ok = TRUE;
	g_string_append(stream, "deleteall\n");
	for (gint n = 0; ok && n < files; n++)
	{
		gchar *group = g_strdup_printf("file-%d", n);
		gchar *path = g_key_file_get_string(batch, group, "path", NULL);
		gchar *before = g_key_file_get_string(batch, group, "before", NULL);
		gchar *after = g_key_file_get_string(batch, group, "after", NULL);
		ok = path && before && after;
		if (ok)
		{
			g_key_file_set_string(metadata, group, "path", path);
			if (g_key_file_get_boolean(batch, group, "created", NULL))
				g_key_file_set_boolean(metadata, group, "created", TRUE);
			g_string_append_printf(stream, "M 100644 inline before/%d\n", n);
			import_data(stream, before);
			g_string_append_printf(stream, "M 100644 inline after/%d\n", n);
			import_data(stream, after);
		}
		g_free(path);
		g_free(before);
		g_free(after);
		g_free(group);
	}
	if (ok)
	{
		gchar *record = g_key_file_to_data(metadata, NULL, NULL);
		g_string_append(stream, "M 100644 inline record\n");
		import_data(stream, record);
		g_free(record);
	}
	g_key_file_unref(metadata);
	return ok;
}

/* EN: Commit batch in directory's private history. Return FALSE to keep a local file record instead.
 * RU: Создаёт коммит batch в закрытой истории directory. При FALSE правку сохраняет локальная запись. */
gboolean insight_ai_change_git_store(const gchar *directory, GKeyFile *batch)
{
	if (!insight_private_git_ensure(directory))
		return FALSE;
	const gchar *find[] = {"rev-parse", "--verify", history_ref, NULL};
	gchar *parent = insight_private_git_run(directory, find, NULL);
	if (parent)
		g_strstrip(parent);
	GString *stream = g_string_new("feature done\n");
	g_string_append_printf(stream, "commit %s\ncommitter Geany Insight <ai-history@localhost> %" G_GINT64_FORMAT " +0000\n",
		history_ref, g_key_file_get_int64(batch, "change", "time", NULL));
	gchar *request = g_key_file_get_string(batch, "change", "request", NULL);
	gchar *message = g_strconcat("Apply AI change\n\n", request ? request : "", NULL);
	import_data(stream, message);
	g_free(message);
	g_free(request);
	if (insight_private_git_object_id(parent))
		g_string_append_printf(stream, "from %s\n", parent);
	g_free(parent);
	const gchar *save[] = {"fast-import", "--quiet", NULL};
	gchar *written = import_files(stream, batch) ?
		insight_private_git_run(directory, save, g_string_append(stream, "\ndone\n")->str) : NULL;
	gboolean ok = written != NULL;
	g_free(written);
	g_string_free(stream, TRUE);
	return ok;
}

/* EN: Read timestamp and object ID for each applied change in directory, newest first.
 * RU: Читает время и идентификатор каждой правки из directory, начиная с последних. */
gchar *insight_ai_change_git_log(const gchar *directory)
{
	const gchar *args[] = {"log", "--format=%ct%x09%H", history_ref, NULL};
	return insight_private_git_run(directory, args, NULL);
}

/* EN: Return entry's snapshot or metadata from commit in directory, or NULL if unavailable.
 * RU: Возвращает снимок entry или сведения из commit в directory либо NULL при недоступности. */
gchar *insight_ai_change_git_show(const gchar *directory, const gchar *commit, const gchar *entry)
{
	if (!insight_private_git_object_id(commit))
		return NULL;
	gchar *object = g_strdup_printf("%s:%s", commit, entry);
	const gchar *args[] = {"show", object, NULL};
	gchar *value = insight_private_git_run(directory, args, NULL);
	g_free(object);
	return value;
}
