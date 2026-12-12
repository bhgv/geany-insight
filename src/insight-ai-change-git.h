/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Private Git object storage for applied AI history.
 * RU: Закрытое Git-хранилище для истории применённых правок ИИ. */
#ifndef INSIGHT_AI_CHANGE_GIT_H
#define INSIGHT_AI_CHANGE_GIT_H

#include <gio/gio.h>

GSubprocess *insight_private_git_spawn(const gchar *directory, const gchar *const *args, GSubprocessFlags flags);
GSubprocess *insight_private_git_worktree(const gchar *directory, const gchar *worktree,
	const gchar *const *args, GSubprocessFlags flags);
gchar *insight_private_git_run(const gchar *directory, const gchar *const *args, const gchar *input);
gboolean insight_private_git_object_id(const gchar *text);
gboolean insight_private_git_ensure(const gchar *directory);

gboolean insight_ai_change_git_store(const gchar *directory, GKeyFile *batch);
gchar *insight_ai_change_git_log(const gchar *directory);
gchar *insight_ai_change_git_show(const gchar *directory, const gchar *commit, const gchar *entry);

#endif
