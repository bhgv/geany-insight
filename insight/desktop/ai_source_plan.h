/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Validates and creates reviewed AI source files.
 * RU: Проверяет и создаёт просмотренные исходники ИИ. */
#ifndef INSIGHT_AI_SOURCE_PLAN_H
#define INSIGHT_AI_SOURCE_PLAN_H

#include "ai_client.h"

gboolean insight_ai_source_component_valid(const gchar *name);
gboolean insight_ai_sources_validate(const GPtrArray *files, GError **error);
GPtrArray *insight_ai_sources_write(GFile *root, const GPtrArray *files,
	const gchar *project_filename, GBytes *project_config, GError **error);
void insight_ai_sources_rollback(const GPtrArray *created);

#endif
