/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Read private revisions and import older structured snapshot records in process.
 * RU: Читает локальные версии и импортирует прежние структурированные записи внутри процесса. */
#include "insight-version-store.h"
#include <string.h>

/* EN: Resolve spec as a tree using the repository's existing object format.
 * RU: Разрешает spec как дерево в существующем формате объектов хранилища. */
git_tree *insight_version_tree(git_repository *repo, const gchar *spec)
{
	git_object *object = NULL, *tree = NULL;
	if (insight_version_object(repo, spec, &object))
		git_object_peel(&tree, object, GIT_OBJECT_TREE);
	git_object_free(object);
	return (git_tree *)tree;
}

/* EN: Read a bounded blob or report its byte size from spec.
 * RU: Читает ограниченный объект spec либо возвращает его размер в байтах. */
static int blob(git_repository *repo, const gchar *spec, gboolean size, GString *output)
{
	git_object *object = NULL;
	int status = -1;
	if (insight_version_object(repo, spec, &object) && git_object_type(object) == GIT_OBJECT_BLOB)
	{
		git_blob *blob = (git_blob *)object;
		git_object_size_t length = git_blob_rawsize(blob);
		if (size)
			g_string_append_printf(output, "%" G_GUINT64_FORMAT "\n", (guint64)length);
		else if (length && length <= 32 * 1024 * 1024)
			g_string_append_len(output, git_blob_rawcontent(blob), length);
		if (size || length <= 32 * 1024 * 1024)
			status = 0;
	}
	git_object_free(object);
	return status;
}

/* EN: List files under the requested revision using the selected framing and size fields.
 * RU: Перечисляет файлы версии с выбранными разделителями и сведениями о размере. */
static int names(git_repository *repo, const gchar *const *args, GString *out)
{
	const gchar *spec = NULL;
	gboolean limited = insight_version_opt(args, "--"), detailed = insight_version_opt(args, "--long");
	gchar separator = insight_version_opt(args, "-z") ? 0 : '\n';
	for (guint n = 1; !spec && args[n]; n++)
		if (args[n][0] != '-')
			spec = args[n];
	git_tree *tree = insight_version_tree(repo, spec);
	git_index *index = NULL;
	int status = tree && git_index_new(&index) == 0 ? git_index_read_tree(index, tree) : -1;
	for (size_t n = 0; !status && n < git_index_entrycount(index); n++)
	{
		const git_index_entry *entry = git_index_get_byindex(index, n);
		if (limited && !g_str_has_prefix(entry->path, "files/"))
			continue;
		if (detailed)
		{
			git_blob *value = NULL;
			if (git_blob_lookup(&value, repo, &entry->id) < 0)
				continue;
			gchar id[GIT_OID_HEXSZ + 1];
			git_oid_tostr(id, sizeof id, &entry->id);
			g_string_append_printf(out, "%06o blob %s %" G_GUINT64_FORMAT "\t", entry->mode, id,
				(guint64)git_blob_rawsize(value));
			git_blob_free(value);
		}
		g_string_append(out, entry->path);
		g_string_append_c(out, separator);
	}
	git_index_free(index);
	git_tree_free(tree);
	return status;
}

/* EN: Read a newline-bounded import directive from cursor and advance to its payload.
 * RU: Читает ограниченную строку команды импорта из cursor и переходит к её данным. */
static gchar *take_line(const gchar **cursor)
{
	const gchar *end = strchr(*cursor, '\n');
	if (!end || end - *cursor > 4096)
		return NULL;
	gchar *line = g_strndup(*cursor, end - *cursor);
	*cursor = end + 1;
	return line;
}

/* EN: Read the exact length-prefixed text payload at cursor.
 * RU: Читает текстовый блок в cursor по записанной длине. */
static GBytes *take_data(const gchar **cursor, const gchar *end)
{
	gchar *header = take_line(cursor);
	gchar *tail = NULL;
	guint64 size = g_str_has_prefix(header ? header : "", "data ") ? g_ascii_strtoull(header + 5, &tail, 10) : G_MAXUINT64;
	gboolean valid = tail && size < (guint64)(end - *cursor) && !*tail && (*cursor)[size] == '\n';
	g_free(header);
	if (!valid)
		return NULL;
	GBytes *result = g_bytes_new(*cursor, size);
	*cursor += size + 1;
	return result;
}

/* EN: Import the editor's one-commit snapshot protocol into directory. The old object layout is retained.
 * RU: Импортирует однокоммитный снимок редактора в directory с сохранением прежней схемы объектов. */
