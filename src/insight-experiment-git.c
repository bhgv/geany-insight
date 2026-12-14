/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Isolate experiment branches from the project's original checkout and bound on-disk records.
 * RU: Изолирует ветки экспериментов от рабочих исходников проекта и ограничивает размер записей. */
#include "insight-experiment-git.h"
#include "insight-ai-change-git.h"
#include "../insight/desktop/ai_source_plan.h"
#include <string.h>

static const gchar project_state[] = "refs/heads/project-state";

/* EN: Validate a generated experiment or run id before using it as a path or reference component.
 * RU: Проверяет сгенерированный id перед использованием в пути или имени ветки. */
gboolean insight_experiment_id_valid(const gchar *id)
{
	return id && g_uuid_string_is_valid(id);
}

/* EN: Return the allocated worktree path for id in directory, using the build area when run is TRUE.
 * RU: Возвращает путь рабочей копии id из directory, используя каталог сборок при run. */
gchar *insight_experiment_worktree(const gchar *directory, const gchar *id, gboolean run)
{
	return insight_experiment_id_valid(id) ? g_build_filename(directory, run ? "run-trees" : "experiments", id, NULL) : NULL;
}

/* EN: Read UTF-8 output of args in tree using directory's private Git.
 * RU: Читает вывод UTF-8 args в tree через закрытый Git из directory. */
