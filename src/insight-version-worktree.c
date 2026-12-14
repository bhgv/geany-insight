/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Materialize isolated revision worktrees and commit their local index.
 * RU: Создаёт отдельные рабочие копии версий и фиксирует их локальный индекс. */
#include "insight-version-store.h"
#include <string.h>

/* EN: Materialize args' commit as a linked branch or detached worktree. Only own temporary refs are removed.
 * RU: Создаёт рабочую копию коммита из args на ветке или без неё. Удаляет только свою временную ссылку. */
static gboolean add_worktree(git_repository *repo, const gchar *const *args)
{
	gboolean detached = !strcmp(args[3], "--detach");
	const gchar *path = args[detached ? 4 : 5], *base = args[detached ? 5 : 6];
	gchar *name = g_path_get_basename(path);
	gchar *ref = g_strconcat("refs/heads/", detached ? "checkouts/" : "", detached ? name : args[4], NULL);
	git_object *object = NULL;
	git_reference *reference = NULL;
	git_worktree *tree = NULL;
	git_repository *copy = NULL;
	git_worktree_add_options options = GIT_WORKTREE_ADD_OPTIONS_INIT;
	options.checkout_options.checkout_strategy = GIT_CHECKOUT_SAFE;
	options.checkout_options.disable_filters = 1;
	gboolean ok = insight_version_object(repo, base, &object) &&
		git_reference_create(&reference, repo, ref, git_object_id(object), 0, "Create isolated checkout") == 0;
	if (ok)
	{
		options.ref = reference;
		ok = git_worktree_add(&tree, repo, name, path, &options) == 0;
	}
	if (ok && detached)
		ok = git_repository_open(&copy, path) == 0 &&
			git_repository_set_head_detached(copy, git_object_id(object)) == 0;
	if (!ok && tree)
	{
		git_worktree_prune_options prune = GIT_WORKTREE_PRUNE_OPTIONS_INIT;
		prune.flags = GIT_WORKTREE_PRUNE_VALID | GIT_WORKTREE_PRUNE_WORKING_TREE;
		git_worktree_prune(tree, &prune);
	}
	if (reference && (detached || !ok))
		git_reference_delete(reference);
	git_repository_free(copy);
	git_worktree_free(tree);
	git_reference_free(reference);
	git_object_free(object);
	g_free(name);
	g_free(ref);
	return ok;
}

/* EN: Remove the worktree registered at path. Never remove a differently registered working directory.
 * RU: Удаляет только рабочую копию, зарегистрированную по path, не затрагивая другие каталоги. */
static gboolean remove_worktree(git_repository *repo, const gchar *path)
{
	gchar *name = g_path_get_basename(path);
	git_worktree *worktree = NULL;
	gboolean ok = git_worktree_lookup(&worktree, repo, name) == 0;
	if (ok)
	{
		GFile *requested = g_file_new_for_path(path), *actual = g_file_new_for_path(git_worktree_path(worktree));
		ok = g_file_equal(requested, actual);
		g_object_unref(requested);
		g_object_unref(actual);
	}
	if (ok)
	{
		git_worktree_prune_options options = GIT_WORKTREE_PRUNE_OPTIONS_INIT;
		options.flags = GIT_WORKTREE_PRUNE_VALID | GIT_WORKTREE_PRUNE_WORKING_TREE;
		ok = git_worktree_prune(worktree, &options) == 0;
	}
	git_worktree_free(worktree);
	g_free(name);
	return ok;
}

/* EN: Commit tree on the worktree's HEAD, using parent if explicitly supplied by a revision recipe.
 * RU: Фиксирует tree на HEAD рабочей копии с parent, если рецепт передаёт его явно. */
gchar *insight_version_commit_tree(git_repository *repo, const gchar *tree_spec,
	const gchar *parent, const gchar *message, const gchar *ref)
{
	git_tree *tree = insight_version_tree(repo, tree_spec);
	git_object *ancestor = NULL;
	git_signature *signature = NULL;
	git_oid id;
	gboolean ok = tree && (!parent || insight_version_object(repo, parent, &ancestor)) &&
		git_signature_now(&signature, "Geany Insight", "experiments@localhost") == 0;
	const git_commit *parents[] = {(git_commit *)ancestor};
	if (ok)
		ok = git_commit_create(&id, repo, ref, signature, signature, NULL, message, tree,
			ancestor ? 1 : 0, parents) == 0;
	git_signature_free(signature);
	git_object_free(ancestor);
	git_tree_free(tree);
	return ok ? insight_version_id(&id) : NULL;
}

/* EN: Stage the files subtree and propagate deletions in the index without consulting external filters.
 * RU: Готовит файлы из files и учитывает удаления в индексе без внешних фильтров. */
