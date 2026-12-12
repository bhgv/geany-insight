/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Inputs and evidence for the automatic project assistant.
 * RU: Настройки и результаты автоматического помощника проекта. */
#ifndef INSIGHT_AI_AUTOMATIC_H
#define INSIGHT_AI_AUTOMATIC_H

#include <gio/gio.h>
#include <gtk/gtk.h>

enum { INSIGHT_AI_BENCHMARK_SAMPLES = 3 };

typedef struct
{
	gchar *project, *root, *directory, *id, *base;
	gchar *python, *helper, *endpoint, *model, *key, *question, *context, *location, *attachments;
	gchar *cwd, *build, *test, *benchmark, *executable, *argument_text;
	gchar **arguments;
	guint attempts, timeout;
} InsightAiAutomatic;

typedef struct
{
	gint build, debug, test, benchmark;
	gint64 samples[INSIGHT_AI_BENCHMARK_SAMPLES], median;
	gboolean passed;
	GString *log;
} InsightAiTrial;

void insight_ai_automatic_free(gpointer data);
void insight_ai_automatic_worker(GTask *task, gpointer object, gpointer data, GCancellable *cancel);
void insight_ai_automatic_report(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, const gchar *id);
void insight_ai_automatic_evaluate(const InsightAiAutomatic *job, const gchar *commit, InsightAiTrial *trial,
	GCancellable *cancel);
gchar *insight_ai_automatic_probe(const InsightAiAutomatic *job, const gchar *commit, const gchar *path,
	guint line, const gchar *step, GCancellable *cancel);

#endif
