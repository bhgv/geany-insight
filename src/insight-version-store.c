/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Store local project revisions with the statically linked object engine.
 * RU: Хранит локальные версии проекта через статически подключённый движок объектов. */
#include "insight-version-store.h"
#include <glib/gstdio.h>
#include <string.h>

/* EN: Resolve a profile's storage directory, retaining old worktree links when opening legacy data.
 * RU: Разрешает путь хранилища профиля, сохраняя ссылки рабочих копий старых проектов. */
gchar *insight_version_path(const gchar *directory)
{
	gchar *current = g_build_filename(directory, "versions", NULL);
	gchar *legacy = g_build_filename(directory, "history.git", NULL);
	if (!g_file_test(current, G_FILE_TEST_EXISTS) && g_file_test(legacy, G_FILE_TEST_IS_DIR))
	{
		g_free(current);
		return legacy;
	}
	g_free(legacy);
	return current;
}

/* EN: Upgrade legacy storage names when no linked checkout still refers to the previous directory.
 * RU: Переименовывает старое хранилище, если на прежнюю папку не ссылаются рабочие копии. */
static void migrate_idle_store(const gchar *directory)
{
	gchar *legacy = g_build_filename(directory, "history.git", NULL);
	gchar *current = g_build_filename(directory, "versions", NULL);
	gchar *links = g_build_filename(legacy, "worktrees", NULL);
	gchar *head = g_build_filename(legacy, "HEAD", NULL);
	if (!g_file_test(current, G_FILE_TEST_EXISTS) && g_file_test(head, G_FILE_TEST_IS_REGULAR) &&
		!g_file_test(legacy, G_FILE_TEST_IS_SYMLINK))
	{
		GDir *entries = g_dir_open(links, 0, NULL);
		gboolean linked = entries ? g_dir_read_name(entries) != NULL : g_file_test(links, G_FILE_TEST_EXISTS);
		if (entries)
			g_dir_close(entries);
		if (!linked)
			g_rename(legacy, current);
	}
	g_free(head);
	g_free(links);
	g_free(current);
	g_free(legacy);
}

/* EN: Open only the selected directory or linked worktree. Initialize an empty store when create is true.
 * RU: Открывает только указанное хранилище или связанную рабочую копию. При create создаёт новое хранилище. */
git_repository *insight_version_open(const gchar *directory, const gchar *worktree, gboolean create)
{
	static gsize initialized;
	static GMutex initialization;
	if (g_once_init_enter(&initialized))
	{
		gboolean ready = git_libgit2_init() > 0;
		const git_config_level_t levels[] = {GIT_CONFIG_LEVEL_SYSTEM, GIT_CONFIG_LEVEL_GLOBAL,
			GIT_CONFIG_LEVEL_XDG, GIT_CONFIG_LEVEL_PROGRAMDATA};
		for (guint n = 0; ready && n < G_N_ELEMENTS(levels); n++)
			ready = git_libgit2_opts(GIT_OPT_SET_SEARCH_PATH, levels[n], "") == 0;
		g_once_init_leave(&initialized, ready ? 1 : 2);
	}
	if (initialized != 1)
		return NULL;
	g_mutex_lock(&initialization);
	if (create && !worktree)
		migrate_idle_store(directory);
	gchar *path = worktree ? g_strdup(worktree) : insight_version_path(directory);
	git_repository *repo = NULL;
	int status = git_repository_open_ext(&repo, path, GIT_REPOSITORY_OPEN_NO_SEARCH, NULL);
	if (status == GIT_ENOTFOUND && create && !worktree)
	{
		git_repository_init_options options = GIT_REPOSITORY_INIT_OPTIONS_INIT;
		options.flags = GIT_REPOSITORY_INIT_BARE | GIT_REPOSITORY_INIT_MKPATH | GIT_REPOSITORY_INIT_NO_REINIT;
		options.initial_head = "project-state";
		git_repository_init_ext(&repo, path, &options);
	}
	g_free(path);
	g_mutex_unlock(&initialization);
	return repo;
}

/* EN: Resolve expression against repo and return an owned object through obj on success.
 * RU: Разрешает expression в repo и при успехе возвращает объект через obj. */
gboolean insight_version_object(git_repository *repo, const gchar *expression, git_object **obj)
{
	return repo && expression && git_revparse_single(obj, repo, expression) == 0;
}

/* EN: Format id as a full newline-terminated object name.
 * RU: Форматирует полный идентификатор id с переводом строки. */
gchar *insight_version_id(const git_oid *id)
{
	gchar buffer[GIT_OID_HEXSZ + 1];
	git_oid_tostr(buffer, sizeof buffer, id);
	return g_strconcat(buffer, "\n", NULL);
}

/* EN: Start a revision of ref, inheriting parent unless empty. Freeze the expected branch tip for publication.
 * RU: Начинает версию ref, наследуя parent при !empty. Запоминает ожидаемую вершину для публикации. */
