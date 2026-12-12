/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Captures project context and applies reviewed source edits to Geany buffers.
 * RU: Собирает контекст проекта и применяет проверенные правки к буферам Geany. */
#ifndef INSIGHT_AI_WORKSPACE_H
#define INSIGHT_AI_WORKSPACE_H

#include "../insight/desktop/ai_client.h"

gchar *insight_ai_workspace_experiment(const gchar *root, const gchar *directory, const gchar *id, GError **error);
gchar *insight_ai_workspace_experiment_disk(const gchar *root, const gchar *directory, const gchar *id, GError **error);
gchar *insight_ai_workspace_capture(const gchar *root, const gchar *origin, GError **error);
gchar *insight_ai_workspace_relative(const gchar *root, const gchar *path);
GPtrArray *insight_ai_workspace_prepare_edits(GFile *root, const GPtrArray *files, GError **error);
guint insight_ai_workspace_apply_edits(const GPtrArray *edits, gboolean save);
gchar *insight_ai_workspace_original(const gchar *root, const InsightAiFile *file);
gchar *insight_ai_diagnostics_anchor(const gchar *text, const gchar *directory,
	const gchar *root, gint *line);

#endif
