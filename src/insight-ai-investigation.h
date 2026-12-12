/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Reproducible reduction and transfer of automatic experiments in private history.
 * RU: Воспроизводимое сокращение и перенос автоматических экспериментов в закрытой истории. */
#ifndef INSIGHT_AI_INVESTIGATION_H
#define INSIGHT_AI_INVESTIGATION_H
#include "insight-ai-automatic.h"
#include "insight-experiment-transfer-data.h"

typedef enum { INVESTIGATE_SCENARIO, INVESTIGATE_CAUSE, INVESTIGATE_REPAIR,
	INVESTIGATE_TRANSFER, INVESTIGATE_FLAKY, INVESTIGATE_MUTATIONS } InvestigationMode;
typedef enum { INVESTIGATE_BUILD, INVESTIGATE_DEBUG, INVESTIGATE_TEST, INVESTIGATE_REGRESSION } InvestigationPhase;

typedef struct
{
	InsightAiAutomatic *recipe;
	InvestigationMode mode;
	InvestigationPhase phase;
	guint repeats;
	gchar *base, *tip, *id, *branch, *candidate, *scenario, *scenario_case, *environment;
	GPtrArray *files;
	GString *log;
	gboolean success;
} Investigation;

void insight_ai_investigation_show(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, GKeyFile *record, const gchar *base, const gchar *tip, gint phase);
void insight_ai_investigation_worker(GTask *task, gpointer object, gpointer data, GCancellable *cancel);
void insight_ai_investigation_free(gpointer data);
GPtrArray *insight_investigation_fragments(Investigation *job);
gchar *insight_investigation_commit(Investigation *job, const gchar *tree,
	const gchar *base, const GPtrArray *parts, guint64 mask, gboolean merge, GCancellable *cancel);
gboolean insight_investigation_prepare_transfer(Investigation *job, const gchar *working,
	const gchar *tree, const GPtrArray *parts, GCancellable *cancel);
gboolean insight_investigation_transfer(Investigation *job, GError **error);
void insight_ai_assurance_browser(Investigation *job, GCancellable *cancel);
#endif
