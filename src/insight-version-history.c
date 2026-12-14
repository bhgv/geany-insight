/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Enumerate the embedded store's revision history and branch references.
 * RU: Перечисляет версии и ветки встроенного хранилища. */
#include "insight-version-store.h"
#include <string.h>

/* EN: Render the editor's typed history record format for commit into out.
 * RU: Записывает типизированную строку истории commit в out. */
static void record(GString *out, git_commit *commit, const gchar *format)
{
	gchar id[GIT_OID_HEXSZ + 1];
	git_oid_tostr(id, sizeof id, git_commit_id(commit));
	const gchar *summary = git_commit_summary(commit);
	gint64 time = git_commit_time(commit);
	if (!strcmp(format, "%ct%x09%H"))
		g_string_append_printf(out, "%" G_GINT64_FORMAT "\t%s", time, id);
	else if (!strcmp(format, "%H%x09%ct%x09%s"))
		g_string_append_printf(out, "%s\t%" G_GINT64_FORMAT "\t%s", id, time, summary ? summary : "");
	else if (!strcmp(format, "T%ct%x09%H%x09%P"))
	{
		g_string_append_printf(out, "T%" G_GINT64_FORMAT "\t%s\t", time, id);
		for (unsigned int n = 0; n < git_commit_parentcount(commit); n++)
		{
			git_oid_tostr(id, sizeof id, git_commit_parent_id(commit, n));
			g_string_append_printf(out, "%s%s", n ? " " : "", id);
		}
	}
	else if (*format)
		g_string_append_printf(out, "%s\t%s", id, summary ? summary : "");
}

/* EN: Append file deltas of commit for report and patch validation readers.
 * RU: Добавляет изменения файлов commit для отчёта и проверки патчей. */
static gboolean changes(git_repository *repo, git_commit *commit, GString *out, gboolean raw)
{
	git_commit *parent = NULL;
	git_tree *before = NULL, *after = NULL;
	git_diff *diff = NULL;
	gboolean ok = (!git_commit_parentcount(commit) || (git_commit_parent(&parent, commit, 0) == 0 &&
		git_commit_tree(&before, parent) == 0)) && git_commit_tree(&after, commit) == 0 &&
		git_diff_tree_to_tree(&diff, repo, before, after, NULL) == 0;
	for (size_t n = 0; ok && n < git_diff_num_deltas(diff); n++)
	{
		const git_diff_delta *delta = git_diff_get_delta(diff, n);
		char kind = git_diff_status_char(delta->status);
		if (raw)
		{
			gchar a[GIT_OID_HEXSZ + 1], b[GIT_OID_HEXSZ + 1];
			git_oid_tostr(a, sizeof a, &delta->old_file.id);
			git_oid_tostr(b, sizeof b, &delta->new_file.id);
			g_string_append_printf(out, ":%06o %06o %s %s %c", delta->old_file.mode, delta->new_file.mode, a, b, kind);
		}
		else
			g_string_append_c(out, kind);
		g_string_append_c(out, 0);
		g_string_append_len(out, delta->new_file.path, strlen(delta->new_file.path) + 1);
	}
	git_diff_free(diff);
	git_tree_free(after);
	git_tree_free(before);
	git_commit_free(parent);
	return ok;
}

/* EN: Test whether commit changes path relative to its first parent.
 * RU: Проверяет, изменён ли path относительно первого родителя commit. */
static gboolean changed_path(git_commit *commit, const gchar *path)
{
	if (!path)
		return TRUE;
	git_commit *parent = NULL;
	git_tree *before = NULL, *after = NULL;
	git_tree_entry *old = NULL, *new = NULL;
	if (git_commit_parent(&parent, commit, 0) == 0 && git_commit_tree(&before, parent) == 0)
		git_tree_entry_bypath(&old, before, path);
	if (git_commit_tree(&after, commit) == 0)
		git_tree_entry_bypath(&new, after, path);
	gboolean different = old != new;
	if (old && new)
		different = !git_oid_equal(git_tree_entry_id(old), git_tree_entry_id(new)) ||
			git_tree_entry_filemode(old) != git_tree_entry_filemode(new);
	git_tree_entry_free(old);
	git_tree_entry_free(new);
	git_tree_free(before);
	git_tree_free(after);
	git_commit_free(parent);
	return different;
}

/* EN: Traverse a revision or a bounded range from args. Keep first-parent semantics for experiment history.
 * RU: Обходит версию либо ограниченный диапазон args, учитывая режим первого родителя. */
