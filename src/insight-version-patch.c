/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Apply local patches and import text mail series inside an isolated working copy.
 * RU: Применяет локальные патчи и импортирует текстовые серии внутри отдельной рабочей копии. */
#include "insight-version-store.h"
#include <string.h>

/* EN: Reconstruct the changed entries' base, apply the patch there, then merge onto the current index.
 * RU: Восстанавливает базу изменённых записей, применяет патч к ней и сливает с текущим индексом. */
static int apply_three_way(git_repository *repo, git_diff *patch)
{
	git_index *index = NULL, *base_index = NULL, *theirs_index = NULL, *merged = NULL;
	git_tree *ours = NULL, *base = NULL, *theirs = NULL;
	git_oid base_id, ours_id, theirs_id;
	int status = git_repository_index(&index, repo);
	if (!status)
		status = git_index_write_tree(&ours_id, index);
	if (!status)
		status = git_tree_lookup(&ours, repo, &ours_id);
	if (!status)
		status = git_index_new(&base_index);
	if (!status)
		status = git_index_read_tree(base_index, ours);
	for (size_t n = 0; !status && n < git_diff_num_deltas(patch); n++)
	{
		const git_diff_delta *delta = git_diff_get_delta(patch, n);
		if (delta->status == GIT_DELTA_ADDED)
		{
			status = git_index_remove_bypath(base_index, delta->new_file.path);
			if (status == GIT_ENOTFOUND)
				status = 0;
		}
		else
		{
			git_blob *blob = NULL;
			status = git_blob_lookup(&blob, repo, &delta->old_file.id);
			if (!status)
			{
				git_index_entry entry = {0};
				entry.id = delta->old_file.id;
				entry.mode = delta->old_file.mode;
				entry.path = delta->old_file.path;
				status = git_index_add(base_index, &entry);
			}
			git_blob_free(blob);
		}
	}
	if (!status)
		status = git_index_write_tree_to(&base_id, base_index, repo);
	if (!status)
		status = git_tree_lookup(&base, repo, &base_id);
	if (!status)
		status = git_apply_to_tree(&theirs_index, repo, base, patch, NULL);
	if (!status)
		status = git_index_write_tree_to(&theirs_id, theirs_index, repo);
	if (!status)
		status = git_tree_lookup(&theirs, repo, &theirs_id);
	if (!status)
		status = git_merge_trees(&merged, repo, base, ours, theirs, NULL);
	if (!status && git_index_has_conflicts(merged))
		status = GIT_ECONFLICT;
	if (!status)
		status = git_index_write_tree_to(&theirs_id, merged, repo);
	if (!status)
	{
		git_tree_free(theirs);
		theirs = NULL;
		status = git_tree_lookup(&theirs, repo, &theirs_id);
	}
	if (!status)
		status = git_index_read_tree(index, theirs);
	if (!status)
		status = git_index_write(index);
	git_tree_free(theirs);
	git_tree_free(base);
	git_tree_free(ours);
	git_index_free(merged);
	git_index_free(theirs_index);
	git_index_free(base_index);
	git_index_free(index);
	return status;
}

/* EN: Parse patch text and apply it to the index. merge allows an object-based three-way attempt.
 * RU: Разбирает патч text и применяет к индексу. merge разрешает трёхстороннюю попытку на основе объектов. */
int insight_version_apply(git_repository *repo, const gchar *text, gboolean merge)
{
	git_diff *patch = NULL;
	int status = git_diff_from_buffer(&patch, text, strlen(text));
	if (!status)
	{
		status = git_apply(repo, patch, GIT_APPLY_LOCATION_INDEX, NULL);
		if (status < 0 && merge)
			status = apply_three_way(repo, patch);
	}
	git_diff_free(patch);
	return status;
}

/* EN: Obtain the subject line from the mail headers up to end.
 * RU: Возвращает строку темы из почтовых заголовков до end. */
static gchar *mail_subject(const gchar *start, const gchar *end)
{
	const gchar *subject = g_strstr_len(start, end - start, "\nSubject: ");
	if (!subject)
		return NULL;
	subject += 10;
	const gchar *newline = memchr(subject, '\n', end - subject);
	gchar *value = g_strndup(subject, newline ? newline - subject : end - subject);
	if (g_str_has_prefix(value, "[PATCH"))
	{
		gchar *close = strchr(value, ']');
		if (close)
		{
			gchar *title = g_strdup(close + 1);
			g_free(value);
			value = title;
		}
	}
	return g_strstrip(value);
}

/* EN: Import a text patch series from filename into a detached checkout, creating one revision per mail.
 * RU: Импортирует текстовую серию filename в отдельную копию, создавая версию на каждое письмо. */
int insight_version_mail_import(git_repository *repo, const gchar *filename)
{
	gchar *text = NULL;
	gsize size = 0;
	if (!g_file_get_contents(filename, &text, &size, NULL) || size > 8 * 1024 * 1024)
	{
		g_free(text);
		return -1;
	}
	int status = -1;
	guint count = 0;
	for (const gchar *mail = text; mail && g_str_has_prefix(mail, "From ") && count < 64; count++)
	{
		const gchar *next = strstr(mail + 1, "\nFrom ");
		const gchar *end = next ? next + 1 : text + size;
		const gchar *diff = g_strstr_len(mail, end - mail, "\ndiff --git ");
		gchar *message = diff ? mail_subject(mail, diff) : NULL;
		if (!diff || !message)
		{
			g_free(message);
			status = -1;
			break;
		}
		gchar *part = g_strndup(diff + 1, end - diff - 1);
		gchar *signature = strstr(part, "\n-- \n");
		if (signature)
			signature[1] = 0;
		status = insight_version_apply(repo, part, FALSE);
		g_free(part);
		git_index *index = NULL;
		git_oid tree;
		if (!status)
			status = git_repository_index(&index, repo);
		if (!status)
			status = git_index_write_tree(&tree, index);
		if (!status)
		{
			gchar *tree_id = insight_version_id(&tree);
			gchar *commit = insight_version_commit_tree(repo, g_strstrip(tree_id), "HEAD", message, "HEAD");
			status = commit ? 0 : -1;
			g_free(commit);
			g_free(tree_id);
		}
		git_index_free(index);
		g_free(message);
		if (status || !next)
			break;
		mail = next + 1;
		if (count == 63)
			status = -1;
	}
	g_free(text);
	return status;
}
