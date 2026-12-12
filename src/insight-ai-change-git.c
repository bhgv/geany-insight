/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Stores AI snapshots as Git objects in a private bare repository in the editor profile.
 * RU: Хранит снимки правок ИИ в закрытом bare-репозитории внутри профиля редактора. */
#include "insight-ai-change-git.h"
#include <gio/gio.h>
#include <string.h>

static const gchar history_ref[] = "refs/heads/ai-changes";

/* EN: Spawn args with flags for directory's private Git or its linked worktree. Isolate Git settings.
 * RU: Запускает args с flags для закрытого Git directory или его рабочей копии worktree. Изолирует настройки Git. */
static GSubprocess *private_git_spawn(const gchar *directory, const gchar *worktree,
	const gchar *const *args, GSubprocessFlags flags)
{
	gchar *exe = g_find_program_in_path("git");
	if (!exe)
		return NULL;
	gchar *repo = g_build_filename(directory, "history.git", NULL);
	gchar *name = worktree ? g_path_get_basename(worktree) : NULL;
	gchar *admin = name ? g_build_filename(repo, "worktrees", name, NULL) : g_strdup(repo);
	gchar *no_config = g_build_filename(repo, "no-global-config", NULL);
	gchar *no_hooks = g_build_filename(repo, "no-hooks", NULL);
	gchar *hooks = g_strconcat("core.hooksPath=", no_hooks, NULL);
	GPtrArray *argv = g_ptr_array_new();
	const gchar *prefix[] = {exe, "--git-dir", admin, "-c", hooks, "-c", "core.fsmonitor=false", "-c", "core.quotePath=false"};
	for (guint n = 0; n < G_N_ELEMENTS(prefix); n++)
		g_ptr_array_add(argv, (gpointer)prefix[n]);
	if (worktree)
	{
		g_ptr_array_add(argv, "--work-tree");
		g_ptr_array_add(argv, (gpointer)worktree);
	}
	for (guint n = 0; args[n]; n++)
		g_ptr_array_add(argv, (gpointer)args[n]);
	g_ptr_array_add(argv, NULL);
	GSubprocessLauncher *launcher = g_subprocess_launcher_new(flags);
	gchar **environment = g_listenv();
	for (guint n = 0; environment[n]; n++)
		if (g_str_has_prefix(environment[n], "GIT_"))
			g_subprocess_launcher_unsetenv(launcher, environment[n]);
	g_strfreev(environment);
	g_subprocess_launcher_set_cwd(launcher, worktree ? worktree : directory);
	g_subprocess_launcher_setenv(launcher, "GIT_CONFIG_NOSYSTEM", "1", TRUE);
	g_subprocess_launcher_setenv(launcher, "GIT_CONFIG_GLOBAL", no_config, TRUE);
	g_subprocess_launcher_setenv(launcher, "GIT_TERMINAL_PROMPT", "0", TRUE);
	g_subprocess_launcher_setenv(launcher, "GIT_NO_LAZY_FETCH", "1", TRUE);
	g_subprocess_launcher_setenv(launcher, "GIT_NO_REPLACE_OBJECTS", "1", TRUE);
	GSubprocess *process = g_subprocess_launcher_spawnv(launcher, (const gchar *const *)argv->pdata, NULL);
	g_object_unref(launcher);
	g_ptr_array_unref(argv);
	g_free(hooks);
	g_free(no_hooks);
	g_free(no_config);
	g_free(admin);
	g_free(name);
	g_free(repo);
	g_free(exe);
	return process;
}

/* EN: Spawn args in directory's bare Git with flags.
 * RU: Запускает args с flags в bare-репозитории directory. */
GSubprocess *insight_private_git_spawn(const gchar *directory, const gchar *const *args, GSubprocessFlags flags)
{
	return private_git_spawn(directory, NULL, args, flags);
}

/* EN: Spawn args with flags in the isolated worktree of directory's private repository.
 * RU: Запускает args с flags в отдельной рабочей копии worktree репозитория directory. */
GSubprocess *insight_private_git_worktree(const gchar *directory, const gchar *worktree,
	const gchar *const *args, GSubprocessFlags flags)
{
	return private_git_spawn(directory, worktree, args, flags);
}

/* EN: Run args with input against directory/history.git and return owned UTF-8 output on success.
 * RU: Выполняет args с input в directory/history.git и возвращает вывод UTF-8 при успехе. */
gchar *insight_private_git_run(const gchar *directory, const gchar *const *args, const gchar *input)
{
	GSubprocess *process = insight_private_git_spawn(directory, args, G_SUBPROCESS_FLAGS_STDIN_PIPE |
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	gchar *output = NULL;
	if (process && (!g_subprocess_communicate_utf8(process, input ? input : "", NULL, &output, NULL, NULL) ||
		!g_subprocess_get_successful(process)))
		g_clear_pointer(&output, g_free);
	g_clear_object(&process);
	return output;
}

/* EN: Create directory's bare Git database if needed. Serializes first use across editor jobs.
 * RU: Создаёт bare-базу Git в directory при необходимости. Синхронизирует первое открытие из разных задач. */
gboolean insight_private_git_ensure(const gchar *directory)
{
	static GMutex initialization;
	g_mutex_lock(&initialization);
	const gchar *init[] = {"init", "--bare", "--template=", "--quiet", NULL};
	gchar *head = g_build_filename(directory, "history.git", "HEAD", NULL);
	gboolean ready = g_file_test(head, G_FILE_TEST_IS_REGULAR);
	if (!ready)
	{
		gchar *output = insight_private_git_run(directory, init, NULL);
		ready = output != NULL;
		g_free(output);
		if (ready)
		{
			const gchar *head_ref[] = {"symbolic-ref", "HEAD", "refs/heads/project-state", NULL};
			output = insight_private_git_run(directory, head_ref, NULL);
			g_free(output);
		}
	}
	g_free(head);
	g_mutex_unlock(&initialization);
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
