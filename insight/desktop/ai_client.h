/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Defines assistant requests and the cancellable transport interface.
 * RU: Описывает запросы помощника и интерфейс транспорта с отменой. */
#ifndef INSIGHT_AI_CLIENT_H
#define INSIGHT_AI_CLIENT_H
#include <gio/gio.h>
/* Keep the first five values compatible with saved provider presets. */
typedef enum {
	INSIGHT_AI_OPENAI,
	INSIGHT_AI_XAI,
	INSIGHT_AI_DEEPSEEK,
	INSIGHT_AI_QWEN,
	INSIGHT_AI_CUSTOM,
	INSIGHT_AI_LM_STUDIO,
	INSIGHT_AI_OLLAMA,
	INSIGHT_AI_STRATA,
	INSIGHT_AI_PROVIDER_COUNT
} InsightAiProvider;
typedef enum { INSIGHT_AI_CHAT, INSIGHT_AI_LIST_MODELS, INSIGHT_AI_TEST_CONNECTION } InsightAiOperation;
typedef struct {
	const gchar *endpoint, *model, *key, *question, *context, *code, *history, *location, *attachments;
	gboolean source_files;
	const gchar *workspace;
	InsightAiProvider provider;
	InsightAiOperation connection_operation;
	gboolean include_editor_help;
} InsightAiRequest;
typedef struct { gchar *name,*mime,*base_sha256;GBytes *data; } InsightAiFile;
void insight_ai_file_free(gpointer);
typedef struct { gchar *explanation,*command,*replacement;gboolean has_replacement;GPtrArray *files; gchar *operation; } InsightAiAnswer;
void insight_ai_answer_free(InsightAiAnswer *);
InsightAiAnswer *insight_ai_request(const gchar *,const gchar *,const InsightAiRequest *,GCancellable *,GError **);
InsightAiAnswer *insight_ai_request_with_probe(const gchar *python, const gchar *helper, const InsightAiRequest *request,
	gboolean probe, GCancellable *cancel, GError **error);
gboolean insight_ai_command_valid(const gchar *);
#endif
