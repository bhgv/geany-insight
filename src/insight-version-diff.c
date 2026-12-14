/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Produce local revision diffs and merge previews with the embedded library.
 * RU: Сравнивает локальные версии и строит предварительное слияние встроенной библиотекой. */
#include "insight-version-store.h"
#include <string.h>

/* EN: Return whether the exact option flag occurs in args.
 * RU: Проверяет наличие точного параметра flag в args. */
gboolean insight_version_opt(const gchar *const *args, const gchar *flag)
{
	return g_strv_contains(args, flag);
}

/* EN: Create a tree/index/worktree diff for args without spawning a filter or using external tools.
 * RU: Сравнивает деревья, индекс или рабочую копию по args без запуска фильтров и внешних программ. */
static git_diff *build_diff(git_repository *repo, const gchar *const *args)
{
	git_diff_options options = GIT_DIFF_OPTIONS_INIT;
	options.flags = GIT_DIFF_DISABLE_PATHSPEC_MATCH;
	if (insight_version_opt(args, "--binary"))
		options.flags |= GIT_DIFF_SHOW_BINARY;
	options.id_abbrev = GIT_OID_HEXSZ;
	const gchar *revisions[2] = {NULL, NULL};
	guint count = 0;
	for (guint n = 1; args[n]; n++)
	{
		if (!strcmp(args[n], "--"))
		{
			options.pathspec.strings = (char **)(args + n + 1);
			options.pathspec.count = g_strv_length((gchar **)(args + n + 1));
			break;
		}
		if (args[n][0] != '-' && count < 2)
			revisions[count++] = args[n];
	}
	git_tree *left = insight_version_tree(repo, count ? revisions[0] : "HEAD");
	git_tree *right = count > 1 ? insight_version_tree(repo, revisions[1]) : NULL;
	git_diff *diff = NULL;
	int status = -1;
	if (left && right)
		status = git_diff_tree_to_tree(&diff, repo, left, right, &options);
	else if (left && count < 2)
	{
		if (insight_version_opt(args, "--cached"))
			status = git_diff_tree_to_index(&diff, repo, left, NULL, &options);
		else
			status = git_diff_tree_to_workdir_with_index(&diff, repo, left, &options);
	}
	git_tree_free(left);
	git_tree_free(right);
	if (status < 0)
		return NULL;
	if (insight_version_opt(args, "-M"))
	{
		git_diff_find_options find = GIT_DIFF_FIND_OPTIONS_INIT;
		find.flags = GIT_DIFF_FIND_RENAMES;
		find.rename_limit = 128;
		git_diff_find_similar(diff, &find);
	}
	return diff;
}

/* EN: Emit paths or raw entries in the established protocol, including NUL-separated rename paths.
 * RU: Записывает пути и сырые записи в прежнем протоколе, включая разделённые NUL пути переименований. */
static void emit_entries(git_diff *diff, const gchar *const *args, GString *output)
{
	gboolean raw = insight_version_opt(args, "--raw");
	gboolean counts = insight_version_opt(args, "--numstat");
	gchar separator = insight_version_opt(args, "-z") ? '\0' : '\n';
	const gchar *filter = NULL;
	for (guint n = 0; args[n]; n++)
		if (g_str_has_prefix(args[n], "--diff-filter="))
			filter = args[n] + strlen("--diff-filter=");
	for (size_t n = 0; n < git_diff_num_deltas(diff); n++)
	{
		const git_diff_delta *delta = git_diff_get_delta(diff, n);
		char kind = git_diff_status_char(delta->status);
		if (filter && !strchr(filter, kind))
			continue;
		if (raw)
		{
			gchar old[GIT_OID_HEXSZ + 1], new[GIT_OID_HEXSZ + 1];
			git_oid_tostr(old, sizeof old, &delta->old_file.id);
			git_oid_tostr(new, sizeof new, &delta->new_file.id);
			g_string_append_printf(output, ":%06o %06o %s %s %c", delta->old_file.mode, delta->new_file.mode, old, new, kind);
			if (kind == 'R')
				g_string_append_printf(output, "%03u", delta->similarity);
			g_string_append_c(output, separator ? '\t' : '\0');
		}
		if (counts)
		{
			git_patch *patch = NULL;
			size_t added = 0, removed = 0;
			if (git_patch_from_diff(&patch, diff, n) == 0 && patch &&
				git_patch_line_stats(NULL, &added, &removed, patch) == 0 && !(delta->flags & GIT_DIFF_FLAG_BINARY))
				g_string_append_printf(output, "%" G_GSIZE_FORMAT "\t%" G_GSIZE_FORMAT "\t", (gsize)added, (gsize)removed);
			else
				g_string_append(output, "-\t-\t");
			git_patch_free(patch);
		}
		g_string_append(output, raw && kind == 'R' ? delta->old_file.path : delta->new_file.path);
		g_string_append_c(output, separator);
		if (raw && kind == 'R')
		{
			g_string_append(output, delta->new_file.path);
			g_string_append_c(output, separator);
		}
	}
}

/* EN: Render diff options in args into output, returning zero on success.
 * RU: Записывает сравнение с параметрами args в output и возвращает ноль при успехе. */
int insight_version_diff(git_repository *repo, const gchar *const *args, GString *output)
{
	git_diff *diff = build_diff(repo, args);
	if (!diff)
		return -1;
	int status = 0;
	if (insight_version_opt(args, "--raw") || insight_version_opt(args, "--numstat") || insight_version_opt(args, "--name-only"))
		emit_entries(diff, args, output);
	else
	{
		git_buf buffer = GIT_BUF_INIT;
		if (insight_version_opt(args, "--stat"))
		{
			git_diff_stats *stats = NULL;
			status = git_diff_get_stats(&stats, diff);
			if (!status)
				status = git_diff_stats_to_buf(&buffer, stats, GIT_DIFF_STATS_FULL, 80);
			git_diff_stats_free(stats);
		}
		else
			status = git_diff_to_buf(&buffer, diff, GIT_DIFF_FORMAT_PATCH);
		if (!status && buffer.size)
			g_string_append_len(output, buffer.ptr, buffer.size);
		git_buf_dispose(&buffer);
	}
	git_diff_free(diff);
	return status;
}

/* EN: Merge the three temporary inputs in args, returning 1 when output contains conflict markers.
 * RU: Сливает три временных входа args и возвращает 1, если output содержит отметки конфликта. */
int insight_version_merge(const gchar *const *args, GString *output)
{
	git_merge_file_input files[3];
	gchar *bytes[3] = {NULL, NULL, NULL};
	gboolean ok = TRUE;
	for (guint n = 0; n < 3; n++)
	{
		git_merge_file_input_init(&files[n], GIT_MERGE_FILE_INPUT_VERSION);
		ok = ok && g_file_get_contents(args[10 + n], &bytes[n], &files[n].size, NULL);
		files[n].ptr = bytes[n];
	}
	git_merge_file_options options = GIT_MERGE_FILE_OPTIONS_INIT;
	options.our_label = args[4];
	options.ancestor_label = args[6];
	options.their_label = args[8];
	options.flags = GIT_MERGE_FILE_STYLE_DIFF3;
	git_merge_file_result result = {0};
	int status = ok ? git_merge_file(&result, &files[1], &files[0], &files[2], &options) : -1;
	if (!status)
	{
		g_string_append_len(output, result.ptr, result.len);
		status = result.automergeable ? 0 : 1;
	}
	git_merge_file_result_free(&result);
	for (guint n = 0; n < 3; n++)
		g_free(bytes[n]);
	return status;
}