InsightVersionSnapshot insight_version_begin(const gchar *directory, const gchar *ref,
	const gchar *message, gint64 time, gboolean empty, const gchar *parent)
{
	InsightVersionSnapshot state = {0};
	state.repo = insight_version_open(directory, NULL, TRUE);
	state.ref = g_strdup(ref);
	state.message = g_strdup(message);
	state.time = time;
	if (!state.repo || git_index_new(&state.index) < 0)
		return state;
	git_oid id;
	int status = parent ? git_oid_fromstr(&id, parent) : git_reference_name_to_id(&id, state.repo, ref);
	if (status == GIT_ENOTFOUND && !parent)
	{
		state.ok = TRUE;
		return state;
	}
	if (status < 0 || git_commit_lookup(&state.parent, state.repo, &id) < 0)
		return state;
	git_tree *tree = NULL;
	state.ok = empty || (git_commit_tree(&tree, state.parent) == 0 && git_index_read_tree(state.index, tree) == 0);
	git_tree_free(tree);
	return state;
}

/* EN: Put the blob id and file mode into state at path, without touching the actual project files.
 * RU: Записывает id и режим в state по path, не трогая файлы самого проекта. */
static void set_entry(InsightVersionSnapshot *state, const gchar *path, const git_oid *id, gboolean executable)
{
	git_index_entry entry = {0};
	entry.id = *id;
	entry.path = path;
	entry.mode = executable ? GIT_FILEMODE_BLOB_EXECUTABLE : GIT_FILEMODE_BLOB;
	state->ok = git_index_add(state->index, &entry) == 0;
}

/* EN: Set path to data or remove the index entry if data is NULL.
 * RU: Записывает data в path либо удаляет запись индекса при NULL. */
void insight_version_set(InsightVersionSnapshot *state, const gchar *path, GBytes *data, gboolean executable)
{
	if (!state->ok)
		return;
	if (!data)
	{
		int status = git_index_remove_bypath(state->index, path);
		state->ok = status == 0 || status == GIT_ENOTFOUND;
		return;
	}
	gsize length;
	const void *bytes = g_bytes_get_data(data, &length);
	git_oid id;
	state->ok = git_blob_create_from_buffer(&id, state->repo, bytes, length) == 0;
	if (state->ok)
		set_entry(state, path, &id, executable);
}

/* EN: Stream length bytes from input into the object database, then attach path with its exact mode.
 * RU: Записывает length байтов из input в хранилище и привязывает объект к path с нужным режимом. */
void insight_version_stream(InsightVersionSnapshot *state, const gchar *path, GInputStream *input,
	goffset length, gboolean executable)
{
	if (!state->ok)
		return;
	git_odb *odb = NULL;
	git_odb_stream *stream = NULL;
	state->ok = git_repository_odb(&odb, state->repo) == 0 &&
		git_odb_open_wstream(&stream, odb, length, GIT_OBJECT_BLOB) == 0;
	gchar buffer[65536];
	while (state->ok && length)
	{
		gssize count = g_input_stream_read(input, buffer, MIN(length, (goffset)sizeof buffer), NULL, NULL);
		state->ok = count > 0 && git_odb_stream_write(stream, buffer, count) == 0;
		if (count > 0)
			length -= count;
	}
	git_oid id;
	if (state->ok && (state->ok = git_odb_stream_finalize_write(&id, stream) == 0))
		set_entry(state, path, &id, executable);
	git_odb_stream_free(stream);
	git_odb_free(odb);
}

/* EN: Write state as one revision and update its branch only if the expected tip still matches.
 * RU: Записывает state одной версией и обновляет ветку только при совпадении ожидаемой вершины. */
gboolean insight_version_finish(InsightVersionSnapshot *state)
{
	git_oid tree_id, id;
	git_tree *tree = NULL;
	git_signature *signature = NULL;
	git_reference *reference = NULL;
	const git_commit *parents[] = {state->parent};
	gboolean ok = state->ok && git_index_write_tree_to(&tree_id, state->index, state->repo) == 0 &&
		git_tree_lookup(&tree, state->repo, &tree_id) == 0 &&
		git_signature_new(&signature, "Geany Insight", "project-history@localhost", state->time, 0) == 0 &&
		git_commit_create(&id, state->repo, NULL, signature, signature, NULL, state->message, tree,
			state->parent ? 1 : 0, parents) == 0;
	if (ok)
		ok = git_reference_create_matching(&reference, state->repo, state->ref, &id, state->parent != NULL,
			state->parent ? git_commit_id(state->parent) : NULL, state->message) == 0;
	git_reference_free(reference);
	git_signature_free(signature);
	git_tree_free(tree);
	git_index_free(state->index);
	git_commit_free(state->parent);
	git_repository_free(state->repo);
	g_free(state->ref);
	g_free(state->message);
	return ok;
}

/* EN: Read explicitly tracked membership from an external project when opening it. No provider is launched.
 * RU: Читает состав явно привязанного проекта при открытии без запуска внешнего процесса. */
GPtrArray *insight_version_external_paths(const gchar *root, GCancellable *cancel, GError **error)
{
	git_repository *repo = insight_version_open(root, root, FALSE);
	git_index *index = NULL;
	GPtrArray *files = NULL;
	if (repo && git_repository_index(&index, repo) == 0)
	{
		files = g_ptr_array_new_with_free_func(g_free);
		const char *previous = NULL;
		for (size_t n = 0; n < git_index_entrycount(index); n++)
		{
			if (g_cancellable_set_error_if_cancelled(cancel, error))
			{
				g_clear_pointer(&files, g_ptr_array_unref);
				break;
			}
			const char *path = git_index_get_byindex(index, n)->path;
			if (g_strcmp0(previous, path))
				g_ptr_array_add(files, g_strdup(path));
			previous = path;
		}
	}
	else
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not read the project's tracked files.");
	git_index_free(index);
	git_repository_free(repo);
	return files;
}
