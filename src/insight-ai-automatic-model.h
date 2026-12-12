/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Model requests for regression tests and source plans based on recorded debugger evidence.
 * RU: Запросы к модели для регрессионных тестов и правок по данным отладчика. */
#ifndef INSIGHT_AI_AUTOMATIC_MODEL_H
#define INSIGHT_AI_AUTOMATIC_MODEL_H

#include "insight-ai-automatic.h"
#include "../insight/desktop/ai_client.h"

void insight_ai_automatic_excerpt(GString *text, const gchar *value, gsize limit);
gchar *insight_ai_automatic_ask_regression(const InsightAiAutomatic *job, const gchar *root,
	const gchar *id, const gchar *path, const InsightAiTrial *initial, GCancellable *cancel, GError **error);
InsightAiAnswer *insight_ai_automatic_ask_patch(const InsightAiAutomatic *job, const gchar *root, const gchar *id,
	const gchar *commit, const InsightAiTrial *trial, const InsightAiTrial *rejected, const gchar *regression_path,
	GString *evidence, GCancellable *cancel, GError **error);

#endif
