/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Declares the asynchronous runner for Playground and native shell tools.
 * RU: Объявляет асинхронный запуск Playground и инструментов оболочки. */

#ifndef INSIGHT_PLAYGROUND_RUN_H
#define INSIGHT_PLAYGROUND_RUN_H

#include <gio/gio.h>

typedef struct InsightPlaygroundRun InsightPlaygroundRun;
typedef void (*InsightPlaygroundLocation)(guint line, gpointer data);
typedef void (*InsightPlaygroundInput)(const gchar *error, gpointer data);
typedef void (*InsightShellRange)(guint start, guint end, gpointer data);
typedef void (*InsightShellVariable)(const gchar *value, gboolean truncated, gboolean failed, gpointer data);

typedef enum
{
	INSIGHT_PLAYGROUND_NONE,
	INSIGHT_PLAYGROUND_SWIFT,
	INSIGHT_PLAYGROUND_LUA,
	INSIGHT_PLAYGROUND_PYTHON,
	INSIGHT_SCRIPT_BASH,
	INSIGHT_SCRIPT_ASH,
	INSIGHT_SCRIPT_JAVA
} InsightPlaygroundLanguage;

typedef struct
{
	InsightPlaygroundLanguage language;
	const gchar *filename;
	const gchar *directory;
	const gchar *tools_directory;
	gboolean python_expressions;
	gboolean selection;
	InsightPlaygroundLocation location;
	InsightPlaygroundInput input_changed;
	gboolean shell_check;
	InsightPlaygroundLocation paused;
	InsightShellRange shell_range;
	InsightShellVariable shell_variable;
	const gchar *breakpoints;
	const gchar *const *shell_arguments;
	const gchar *java_mode;
} InsightPlaygroundOptions;

typedef enum
{
	INSIGHT_PLAYGROUND_EXITED,
	INSIGHT_PLAYGROUND_INTERRUPTED,
	INSIGHT_PLAYGROUND_STOPPED,
	INSIGHT_PLAYGROUND_OUTPUT_LIMIT,
	INSIGHT_PLAYGROUND_LAUNCH_ERROR,
	INSIGHT_PLAYGROUND_IO_ERROR
} InsightPlaygroundRunResult;

typedef void (*InsightPlaygroundOutput)(const gchar *text, gpointer data);
typedef void (*InsightPlaygroundValue)(guint line, const gchar *name, const gchar *value, gpointer data);
typedef void (*InsightPlaygroundFinished)(InsightPlaygroundRunResult result, gint exit_status,
	const gchar *error, gpointer data);

InsightPlaygroundRun *insight_playground_run_start(const gchar *source, gsize length,
	const InsightPlaygroundOptions *options, InsightPlaygroundOutput output,
	InsightPlaygroundValue value, InsightPlaygroundFinished finished, gpointer data, GError **error);
void insight_playground_run_stop(InsightPlaygroundRun *run);
void insight_playground_run_close(InsightPlaygroundRun *run);
gboolean insight_playground_run_has_input(const InsightPlaygroundRun *run);
gboolean insight_playground_run_can_input(const InsightPlaygroundRun *run);
gboolean insight_playground_run_send(InsightPlaygroundRun *run, const gchar *text);
gboolean insight_playground_run_end_input(InsightPlaygroundRun *run);
gboolean insight_script_resume(InsightPlaygroundRun *run, guint line, gboolean continuous,
	guint target, GError **error);
gboolean insight_script_breakpoints(InsightPlaygroundRun *run, const gchar *lines, GError **error);
gboolean insight_script_inspect(InsightPlaygroundRun *run, guint line, const gchar *name, GError **error);
gboolean insight_java_resume(InsightPlaygroundRun *run, const gchar *step, GError **error);

#endif
