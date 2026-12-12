/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Snapshots shared by experiment merge review, disk writes and Git restore points.
 * RU: Снимки для просмотра слияния, записи на диск и точек восстановления Git. */
#ifndef INSIGHT_EXPERIMENT_TRANSFER_DATA_H
#define INSIGHT_EXPERIMENT_TRANSFER_DATA_H
#include <gio/gio.h>
#include <gtk/gtk.h>

enum { TRANSFER_LIMIT = 128, TRANSFER_FILE_LIMIT = 1024 * 1024 };

typedef struct
{
	gchar *text, *etag;
	guint mode;
} TransferVersion;

typedef struct
{
	gchar *relative;
	TransferVersion before, after;
} TransferFile;

typedef struct
{
	gchar kind;
	TransferFile *primary, *destination;
	gboolean enabled, conflict, unavailable;
} TransferChange;

void insight_transfer_version_clear(TransferVersion *version);
void insight_transfer_file_free(gpointer data);
gboolean insight_transfer_read(const gchar *root, const gchar *relative, TransferVersion *version, GError **error);
void insight_transfer_change_free(gpointer data);
gchar *insight_transfer_merge_text(const gchar *directory, const gchar *ours, const gchar *base,
	const gchar *theirs, gboolean *conflict);
GPtrArray *insight_transfer_plan(const gchar *directory, const gchar *root, const gchar *base, const gchar *tip);
gboolean insight_transfer_files(const gchar *root, GPtrArray *files, gboolean restore, GError **error);
gboolean insight_transfer_files_background(const gchar *root, GPtrArray *files, gboolean restore, GError **error);
gchar *insight_transfer_save(const gchar *directory, const gchar *base, const gchar *tip, GPtrArray *files);
GPtrArray *insight_transfer_load(const gchar *directory, const gchar *commit);
GPtrArray *insight_transfer_selection(GPtrArray *plan);
GFile *insight_transfer_stage_ai(const gchar *project, const gchar *root, const gchar *request,
	const GPtrArray *files, GError **error);
gboolean insight_transfer_review(GtkWidget *parent, const gchar *project, const gchar *root,
	const gchar *directory, const gchar *title, const gchar *summary, const gchar *base, const gchar *tip,
	const gchar *experiment, GPtrArray *plan);
void insight_transfer_publish(GPtrArray *files, const gchar *root, gboolean restore);
#endif
