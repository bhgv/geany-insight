/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Records project saves and membership changes in private Git history.
 * RU: Записывает сохранения и изменения состава проекта в закрытую историю Git. */
#ifndef INSIGHT_PROJECT_GIT_H
#define INSIGHT_PROJECT_GIT_H

#include <glib.h>
#include "../insight/desktop/project_files.h"

void insight_project_git_saved(const gchar *path, const gchar *bytes, gsize length);
gboolean insight_project_version_has_baseline(void);
void insight_project_git_reconcile(const GPtrArray *paths, gboolean complete);
void insight_project_git_membership(const InsightProjectFiles *previous, const InsightProjectFiles *policy,
 const GPtrArray *known,
 const gchar *config, gsize length);
void insight_project_git_transfer(const GPtrArray *files, gboolean restore);
void insight_project_git_flush(void);

#endif