static gchar *snapshot(const gchar *directory, const gchar *input)
{
	const gchar *cursor = input, *end = input + strlen(input);
	gchar *commit = take_line(&cursor);
	if (!g_strcmp0(commit, "feature done"))
	{
		g_free(commit);
		commit = take_line(&cursor);
	}
	gchar *who = take_line(&cursor);
	GBytes *title = take_data(&cursor, end);
	gchar *message = title ? g_strndup(g_bytes_get_data(title, NULL), g_bytes_get_size(title)) : NULL;
	g_clear_pointer(&title, g_bytes_unref);
	const gchar *timestamp = who ? strstr(who, "> ") : NULL;
	gchar *line = take_line(&cursor), *parent = NULL;
	if (line && g_str_has_prefix(line, "from "))
	{
		parent = g_strdup(line + 5);
		g_free(line);
		line = take_line(&cursor);
	}
	gchar *result = NULL;
	if (commit && g_str_has_prefix(commit, "commit refs/heads/") && timestamp && message)
	{
		gboolean empty = !g_strcmp0(line, "deleteall") || !parent;
		InsightVersionSnapshot state = insight_version_begin(directory, commit + 7, message,
			g_ascii_strtoll(timestamp + 2, NULL, 10), empty, parent);
		if (empty && parent == NULL && state.parent != NULL)
			state.ok = FALSE;
		while (state.ok && line && strcmp(line, "done"))
		{
			if (g_str_has_prefix(line, "M 100644 inline "))
			{
				GBytes *bytes = take_data(&cursor, end);
				if (!bytes)
					state.ok = FALSE;
				else
				{
					insight_version_set(&state, line + 16, bytes, FALSE);
					g_bytes_unref(bytes);
				}
			}
			else if (*line && strcmp(line, "deleteall"))
				state.ok = FALSE;
			g_free(line);
			line = take_line(&cursor);
		}
		state.ok = state.ok && !g_strcmp0(line, "done");
		if (insight_version_finish(&state))
			result = g_strdup("");
	}
	g_free(commit);
	g_free(who);
	g_free(message);
	g_free(parent);
	g_free(line);
	return result;
}

/* EN: Compare the two string pointers used by GLib's pointer-array sort.
 * RU: Сравнивает указатели на строки для сортировки массива указателей GLib. */
gint insight_version_compare_strings(gconstpointer a, gconstpointer b)
{
	return g_strcmp0(*(const gchar *const *)a, *(const gchar *const *)b);
}

/* EN: Change a local branch pointer with optional compare-and-set or guarded deletion.
 * RU: Обновляет или удаляет ссылку ветки с необязательной проверкой ожидаемой вершины. */
static int update_ref(git_repository *repo, const gchar *const *args)
{
	git_reference *reference = NULL;
	git_oid current, target;
	int status;
	if (!strcmp(args[1], "-d"))
	{
		status = git_reference_lookup(&reference, repo, args[2]);
		if (!status)
			status = git_oid_fromstr(&current, args[3]) == 0 &&
				git_reference_target(reference) && git_oid_equal(&current, git_reference_target(reference)) ?
				git_reference_delete(reference) : -1;
	}
	else
	{
		status = git_oid_fromstr(&target, args[2]);
		if (!status && args[3])
		{
			status = git_oid_fromstr(&current, args[3]);
			if (!status)
				status = git_reference_create_matching(&reference, repo, args[1], &target,
					!git_oid_is_zero(&current), git_oid_is_zero(&current) ? NULL : &current, "Update local revision");
		}
		else if (!status)
			status = git_reference_create(&reference, repo, args[1], &target, 1, "Update local revision");
	}
	git_reference_free(reference);
	return status;
}

/* EN: Read or change branch metadata in local configuration without loading system configuration.
 * RU: Читает или меняет метаданные ветки только в локальной конфигурации. */
static int config(git_repository *repo, const gchar *const *args, GString *out)
{
	git_config *merged = NULL, *local = NULL;
	int status = git_repository_config(&merged, repo);
	if (!status)
		status = git_config_open_level(&local, merged, GIT_CONFIG_LEVEL_LOCAL);
	if (!status && !strcmp(args[2], "--replace-all"))
		status = git_config_set_string(local, args[4], args[5]);
	else if (!status)
	{
		git_config_iterator *iter = NULL;
		git_config_entry *entry = NULL;
		status = git_config_iterator_glob_new(&iter, local, args[3]);
		while (!status && git_config_next(&entry, iter) == 0)
			g_string_append_printf(out, "%s %s\n", entry->name, entry->value);
		git_config_iterator_free(iter);
	}
	git_config_free(local);
	git_config_free(merged);
	return status;
}

