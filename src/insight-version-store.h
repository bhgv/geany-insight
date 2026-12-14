/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Embedded local version storage and revision snapshots.
 * RU: Встроенное хранилище версий и снимков исходников. */
#ifndef INSIGHT_VERSION_STORE_H
#define INSIGHT_VERSION_STORE_H

#include <gio/gio.h>
#include <git2.h>

typedef struct
{
	git_repository *repo;
	git_index *index;
	git_commit *parent;
	gchar *ref, *message;
	gint64 time;
	gboolean ok;
} InsightVersionSnapshot;

gchar *insight_version_path(const gchar *directory);
git_repository *insight_version_open(const gchar *directory, const gchar *worktree, gboolean create);
gboolean insight_version_object(git_repository *repo, const gchar *expression, git_object **obj);
git_tree *insight_version_tree(git_repository *repo, const gchar *spec);
gchar *insight_version_id(const git_oid *id);
InsightVersionSnapshot insight_version_begin(const gchar *directory, const gchar *ref,
	const gchar *message, gint64 time, gboolean empty, const gchar *parent);
void insight_version_set(InsightVersionSnapshot *state, const gchar *path, GBytes *data, gboolean executable);
void insight_version_stream(InsightVersionSnapshot *state, const gchar *path, GInputStream *input,
	goffset length, gboolean executable);
gboolean insight_version_finish(InsightVersionSnapshot *state);
gboolean insight_version_opt(const gchar *const *args, const gchar *flag);
gint insight_version_compare_strings(gconstpointer a, gconstpointer b);
gchar *insight_version_commit_tree(git_repository *repo, const gchar *tree_spec,
	const gchar *parent, const gchar *message, const gchar *ref);
int insight_version_execute(const gchar *directory, const gchar *worktree, const gchar *const *args,
	const gchar *input, GString *out);
int insight_version_log(git_repository *repo, const gchar *const *args, GString *out);
int insight_version_refs(git_repository *repo, const gchar *const *args, GString *out);
int insight_version_diff(git_repository *repo, const gchar *const *args, GString *output);
int insight_version_merge(const gchar *const *args, GString *output);
int insight_version_worktree_command(git_repository *repo, const gchar *const *args, const gchar *input, GString *output);

GPtrArray *insight_version_external_paths(const gchar *root, GCancellable *cancel, GError **error);
int insight_version_apply(git_repository *repo, const gchar *text, gboolean merge);
int insight_version_mail_import(git_repository *repo, const gchar *filename);

#endif
