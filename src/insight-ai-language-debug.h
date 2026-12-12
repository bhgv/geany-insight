/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Manually inspect saved Swift and Node revisions and transfer observations to the project assistant.
 * RU: Ручной осмотр сохранённых версий Swift и Node и передача наблюдений помощнику проекта. */
#ifndef INSIGHT_AI_LANGUAGE_DEBUG_H
#define INSIGHT_AI_LANGUAGE_DEBUG_H
#include "insight-ai-automatic.h"

GKeyFile *insight_ai_language_settings(const InsightAiAutomatic *job);
gboolean insight_ai_language_relative(const gchar *path, gboolean allow_empty);
const gchar *insight_ai_language_backend(const gchar *path);
gchar *insight_ai_language_entry(const gchar *directory, const gchar *commit, const gchar *base);
void insight_ai_language_debug(GtkWidget *parent, const gchar *directory, const gchar *commit,
	const gchar *entry, const gchar *build, const gchar *cwd, const InsightAiAutomatic *running);
void insight_ai_language_reply(GtkWidget *parent, const gchar *directory, const gchar *commit,
	const gchar *entry, const gchar *output, const InsightAiAutomatic *job);
void insight_ai_debug_source_show(GtkWindow *parent, const gchar *directory, const gchar *commit,
	const gchar *path, guint line);
GtkWidget *insight_ai_debug_sources(GtkWindow *parent, const gchar *directory);
void insight_ai_debug_sources_update(GtkWidget *bar, const gchar *commit, const gchar *output);
#endif