static gboolean stage(git_repository *repo, git_index *index, gboolean force)
{
	char *specs[] = {"files"};
	git_strarray paths = {specs, 1};
	unsigned int flags = GIT_INDEX_ADD_DISABLE_PATHSPEC_MATCH | (force ? GIT_INDEX_ADD_FORCE : 0);
	return git_index_update_all(index, &paths, NULL, NULL) == 0 &&
		git_index_add_all(index, &paths, flags, NULL, NULL) == 0 && git_index_write(index) == 0;
}

/* EN: Return cached/untracked paths requested by args, separated by NUL for the existing path readers.
 * RU: Возвращает запрошенные args пути индекса и новые файлы с разделителем NUL. */
static void list_files(git_repository *repo, git_index *index, const gchar *const *args, GString *output)
{
	if (!insight_version_opt(args, "--others") || insight_version_opt(args, "--cached"))
		for (size_t n = 0; n < git_index_entrycount(index); n++)
		{
			const char *path = git_index_get_byindex(index, n)->path;
			if (g_str_has_prefix(path, "files/"))
				g_string_append_len(output, path, strlen(path) + 1);
		}
	if (!insight_version_opt(args, "--others"))
		return;
	git_status_list *list = NULL;
	git_status_options options = GIT_STATUS_OPTIONS_INIT;
	options.show = GIT_STATUS_SHOW_WORKDIR_ONLY;
	options.flags = GIT_STATUS_OPT_INCLUDE_UNTRACKED | GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS;
	if (git_status_list_new(&list, repo, &options) == 0)
		for (size_t n = 0; n < git_status_list_entrycount(list); n++)
		{
			const git_status_entry *entry = git_status_byindex(list, n);
			if (!(entry->status & GIT_STATUS_WT_NEW) || !entry->index_to_workdir)
				continue;
			const char *path = entry->index_to_workdir->new_file.path;
			if (g_str_has_prefix(path, "files/"))
				g_string_append_len(output, path, strlen(path) + 1);
		}
	git_status_list_free(list);
}

/* EN: Apply a private checkout/index operation, emitting bounded output and returning native result status.
 * RU: Выполняет операцию рабочей копии или индекса, возвращая ограниченный вывод и код результата. */
int insight_version_worktree_command(git_repository *repo, const gchar *const *args, const gchar *input, GString *output)
{
	const gchar *action = args[0];
	if (!strcmp(action, "worktree"))
		return (!strcmp(args[1], "add") ? add_worktree(repo, args) : remove_worktree(repo, args[3])) ? 0 : -1;
	if (!strcmp(action, "symbolic-ref"))
	{
		git_reference *head = NULL;
		gboolean ok = git_reference_lookup(&head, repo, "HEAD") == 0 && git_reference_symbolic_target(head);
		if (ok)
			g_string_append_printf(output, "%s\n", git_reference_symbolic_target(head));
		git_reference_free(head);
		return ok ? 0 : -1;
	}
	git_index *index = NULL;
	if (git_repository_index(&index, repo) < 0)
		return -1;
	int status = -1;
	if (!strcmp(action, "add"))
		status = stage(repo, index, insight_version_opt(args, "-f")) ? 0 : -1;
	else if (!strcmp(action, "read-tree") || !strcmp(action, "reset"))
	{
		git_tree *tree = insight_version_tree(repo, args[2]);
		status = tree && git_index_read_tree(index, tree) == 0 ? git_index_write(index) : -1;
		git_tree_free(tree);
	}
	else if (!strcmp(action, "write-tree") || !strcmp(action, "commit"))
	{
		git_oid id;
		status = git_index_write_tree(&id, index);
		if (!status)
		{
			gchar *name = insight_version_id(&id);
			if (!strcmp(action, "commit"))
			{
				const gchar *message = args[!g_strcmp0(args[1], "--allow-empty") ? 3 : 2];
				gchar *written = insight_version_commit_tree(repo, g_strstrip(name), "HEAD", message, "HEAD");
				status = written ? 0 : -1;
				g_free(written);
			}
			else
				g_string_append(output, name);
			g_free(name);
		}
	}
	else if (!strcmp(action, "ls-files"))
	{
		list_files(repo, index, args, output);
		status = 0;
	}
	else if (!strcmp(action, "status"))
	{
		git_status_list *list = NULL;
		git_status_options options = GIT_STATUS_OPTIONS_INIT;
		options.flags = GIT_STATUS_OPT_INCLUDE_UNTRACKED | GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS;
		status = git_status_list_new(&list, repo, &options);
		if (!status && git_status_list_entrycount(list))
			g_string_append(output, "Working copy has local changes\n");
		git_status_list_free(list);
	}
	else if (!strcmp(action, "apply") && input)
		status = insight_version_apply(repo, input, insight_version_opt(args, "--3way"));
	else if (!strcmp(action, "am"))
		status = insight_version_mail_import(repo, args[4]);
	git_index_free(index);
	return status;
}
