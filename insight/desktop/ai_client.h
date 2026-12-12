/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef INSIGHT_AI_CLIENT_H
#define INSIGHT_AI_CLIENT_H
#include <gio/gio.h>
typedef struct {
	const gchar *endpoint, *model, *key, *question, *context, *code, *history, *location, *attachments;
	gboolean source_files;
	const gchar *workspace;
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