gchar *insight_experiment_worktree_run(const gchar *directory, const gchar *tree, const gchar *const *args)
{
	InsightVersionOperation *child = insight_private_git_worktree(directory, tree, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	gchar *text = NULL;
	if (child && (!insight_version_communicate_utf8(child, NULL, NULL, &text, NULL, NULL) ||
		insight_version_status(child) != 0))
		g_clear_pointer(&text, g_free);
	g_clear_object(&child);
	return text;
}

/* EN: Return the full tip of id in directory, or project-state when id is NULL.
 * RU: Возвращает полный ID вершины id из directory, а при NULL — вершину project-state. */
gchar *insight_experiment_tip(const gchar *directory, const gchar *id)
{
	if (id && !insight_experiment_id_valid(id))
		return NULL;
	gchar *ref = id ? g_strconcat("refs/heads/experiments/", id, NULL) : g_strdup(project_state);
	const gchar *args[] = {"rev-parse", "--verify", ref, NULL};
	gchar *tip = insight_private_git_run(directory, args, NULL);
	g_free(ref);
	return tip ? g_strstrip(tip) : NULL;
}

/* EN: Read one private key file for id in category within directory, with a 2 MiB limit.
 * RU: Читает запись id из категории category в directory с ограничением 2 МиБ. */
GKeyFile *insight_experiment_load(const gchar *directory, const gchar *category, const gchar *id)
{
	if (!insight_experiment_id_valid(id))
		return NULL;
	gchar *name = g_strconcat(id, ".ini", NULL);
	gchar *path = g_build_filename(directory, category, name, NULL);
	GFile *file = g_file_new_for_path(path);
	GFileInputStream *stream = g_file_query_file_type(file, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) ==
		G_FILE_TYPE_REGULAR ? g_file_read(file, NULL, NULL) : NULL;
	GKeyFile *record = NULL;
	if (stream)
	{
		gsize size = 0;
		gchar *data = g_malloc(2 * 1024 * 1024 + 1);
		if (g_input_stream_read_all(G_INPUT_STREAM(stream), data, 2 * 1024 * 1024 + 1, &size, NULL, NULL) &&
			size <= 2 * 1024 * 1024)
		{
			record = g_key_file_new();
			if (!g_key_file_load_from_data(record, data, size, G_KEY_FILE_NONE, NULL))
				g_clear_pointer(&record, g_key_file_unref);
		}
		g_free(data);
	}
	g_clear_object(&stream);
	g_object_unref(file);
	g_free(path);
	g_free(name);
	return record;
}

/* EN: Atomically store record for id in directory/category. Return FALSE on failure or oversized data.
 * RU: Атомарно сохраняет record для id в directory/category. Возвращает FALSE при сбое или превышении лимита. */
gboolean insight_experiment_store(const gchar *directory, const gchar *category, const gchar *id, GKeyFile *record)
{
	if (!insight_experiment_id_valid(id))
		return FALSE;
	gchar *folder = g_build_filename(directory, category, NULL);
	gchar *name = g_strconcat(id, ".ini", NULL);
	gchar *path = g_build_filename(folder, name, NULL);
	gsize length;
	gchar *data = g_key_file_to_data(record, &length, NULL);
	GFile *file = g_file_new_for_path(path);
	gboolean ok = length <= 2 * 1024 * 1024 && g_mkdir_with_parents(folder, 0700) == 0 &&
		g_file_replace_contents(file, data, length, NULL, FALSE, G_FILE_CREATE_PRIVATE, NULL, NULL, NULL);
	g_object_unref(file);
	g_free(data);
	g_free(path);
	g_free(name);
	g_free(folder);
	return ok;
}

/* EN: List owned record IDs for category in directory. Ignore unrelated files.
 * RU: Возвращает выделенные ID записей category в directory. Пропускает посторонние файлы. */
GPtrArray *insight_experiment_records(const gchar *directory, const gchar *category)
{
	GPtrArray *ids = g_ptr_array_new_with_free_func(g_free);
	gchar *path = g_build_filename(directory, category, NULL);
	GDir *folder = g_dir_open(path, 0, NULL);
	const gchar *name;
	while (folder && (name = g_dir_read_name(folder)))
	{
		if (strlen(name) == 40 && g_str_has_suffix(name, ".ini"))
		{
			gchar *id = g_strndup(name, 36);
			if (insight_experiment_id_valid(id))
				g_ptr_array_add(ids, id);
			else
				g_free(id);
		}
	}
	g_clear_pointer(&folder, g_dir_close);
	g_free(path);
	return ids;
}

/* EN: Create an experiment named name in directory at commit, or project-state when NULL. origin overrides its merge base.
 * Return its owned ID or NULL if Git or metadata creation failed.
 * RU: Создаёт эксперимент name в directory из commit либо из project-state при NULL. origin переопределяет основу слияния.
 * Возвращает ID либо NULL при сбое Git или записи сведений. */
gchar *insight_experiment_create_from(const gchar *directory, const gchar *name, const gchar *commit, const gchar *origin)
{
	if ((commit && !insight_private_git_object_id(commit)) || (origin && !insight_private_git_object_id(origin)))
		return NULL;
	gchar *tip = commit ? g_strdup(commit) : insight_experiment_tip(directory, NULL);
	if (!tip)
		return NULL;
	gchar *id = g_uuid_string_random();
	gchar *tree = insight_experiment_worktree(directory, id, FALSE);
	gchar *parent = g_path_get_dirname(tree);
	gchar *branch = g_strconcat("experiments/", id, NULL);
	GKeyFile *record = g_key_file_new();
	g_key_file_set_string(record, "experiment", "name", name);
	g_key_file_set_string(record, "experiment", "base", origin ? origin : tip);
	const gchar *args[] = {"worktree", "add", "--quiet", "-b", branch, tree, tip, NULL};
	gchar *output = g_mkdir_with_parents(parent, 0700) == 0 ? insight_private_git_run(directory, args, NULL) : NULL;
	if (!output || !insight_experiment_store(directory, "experiment-records", id, record))
	{
		if (output)
		{
			const gchar *remove[] = {"worktree", "remove", "--force", tree, NULL};
			gchar *removed = insight_private_git_run(directory, remove, NULL);
			if (removed)
			{
				gchar *ref = g_strconcat("refs/heads/", branch, NULL);
				const gchar *drop[] = {"update-ref", "-d", ref, tip, NULL};
				g_free(insight_private_git_run(directory, drop, NULL));
				g_free(ref);
				g_free(removed);
			}
		}
		g_clear_pointer(&id, g_free);
	}
	g_key_file_unref(record);
	g_free(output);
	g_free(branch);
	g_free(parent);
	g_free(tree);
	g_free(tip);
	return id;
}

/* EN: Create name from commit in directory, using that commit as its recorded base.
 * RU: Создаёт name из commit в directory с этим же коммитом как базой. */
gchar *insight_experiment_create_at(const gchar *directory, const gchar *name, const gchar *commit)
{
	return insight_experiment_create_from(directory, name, commit, NULL);
}

/* EN: Create name from directory's saved project snapshot and return the owned experiment ID.
 * RU: Создаёт name из сохранённого снимка проекта directory и возвращает ID эксперимента. */
gchar *insight_experiment_create(const gchar *directory, const gchar *name)
{
	return insight_experiment_create_at(directory, name, NULL);
}

/* EN: Materialize commit in directory's detached build worktree with id.
 * RU: Создаёт отдельную рабочую копию сборки id из коммита commit в directory. */
gboolean insight_experiment_checkout(const gchar *directory, const gchar *id, const gchar *commit)
{
	gchar *tree = insight_experiment_worktree(directory, id, TRUE);
	if (!tree)
		return FALSE;
	gchar *parent = g_path_get_dirname(tree);
	const gchar *args[] = {"worktree", "add", "--quiet", "--detach", tree, commit, NULL};
	gchar *output = g_mkdir_with_parents(parent, 0700) == 0 ? insight_private_git_run(directory, args, NULL) : NULL;
	gboolean ok = output != NULL;
	g_free(output);
	g_free(parent);
	g_free(tree);
	return ok;
}

/* EN: Remove the detached build worktree identified by id, including its generated build files.
 * RU: Удаляет отдельную рабочую копию сборки id вместе с созданными сборкой файлами. */
gboolean insight_experiment_remove_checkout(const gchar *directory, const gchar *id)
{
	gchar *tree = insight_experiment_worktree(directory, id, TRUE);
	if (!tree)
		return FALSE;
	const gchar *args[] = {"worktree", "remove", "--force", tree, NULL};
	gchar *output = insight_private_git_run(directory, args, NULL);
	gboolean ok = output != NULL;
	g_free(output);
	g_free(tree);
	return ok;
}

/* EN: Return whether the staged changes in tree contain only regular file modes or removals.
 * RU: Проверяет, что подготовленные изменения tree содержат обычные файлы или удаления. */
static gboolean staged_regular(const gchar *directory, const gchar *tree)
{
	const gchar *args[] = {"diff", "--cached", "--raw", "--no-renames", "--diff-filter=AMT", "--", "files", NULL};
	gchar *output = insight_experiment_worktree_run(directory, tree, args);
	gchar **rows = output ? g_strsplit(output, "\n", -1) : NULL;
	gboolean valid = rows != NULL;
	for (guint n = 0; valid && rows[n] && *rows[n]; n++)
		valid = strlen(rows[n]) > 15 && (g_str_has_prefix(rows[n] + 8, "100644 ") ||
			g_str_has_prefix(rows[n] + 8, "100755 "));
	g_strfreev(rows);
	g_free(output);
	return valid;
}

/* EN: Commit additions, edits and removals below files/ in the experiment worktree id.
 * RU: Коммитит добавления, правки и удаления под files/ рабочей копии эксперимента id. */
gboolean insight_experiment_commit(const gchar *directory, const gchar *id)
{
	gchar *tree = insight_experiment_worktree(directory, id, FALSE);
	if (!tree)
		return FALSE;
	const gchar *check[] = {"symbolic-ref", "--quiet", "HEAD", NULL};
	gchar *head = insight_experiment_worktree_run(directory, tree, check);
	gchar *expected = g_strconcat("refs/heads/experiments/", id, NULL);
	gboolean ok = head && !strcmp(g_strstrip(head), expected);
	const gchar *stage[] = {"add", "-A", "--", "files", NULL};
	gchar *output = ok ? insight_experiment_worktree_run(directory, tree, stage) : NULL;
	gboolean staged = output != NULL;
	g_free(output);
	const gchar *commit[] = {"-c", "user.name=Geany Insight", "-c", "user.email=experiments@localhost",
		"-c", "commit.gpgSign=false", "commit", "-m", "Save project experiment", NULL};
	const gchar *dirty[] = {"diff", "--cached", "--name-only", NULL};
	output = staged && staged_regular(directory, tree) ? insight_experiment_worktree_run(directory, tree, dirty) : NULL;
	gboolean changed = output && *output;
	ok = output != NULL;
	g_free(output);
	if (changed)
	{
		output = insight_experiment_worktree_run(directory, tree, commit);
		ok = output != NULL;
		g_free(output);
	}
	g_free(expected);
	g_free(head);
	g_free(tree);
	return ok;
}

/* EN: Add NUL-delimited Git paths from args in tree to paths, skipping duplicates and administrative names.
 * RU: Добавляет разделённые NUL пути args в tree в paths, пропуская повторы и служебные имена. */
static void read_paths(const gchar *directory, const gchar *tree, const gchar *const *args, GHashTable *paths)
{
	InsightVersionOperation *child = insight_private_git_worktree(directory, tree, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	GBytes *output = NULL;
	if (child && insight_version_communicate(child, NULL, NULL, &output, NULL, NULL) && insight_version_status(child) == 0)
	{
		gsize length;
		const gchar *bytes = g_bytes_get_data(output, &length);
		for (gsize n = 0; n < length && g_hash_table_size(paths) < 10000;)
		{
			const gchar *end = memchr(bytes + n, 0, length - n);
			if (!end)
				break;
			const gchar *name = bytes + n;
			if (g_utf8_validate(name, end - name, NULL) && g_str_has_prefix(name, "files/"))
				g_hash_table_add(paths, g_strdup(name + strlen("files/")));
			n = end - bytes + 1;
		}
	}
	g_clear_pointer(&output, g_bytes_unref);
	g_clear_object(&child);
}

/* EN: Return up to 10000 paths in directory for id versus peer, or project-state when peer is NULL.
 * changed_only excludes unchanged tracked paths.
 * RU: Возвращает до 10000 путей в directory для сравнения id с peer либо с project-state при NULL.
 * changed_only исключает неизменённые пути. */
GPtrArray *insight_experiment_paths(const gchar *directory, const gchar *id, const gchar *peer, gboolean changed_only)
{
	GHashTable *paths = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	gchar *tree = insight_experiment_worktree(directory, id, FALSE);
	gchar *ref = insight_experiment_id_valid(peer) ? g_strconcat("refs/heads/experiments/", peer, NULL) :
		g_strdup(project_state);
	const gchar *changed[] = {"diff", "--no-renames", "--name-only", "-z", ref, "--", "files", NULL};
	const gchar *all[] = {"ls-files", "-z", "--cached", "--others", "--exclude-standard", "--", "files", NULL};
	const gchar *added[] = {"ls-files", "-z", "--others", "--exclude-standard", "--", "files", NULL};
	if (tree)
	{
		read_paths(directory, tree, changed, paths);
		read_paths(directory, tree, changed_only ? added : all, paths);
	}
	g_free(ref);
	GPtrArray *result = g_ptr_array_new_with_free_func(g_free);
	GHashTableIter iter;
	gpointer path;
	g_hash_table_iter_init(&iter, paths);
	while (g_hash_table_iter_next(&iter, &path, NULL))
		g_ptr_array_add(result, g_strdup(path));
	g_hash_table_unref(paths);
	g_free(tree);
	return result;
}

/* EN: Resolve relative under root without traversing links. missing allows new paths but rejects unsafe components.
 * RU: Разрешает relative под root без прохода по ссылкам. missing разрешает новые пути с безопасными компонентами. */
gchar *insight_experiment_source_path(const gchar *root, const gchar *relative, gboolean missing)
{
	if (!root || !relative || strlen(relative) > 1024)
		return NULL;
	gchar **parts = g_strsplit(relative, "/", -1);
	GFile *current = g_file_new_for_path(root);
	if (g_file_query_file_type(current, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) != G_FILE_TYPE_DIRECTORY)
		g_clear_object(&current);
	for (guint n = 0; current && parts[n]; n++)
	{
		GFile *child = insight_ai_source_component_valid(parts[n]) ?
			g_file_get_child_for_display_name(current, parts[n], NULL) : NULL;
		g_object_unref(current);
		current = child;
		if (current)
		{
			GFileType type = g_file_query_file_type(current, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL);
			if (type != (parts[n + 1] ? G_FILE_TYPE_DIRECTORY : G_FILE_TYPE_REGULAR) &&
				!(missing && type == G_FILE_TYPE_UNKNOWN))
				g_clear_object(&current);
		}
	}
	gchar *path = current ? g_file_get_path(current) : NULL;
	g_clear_object(&current);
	g_strfreev(parts);
	if (path)
	{
		gchar *utf8 = g_filename_to_utf8(path, -1, NULL, NULL, NULL);
		g_free(path);
		path = utf8;
	}
	return path;
}