int insight_version_log(git_repository *repo, const gchar *const *args, GString *out)
{
	gboolean list = !strcmp(args[0], "rev-list"), count_only = insight_version_opt(args, "--count");
	gboolean raw = insight_version_opt(args, "--raw"), paths = insight_version_opt(args, "--name-status");
	gboolean email = !strcmp(args[0], "format-patch");
	const gchar *format = "%H%x09%s", *spec = NULL, *path = NULL;
	guint limit = 10000, count = 0;
	gint64 since = 0, until = G_MAXINT64;
	for (guint n = 1; args[n]; n++)
	{
		if (!strcmp(args[n], "--"))
		{
			if (!email)
				path = args[n + 1];
			break;
		}
		if (g_str_has_prefix(args[n], "--format="))
			format = args[n] + 9;
		else if (g_str_has_prefix(args[n], "--max-count="))
			limit = MIN(limit, g_ascii_strtoull(args[n] + 12, NULL, 10));
		else if (args[n][0] == '-' && g_ascii_isdigit(args[n][1]))
			limit = MIN(limit, g_ascii_strtoull(args[n] + 1, NULL, 10));
		else if (g_str_has_prefix(args[n], "--since=@"))
			since = g_ascii_strtoll(args[n] + 9, NULL, 10);
		else if (g_str_has_prefix(args[n], "--until=@"))
			until = g_ascii_strtoll(args[n] + 9, NULL, 10);
		else if (args[n][0] != '-')
			spec = args[n];
	}
	git_revwalk *walk = NULL;
	git_object *object = NULL;
	git_oid id;
	int status = spec ? git_revwalk_new(&walk, repo) : -1;
	if (!status)
	{
		git_revwalk_sorting(walk, GIT_SORT_TOPOLOGICAL | GIT_SORT_TIME | (email ? GIT_SORT_REVERSE : 0));
		if (insight_version_opt(args, "--first-parent"))
			git_revwalk_simplify_first_parent(walk);
		if (strstr(spec, ".."))
			status = git_revwalk_push_range(walk, spec);
		else if (insight_version_object(repo, spec, &object))
			status = git_revwalk_push(walk, git_object_id(object));
		else
			status = -1;
	}
	while (!status && count < limit && git_revwalk_next(&id, walk) == 0)
	{
		git_commit *commit = NULL;
		status = git_commit_lookup(&commit, repo, &id);
		if (status)
			break;
		git_time_t time = git_commit_time(commit);
		if (time >= since && time <= until && changed_path(commit, path))
		{
			count++;
			if (email)
			{
				git_buf mail = GIT_BUF_INIT;
				git_email_create_options options = GIT_EMAIL_CREATE_OPTIONS_INIT;
				options.diff_opts.id_abbrev = GIT_OID_HEXSZ;
				status = git_email_create_from_commit(&mail, commit, &options);
				if (!status && mail.size)
					g_string_append_len(out, mail.ptr, mail.size);
				git_buf_dispose(&mail);
			}
			else if (!count_only && list)
			{
				gchar *line = insight_version_id(&id);
				g_string_append(out, line);
				g_free(line);
			}
			else if (!count_only)
			{
				if (*format)
				{
					record(out, commit, format);
					g_string_append_c(out, insight_version_opt(args, "-z") ? 0 : '\n');
				}
				if ((raw || paths) && !changes(repo, commit, out, raw))
					status = -1;
			}
		}
		git_commit_free(commit);
	}
	if (!status && count_only)
		g_string_append_printf(out, "%u\n", count);
	git_object_free(object);
	git_revwalk_free(walk);
	return status;
}

/* EN: List branch refs selected by args, with names and object IDs from the local database.
 * RU: Перечисляет выбранные args ветки с именами и идентификаторами из локального хранилища. */
int insight_version_refs(git_repository *repo, const gchar *const *args, GString *out)
{
	git_reference_iterator *iterator = NULL;
	if (git_reference_iterator_new(&iterator, repo) < 0)
		return -1;
	const gchar *format = "";
	guint limit = G_MAXUINT;
	for (guint n = 1; args[n]; n++)
	{
		if (g_str_has_prefix(args[n], "--format="))
			format = args[n] + 9;
		if (g_str_has_prefix(args[n], "--count="))
			limit = g_ascii_strtoull(args[n] + 8, NULL, 10);
	}
	GPtrArray *rows = g_ptr_array_new_with_free_func(g_free);
	git_reference *reference = NULL;
	while (git_reference_next(&reference, iterator) == 0)
	{
		const gchar *name = git_reference_name(reference);
		gboolean selected = FALSE;
		for (guint n = 1; args[n]; n++)
			selected |= args[n][0] != '-' && g_str_has_prefix(name, args[n]);
		const git_oid *target = git_reference_target(reference);
		if (selected && target)
		{
			gchar id[GIT_OID_HEXSZ + 1];
			git_oid_tostr(id, sizeof id, target);
			git_commit *commit = NULL;
			git_commit_lookup(&commit, repo, target);
			gint64 time = commit ? git_commit_time(commit) : 0;
			GDateTime *date = g_date_time_new_from_unix_local(time);
			gchar *stamp = date ? g_date_time_format(date, "%Y-%m-%d") : g_strdup("");
			gchar *value = strstr(format, "%09") ? g_strdup_printf("%s\t%s\t%s", id, name + strlen("refs/heads/"), stamp) :
				g_str_has_prefix(format, "%(refname)") ? g_strdup_printf("%s %s", name, id) : g_strdup_printf("%s %s", id, name);
			g_ptr_array_add(rows, g_strdup_printf("%020" G_GINT64_FORMAT " %s\n", G_MAXINT64 - MAX(0, time), value));
			g_free(value);
			g_free(stamp);
			g_clear_pointer(&date, g_date_time_unref);
			git_commit_free(commit);
		}
		git_reference_free(reference);
	}
	g_ptr_array_sort(rows, insight_version_compare_strings);
	for (guint n = 0; n < MIN(limit, rows->len); n++)
		g_string_append(out, (gchar *)rows->pdata[n] + 21);
	g_ptr_array_unref(rows);
	git_reference_iterator_free(iterator);
	return 0;
}
