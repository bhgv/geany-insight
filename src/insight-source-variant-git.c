/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Commit variant snapshots without a worktree and update independent branch heads atomically.
 * RU: Сохраняет снимки вариантов без рабочей копии и атомарно обновляет вершины отдельных веток. */
#include "insight-source-variant-git.h"
#include "insight-ai-change-git.h"
#include <glib/gstdio.h>
#include <string.h>

/* EN: Validate a full Git object ID in value. Missing values are invalid.
 * RU: Проверяет полный идентификатор объекта Git в value. Отсутствующее значение недопустимо. */
static gboolean valid_object(const gchar *value)
{
	return value && (strlen(value) == 40 || strlen(value) == 64) &&
		strspn(value, "0123456789abcdef") == strlen(value);
}

/* EN: Return an owned internal branch prefix for the absolute source path.
 * RU: Возвращает выделенный префикс внутренней ветки для абсолютного пути source. */
gchar *insight_variant_git_prefix(const gchar *source)
{
	gchar *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, source, -1);
	gchar *prefix = g_strconcat("refs/heads/source-variants/", hash, "/", NULL);
	g_free(hash);
	return prefix;
}

/* EN: Release branch in data and its owned ref and tip.
 * RU: Освобождает ветку data и выделенные ref и tip. */
static void free_branch(gpointer data)
{
	InsightVariantBranch *branch = data;
	g_free(branch->ref);
	g_free(branch->tip);
	g_free(branch);
}

/* EN: Return owned branches below prefix in directory, sorted by newest saved tip first.
 * RU: Возвращает ветки по prefix в directory от новых сохранённых версий к старым. */
GPtrArray *insight_variant_git_list(const gchar *directory, const gchar *prefix)
{
	GPtrArray *branches = g_ptr_array_new_with_free_func(free_branch);
	const gchar *args[] = {"for-each-ref", "--sort=refname", "--sort=-committerdate",
		"--format=%(refname) %(objectname)", prefix, NULL};
	gchar *output = insight_private_git_run(directory, args, NULL);
	gchar **lines = output ? g_strsplit(output, "\n", -1) : NULL;
	for (guint n = 0; lines && lines[n] && *lines[n]; n++)
	{
		gchar *space = strchr(lines[n], ' ');
		if (!space || !g_str_has_prefix(lines[n], prefix) || !valid_object(space + 1))
			continue;
		*space = '\0';
		const gchar *name = lines[n] + strlen(prefix);
		if (g_str_has_prefix(name, "backup-"))
			name += strlen("backup-");
		if (g_uuid_string_is_valid(name))
		{
			InsightVariantBranch *branch = g_new0(InsightVariantBranch, 1);
			branch->ref = g_strdup(lines[n]);
			branch->tip = g_strdup(space + 1);
			g_ptr_array_add(branches, branch);
		}
	}
	g_strfreev(lines);
	g_free(output);
	return branches;
}

/* EN: Read private Git branch descriptions under prefix in directory. The caller owns the table.
 * RU: Читает описания внутренних веток по prefix в directory. Таблица принадлежит вызывающему. */
GHashTable *insight_variant_git_descriptions(const gchar *directory, const gchar *prefix)
{
	GHashTable *names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
	const gchar *args[] = {"config", "--local", "--get-regexp", "^branch[.]source-variants/.*[.]description$", NULL};
	gchar *output = insight_private_git_run(directory, args, NULL);
	gchar **lines = output ? g_strsplit(output, "\n", -1) : NULL;
	const gchar *suffix = ".description";
	for (guint n = 0; lines && lines[n] && *lines[n]; n++)
	{
		gchar *space = strchr(lines[n], ' ');
		if (!space || !space[1] || !g_utf8_validate(space + 1, -1, NULL))
			continue;
		*space = '\0';
		if (!g_str_has_suffix(lines[n], suffix))
			continue;
		lines[n][strlen(lines[n]) - strlen(suffix)] = '\0';
		gchar *ref = g_strconcat("refs/heads/", lines[n] + strlen("branch."), NULL);
		if (g_str_has_prefix(ref, prefix))
			g_hash_table_replace(names, ref, g_strdup(space + 1));
		else
			g_free(ref);
	}
	g_strfreev(lines);
	g_free(output);
	return names;
}

/* EN: Save description for ref in directory's branch configuration. Return FALSE on Git failure.
 * RU: Сохраняет description для ref в настройках веток directory. Возвращает FALSE при сбое Git. */
