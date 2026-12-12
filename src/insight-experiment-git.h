/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Private Git branches, worktrees and bounded experiment records.
 * RU: Закрытые ветки Git, рабочие копии и записи экспериментов. */
#ifndef INSIGHT_EXPERIMENT_GIT_H
#define INSIGHT_EXPERIMENT_GIT_H
#include <gio/gio.h>

gchar *insight_experiment_worktree(const gchar *directory, const gchar *id, gboolean run);
gchar *insight_experiment_tip(const gchar *directory, const gchar *id);
gchar *insight_experiment_create_from(const gchar *directory, const gchar *name, const gchar *commit, const gchar *origin);
gchar *insight_experiment_create_at(const gchar *directory, const gchar *name, const gchar *commit);
gchar *insight_experiment_worktree_run(const gchar *directory, const gchar *tree, const gchar *const *args);
gchar *insight_experiment_create(const gchar *directory, const gchar *name);
gboolean insight_experiment_checkout(const gchar *directory, const gchar *id, const gchar *commit);
gboolean insight_experiment_commit(const gchar *directory, const gchar *id);
gboolean insight_experiment_remove_checkout(const gchar *directory, const gchar *id);
GPtrArray *insight_experiment_records(const gchar *directory, const gchar *category);
GKeyFile *insight_experiment_load(const gchar *directory, const gchar *category, const gchar *id);
gboolean insight_experiment_store(const gchar *directory, const gchar *category, const gchar *id, GKeyFile *record);
GPtrArray *insight_experiment_paths(const gchar *directory, const gchar *id, const gchar *peer, gboolean changed_only);
gchar *insight_experiment_source_path(const gchar *root, const gchar *relative, gboolean missing);
gboolean insight_experiment_id_valid(const gchar *id);
#endif
