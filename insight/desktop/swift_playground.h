/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Declares the asynchronous Swift Playground runner for the desktop editor.
 * RU: Объявляет асинхронный исполнитель Swift Playground для редактора. */

#ifndef INSIGHT_SWIFT_PLAYGROUND_RUN_H
#define INSIGHT_SWIFT_PLAYGROUND_RUN_H

#include <gio/gio.h>

typedef struct InsightSwiftRun InsightSwiftRun;

typedef enum
{
	INSIGHT_SWIFT_EXITED,
	INSIGHT_SWIFT_INTERRUPTED,
	INSIGHT_SWIFT_STOPPED,
	INSIGHT_SWIFT_OUTPUT_LIMIT,
	INSIGHT_SWIFT_LAUNCH_ERROR,
	INSIGHT_SWIFT_IO_ERROR
} InsightSwiftRunResult;

typedef void (*InsightSwiftOutput)(const gchar *text, gpointer data);
typedef void (*InsightSwiftValue)(guint line, const gchar *name, const gchar *value, gpointer data);
typedef void (*InsightSwiftFinished)(InsightSwiftRunResult result, gint exit_status,
	const gchar *error, gpointer data);

InsightSwiftRun *insight_swift_run_start(const gchar *source, gsize length,
	const gchar *directory, const gchar *logger, InsightSwiftOutput output,
	InsightSwiftValue value, InsightSwiftFinished finished, gpointer data, GError **error);
void insight_swift_run_stop(InsightSwiftRun *run);
void insight_swift_run_close(InsightSwiftRun *run);

#endif
