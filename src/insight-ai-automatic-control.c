/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Share the automatic assistant's checkpoint and progress safely between its worker and console.
 * RU: Синхронизирует контрольную точку и ход автоматического помощника между потоком и консолью. */
#include "geany.h"
#include "insight-ai-automatic.h"
#include "insight-i18n.h"
#include <string.h>

enum { JOURNAL_LIMIT = 48 * 1024 };

struct _InsightAiControl
{
	GMutex lock;
	GCond wake;
	GString *journal;
	gchar *commit;
	gboolean pause_requested, paused;
};

/* EN: Create an owned controller for a run.
 * RU: Создаёт контроллер запуска. */
InsightAiControl *insight_ai_control_new(void)
{
	InsightAiControl *control = g_new0(InsightAiControl, 1);
	g_mutex_init(&control->lock);
	g_cond_init(&control->wake);
	control->journal = g_string_new(NULL);
	return control;
}

/* EN: Release control after its worker and UI have detached.
 * RU: Освобождает control после отключения потока и интерфейса. */
void insight_ai_control_free(InsightAiControl *control)
{
	g_string_free(control->journal, TRUE);
	g_free(control->commit);
	g_cond_clear(&control->wake);
	g_mutex_clear(&control->lock);
	g_free(control);
}

/* EN: Append event and optional detail from the worker or editor to control's bounded journal.
 * RU: Добавляет event и необязательные detail из потока или интерфейса в ограниченный журнал control. */
void insight_ai_control_event(InsightAiControl *control, const gchar *event, const gchar *detail)
{
	g_mutex_lock(&control->lock);
	if (control->journal->len < JOURNAL_LIMIT)
	{
		g_string_append(control->journal, insight_tr(event));
		if (detail && *detail)
		{
			const gchar *end = detail + MIN(strlen(detail), (gsize)1200);
			while ((*end & 0xC0) == 0x80)
				end--;
			g_string_append(control->journal, " · ");
			g_string_append_len(control->journal, detail, end - detail);
		}
		g_string_append_c(control->journal, '\n');
	}
	g_mutex_unlock(&control->lock);
}

/* EN: Return control's owned journal and optionally copy its checkpoint and pause state.
 * RU: Возвращает копию журнала control, по выбору копирует контрольную точку и состояние паузы. */
gchar *insight_ai_control_snapshot(InsightAiControl *control, gchar **commit, gboolean *waiting, gboolean *paused)
{
	g_mutex_lock(&control->lock);
	gchar *journal = g_strdup(control->journal->str);
	if (commit)
		*commit = g_strdup(control->commit);
	if (waiting)
		*waiting = control->pause_requested;
	if (paused)
		*paused = control->paused;
	g_mutex_unlock(&control->lock);
	return journal;
}

/* EN: Request a pause or resume for control. Work pauses only at completed step boundaries.
 * RU: Запрашивает паузу или продолжение для control. Работа приостанавливается между этапами. */
void insight_ai_control_pause(InsightAiControl *control, gboolean pause)
{
	g_mutex_lock(&control->lock);
	control->pause_requested = pause;
	g_cond_broadcast(&control->wake);
	g_mutex_unlock(&control->lock);
}

/* EN: Publish commit and wait at a safe checkpoint for control. Return FALSE on cancellation.
 * RU: Публикует commit и ждёт на безопасной контрольной точке control. При отмене возвращает FALSE. */
gboolean insight_ai_control_checkpoint(InsightAiControl *control, const gchar *commit, GCancellable *cancel)
{
	g_mutex_lock(&control->lock);
	if (commit)
	{
		g_free(control->commit);
		control->commit = g_strdup(commit);
	}
	while (control->pause_requested && !g_cancellable_is_cancelled(cancel))
	{
		control->paused = TRUE;
		g_cond_wait_until(&control->wake, &control->lock, g_get_monotonic_time() + 100 * G_TIME_SPAN_MILLISECOND);
	}
	control->paused = FALSE;
	g_mutex_unlock(&control->lock);
	return !g_cancellable_is_cancelled(cancel);
}