gboolean insight_variant_git_describe(const gchar *directory, const gchar *ref, const gchar *description)
{
	gchar *key = g_strdup_printf("branch.%s.description", ref + strlen("refs/heads/"));
	const gchar *args[] = {"config", "--local", "--replace-all", "--", key, description, NULL};
	gchar *output = insight_private_git_run(directory, args, NULL);
	gboolean saved = output != NULL;
	g_free(output);
	g_free(key);
	return saved;
}

/* EN: Free the revision in data and its owned commit ID.
 * RU: Освобождает версию data и её идентификатор коммита. */
static void free_revision(gpointer data)
{
	InsightVariantRevision *revision = data;
	g_free(revision->commit);
	g_free(revision);
}

/* EN: Return up to 100 owned revisions from tip of a variant in directory, newest first.
 * Stop at the fork commit so revisions of an ancestor branch are excluded.
 * RU: Возвращает до 100 сохранённых версий варианта от tip из directory, начиная с новых.
 * Останавливается на создании ветки, чтобы исключить коммиты ветки-предка. */
GPtrArray *insight_variant_git_revisions(const gchar *directory, const gchar *tip)
{
	GPtrArray *revisions = g_ptr_array_new_with_free_func(free_revision);
	if (!valid_object(tip))
		return revisions;
	const gchar *args[] = {"log", "--first-parent", "--max-count=100", "--format=%H%x09%ct%x09%s", tip, "--", NULL};
	gchar *output = insight_private_git_run(directory, args, NULL);
	gchar **lines = output ? g_strsplit(output, "\n", -1) : NULL;
	for (guint n = 0; lines && lines[n] && *lines[n]; n++)
	{
		gchar *time = strchr(lines[n], '\t');
		gchar *subject = time ? strchr(time + 1, '\t') : NULL;
		if (!subject)
			break;
		*time++ = '\0';
		*subject++ = '\0';
		gboolean fork = !strcmp(subject, "Fork source variant");
		if (!valid_object(lines[n]) || (!fork && strcmp(subject, "Save source variant")))
			break;
		InsightVariantRevision *revision = g_new0(InsightVariantRevision, 1);
		revision->commit = g_strdup(lines[n]);
		revision->time = g_ascii_strtoll(time, NULL, 10);
		g_ptr_array_add(revisions, revision);
		if (fork)
			break;
	}
	g_strfreev(lines);
	g_free(output);
	return revisions;
}

/* EN: Save text on ref in directory, using parent as the previous commit if supplied.
 * Compare against expected (NULL requires a new ref). Return the owned new tip or NULL on failure.
 * RU: Сохраняет text в ветку ref в directory с предком parent, если он задан.
 * Сверяет вершину с expected (NULL требует новую ветку). Возвращает выделенный ID новой вершины либо NULL. */
gchar *insight_variant_git_commit(const gchar *directory, const gchar *ref, const gchar *parent,
	const gchar *expected, const gchar *text)
{
	if ((parent && !valid_object(parent)) || (expected && !valid_object(expected)) ||
		g_mkdir_with_parents(directory, 0700) != 0 || !insight_private_git_ensure(directory))
		return NULL;

	const gchar *hash_args[] = {"hash-object", "-w", "--stdin", NULL};
	gchar *blob = insight_private_git_run(directory, hash_args, text);
	if (!blob || !valid_object(g_strstrip(blob)))
	{
		g_free(blob);
		return NULL;
	}
	gchar *entry = g_strdup_printf("100644 blob %s\tsource\n", blob);
	const gchar *tree_args[] = {"mktree", NULL};
	gchar *tree = insight_private_git_run(directory, tree_args, entry);
	g_free(entry);
	g_free(blob);
	if (!tree || !valid_object(g_strstrip(tree)))
	{
		g_free(tree);
		return NULL;
	}

	const gchar *commit_args[] = {"-c", "user.name=Geany Insight", "-c", "user.email=source-variants@localhost",
		"-c", "commit.gpgSign=false", "commit-tree", tree, "-m",
		expected ? "Save source variant" : "Fork source variant", parent ? "-p" : NULL, parent, NULL};
	gchar *commit = insight_private_git_run(directory, commit_args, NULL);
	g_free(tree);
	if (!commit || !valid_object(g_strstrip(commit)))
	{
		g_free(commit);
		return NULL;
	}
	gchar *zero = expected ? NULL : g_strnfill(strlen(commit), '0');
	const gchar *update_args[] = {"update-ref", ref, commit, expected ? expected : zero, NULL};
	gchar *updated = insight_private_git_run(directory, update_args, NULL);
	if (!updated)
		g_clear_pointer(&commit, g_free);
	g_free(updated);
	g_free(zero);
	return commit;
}
