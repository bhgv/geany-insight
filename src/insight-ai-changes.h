/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Durable AI changes in the project database and their read-only comparison view.
 * RU: Сохранённые правки ИИ в базе проекта и их просмотр в режиме сравнения. */
#ifndef INSIGHT_AI_CHANGES_H
#define INSIGHT_AI_CHANGES_H
#include <gio/gio.h>
#include <gtk/gtk.h>

void insight_ai_changes_add(GKeyFile *batch, const gchar *path, const gchar *before,
	const gchar *after, gboolean created);
GFile *insight_ai_changes_stage(const gchar *project, const gchar *request, GKeyFile *batch, GError **error);
void insight_ai_changes_finish(GFile *pending, gboolean applied);
gboolean insight_ai_changes_record(const gchar *path, const gchar *request,
	const gchar *before, const gchar *after, GError **error);
GKeyFile *insight_ai_changes_git_metadata(const gchar *directory, const gchar *commit);
void insight_ai_changes_show(void);
void insight_ai_changes_show_commit(GtkWidget *parent, const gchar *directory, const gchar *commit,
	gint64 timestamp, gint file_index);

gboolean insight_ai_changes_compare_commit(GtkWidget *parent, const gchar *directory, const gchar *commit,
	guint file_index);

#endif