/* EN: Execute the editor's typed internal command against directory/worktree, returning status and output.
 * RU: Выполняет внутреннюю команду редактора для directory/worktree, возвращая код и вывод. */
int insight_version_execute(const gchar *directory, const gchar *worktree, const gchar *const *args,
	const gchar *input, GString *out)
{
	while (!g_strcmp0(args[0], "-c") && args[1])
		args += 2;
	const gchar *action = args[0];
	if (!strcmp(action, "fast-import"))
	{
		gchar *result = input ? snapshot(directory, input) : NULL;
		if (!result)
			return -1;
		g_free(result);
		return 0;
	}
	if (!strcmp(action, "merge-file"))
		return insight_version_merge(args, out);
	git_repository *repo = insight_version_open(directory, worktree, FALSE);
	if (!repo)
		return -1;
	int status = -1;
	if (!strcmp(action, "ls-tree"))
		status = names(repo, args, out);
	else if (!strcmp(action, "show") || !strcmp(action, "cat-file"))
		status = blob(repo, !strcmp(action, "show") ? args[1] : args[2], !g_strcmp0(args[1], "-s"), out);
	else if (!strcmp(action, "rev-parse"))
	{
		git_object *object = NULL;
		if (insight_version_object(repo, args[2], &object))
		{
			gchar *text = insight_version_id(git_object_id(object));
			g_string_append(out, text);
			g_free(text);
			status = 0;
		}
		git_object_free(object);
	}
	else if (!strcmp(action, "merge-base"))
	{
		git_object *left = NULL, *right = NULL;
		git_oid base;
		if (insight_version_object(repo, args[1], &left) && insight_version_object(repo, args[2], &right))
		{
			status = git_merge_base(&base, repo, git_object_id(left), git_object_id(right));
			if (!status)
			{
				gchar *name = insight_version_id(&base);
				g_string_append(out, name);
				g_free(name);
			}
		}
		git_object_free(right);
		git_object_free(left);
	}
	else if (!strcmp(action, "log") || !strcmp(action, "rev-list") || !strcmp(action, "format-patch"))
		status = insight_version_log(repo, args, out);
	else if (!strcmp(action, "diff") || !strcmp(action, "diff-tree"))
		status = insight_version_diff(repo, args, out);
	else if (!strcmp(action, "for-each-ref"))
		status = insight_version_refs(repo, args, out);
	else if (!strcmp(action, "update-ref"))
		status = update_ref(repo, args);
	else if (!strcmp(action, "config"))
		status = config(repo, args, out);
	else if (!strcmp(action, "hash-object") && input)
	{
		git_oid id;
		status = git_blob_create_from_buffer(&id, repo, input, strlen(input));
		if (!status)
		{
			gchar *name = insight_version_id(&id);
			g_string_append(out, name);
			g_free(name);
		}
	}
	else if (!strcmp(action, "mktree") && input && g_str_has_prefix(input, "100644 blob "))
	{
		git_treebuilder *builder = NULL;
		git_oid object, id;
		const gchar *tab = strchr(input, '\t');
		gchar *name = tab ? g_strstrip(g_strdup(tab + 1)) : NULL;
		status = name && git_oid_fromstrn(&object, input + 12, GIT_OID_HEXSZ) == 0 &&
			git_treebuilder_new(&builder, repo, NULL) == 0 &&
			git_treebuilder_insert(NULL, builder, name, &object, GIT_FILEMODE_BLOB) == 0 ?
			git_treebuilder_write(&id, builder) : -1;
		if (!status)
		{
			gchar *value = insight_version_id(&id);
			g_string_append(out, value);
			g_free(value);
		}
		g_free(name);
		git_treebuilder_free(builder);
	}
	else if (!strcmp(action, "commit-tree"))
	{
		const gchar *parent = NULL, *message = "";
		for (guint n = 2; args[n] && args[n + 1]; n += 2)
			if (!strcmp(args[n], "-m"))
				message = args[n + 1];
			else if (!strcmp(args[n], "-p"))
				parent = args[n + 1];
		gchar *written = insight_version_commit_tree(repo, args[1], parent, message, NULL);
		status = written ? 0 : -1;
		if (written)
			g_string_append(out, written);
		g_free(written);
	}
	else
		status = insight_version_worktree_command(repo, args, input, out);
	git_repository_free(repo);
	return status;
}
