/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Session-only generated project sources.
 * RU: Сгенерированные исходники проекта на время сеанса. */
#ifndef INSIGHT_AI_DRAFTS_H
#define INSIGHT_AI_DRAFTS_H
#include "document.h"
#include "insight-index.h"

gboolean insight_ai_drafts_add(const gchar *root, const GPtrArray *files, const GPtrArray *paths,
	GError **error);
gboolean insight_ai_drafts_exists(const gchar *path);
gboolean insight_ai_drafts_project_has(const gchar *path);
GPtrArray *insight_ai_drafts_project_paths(void);
gchar *insight_ai_drafts_text(const gchar *path);
GeanyDocument *insight_ai_drafts_open(const gchar *path);
GeanyDocument *insight_ai_drafts_document(const gchar *root, const gchar *path, const gchar *text);
gboolean insight_ai_drafts_save_new(GeanyDocument *doc, const gchar *text, gsize length, GError **error);
gboolean insight_ai_drafts_publish(const GPtrArray *paths, GError **error);
gboolean insight_ai_drafts_discard(const GPtrArray *paths, GError **error);
void insight_ai_drafts_manage(void);
void insight_ai_drafts_saved(GeanyDocument *doc);
gboolean insight_ai_drafts_confirm_quit(void);
void insight_ai_drafts_cleanup(void);
gboolean insight_ai_index_text(InsightIndex *index, const gchar *path, TMParserType parser, const gchar *text);
#endif
