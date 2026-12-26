/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Inputs and evidence for the automatic project assistant.
 * RU: Настройки и результаты автоматического помощника проекта. */
#ifndef INSIGHT_AI_AUTOMATIC_H
#define INSIGHT_AI_AUTOMATIC_H

#include "../insight/desktop/ai_client.h"
#include <gio/gio.h>
#include <gtk/gtk.h>

enum { INSIGHT_AI_BENCHMARK_SAMPLES = 5, INSIGHT_AI_MAX_OBSERVATIONS = 4 };
enum { STEP_TIMEOUT = -3, STEP_SKIPPED = -2, STEP_STOPPED = -1 };
enum { AUTO_REQUIRE_BUILD = 1, AUTO_REQUIRE_TEST = 2, AUTO_REQUIRE_DEBUG = 4 };
typedef struct _InsightAiControl InsightAiControl;

typedef struct
{
	gchar *id, *root, *cwd;
	gboolean checked_out;
} InsightAiCheckout;

typedef struct
{
	gchar *path, *step, *variable;
	guint line, thread, frame;
} InsightAiObservation;

typedef struct
{
	const gchar *path, *text;
} InsightAiRegression;

typedef struct
{
	gchar *project, *root, *directory, *id, *base;
	gchar *python, *helper, *endpoint, *model, *key, *question, *context, *location, *attachments;
	InsightAiProvider provider;
	gchar *cwd, *build, *test, *test_suite, *benchmark, *executable, *argument_text, *frozen_arguments, *language;
	gchar *debug_helper, *profile_helper, *regression_helper;
	gchar *rules, *rules_file, *fixed_regression_path, *fixed_regression_text;
	gchar **allow_paths, **deny_paths, **input_paths;
	GKeyFile *checkpoint;
	guint minimum_gain, required;
	gboolean regression, profile, independent_candidates;
	InsightAiControl *control;
	gchar **arguments;
	guint attempts, timeout, context_tokens;
} InsightAiAutomatic;

typedef struct
{
	gint build, debug, test, benchmark, regression;
	gint64 samples[INSIGHT_AI_BENCHMARK_SAMPLES], reference[INSIGHT_AI_BENCHMARK_SAMPLES], median, reference_median;
	gchar *profile;
	InsightAiCheckout copy;
	gboolean passed;
	GString *log;
} InsightAiTrial;

gboolean insight_ai_automatic_rule_file(InsightAiAutomatic *job, const gchar *file, GError **error);
gboolean insight_ai_automatic_rules(InsightAiAutomatic *job, GError **error);
gchar *insight_ai_automatic_path_rejection(const InsightAiAutomatic *job, const GPtrArray *sources);
gboolean insight_ai_automatic_restore_recipe(InsightAiAutomatic *job, GKeyFile *record, GError **error);
void insight_ai_automatic_local_recipe(InsightAiAutomatic *job);
void insight_ai_automatic_catalog(GtkWidget *parent, const gchar *project, const gchar *root, const gchar *directory);
void insight_ai_automatic_resume_checkpoint(const gchar *project, const gchar *root,
	const gchar *directory, const gchar *id, GKeyFile *report);

gboolean insight_ai_test_suite_freeze(InsightAiAutomatic *job, GError **error);
gboolean insight_ai_browser_freeze(InsightAiAutomatic *job, const gchar *root, gboolean can_record, GError **error);
void insight_ai_automatic_free(gpointer data);
void insight_ai_automatic_worker(GTask *task, gpointer object, gpointer data, GCancellable *cancel);
void insight_ai_automatic_report(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, const gchar *id);
void insight_ai_automatic_evaluate(const InsightAiAutomatic *job, const gchar *commit, InsightAiTrial *trial,
	const InsightAiRegression *regression, GCancellable *cancel);
void insight_ai_automatic_measure(const InsightAiAutomatic *job, InsightAiTrial *trial,
	const InsightAiTrial *reference, GCancellable *cancel);
gint insight_ai_automatic_regression(const InsightAiAutomatic *job, const InsightAiCheckout *copy,
	const InsightAiRegression *regression, GString *log, GCancellable *cancel);
gchar *insight_ai_automatic_probe(const InsightAiAutomatic *job, const gchar *commit,
	const GPtrArray *observations, GCancellable *cancel);
gchar *insight_ai_automatic_process(const gchar *cwd, const gchar *command, const gchar *const *argv,
	guint timeout, GCancellable *parent, gint *status, gint64 *elapsed);
void insight_ai_automatic_append_log(GString *log, const gchar *phase, gint status, const gchar *output);
void insight_ai_automatic_remove_checkout(const gchar *directory, InsightAiCheckout *copy);
void insight_ai_observation_free(gpointer data);

InsightAiControl *insight_ai_control_new(void);
void insight_ai_control_free(InsightAiControl *control);
void insight_ai_control_event(InsightAiControl *control, const gchar *event, const gchar *detail);
gchar *insight_ai_control_snapshot(InsightAiControl *control, gchar **commit, gboolean *waiting, gboolean *paused);
void insight_ai_control_pause(InsightAiControl *control, gboolean pause);
gboolean insight_ai_control_checkpoint(InsightAiControl *control, const gchar *commit, GCancellable *cancel);

void insight_ai_automatic_bisect(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, GKeyFile *record, const gchar *suggested);
void insight_ai_automatic_resume_recipe(const gchar *project, const gchar *root,
	const gchar *commit, GKeyFile *record, const gchar *evidence);
void insight_ai_automatic_resume(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *commit, const gchar *question);

#endif
