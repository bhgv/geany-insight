/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Own immutable class ancestry, method origins, override/MRO chains, friendship and source snapshots for native inspection.
 * RU: Хранит неизменяемые предки классов, происхождение методов, цепочки override/MRO, дружбу и снимки исходников для инспектора. */
#ifndef INSIGHT_CLASS_REPORT_H
#define INSIGHT_CLASS_REPORT_H
#include <gio/gio.h>
G_BEGIN_DECLS
typedef struct {
    gchar *name, *owner, *signature, *state, *detail, *path, *definition_usr, *definition_owner;
    const gchar *definition_note;
    gint parent;
    guint line, column;
    gsize begin, end;
    gboolean has_definition, project_definition;
} InsightClassRow;
typedef struct {
    gchar *name, *language, *notice;
    GPtrArray *bases, *methods, *chains, *friends, *order, *data_members;
    GHashTable *sources, *dependencies;
    gsize bytes;
    gboolean partial;
} InsightClassReport;
InsightClassReport *insight_class_report_new(const gchar *, const gchar *);
void insight_class_report_free(InsightClassReport *);
InsightClassRow *insight_class_row_new(const gchar *, const gchar *, const gchar *, const gchar *);
gboolean insight_class_report_capture(InsightClassReport *, const gchar *, const gchar *, GError **);
gboolean insight_class_report_locate(InsightClassReport *, InsightClassRow *, const gchar *, const gchar *, gsize, gsize, guint);
void insight_class_report_depend(InsightClassReport *, const gchar *);
gboolean insight_class_report_fresh(const InsightClassReport *, GError **);
InsightClassReport *insight_clang_class_report(const gchar *, const gchar *, const gchar *, const gchar *,
    GHashTable *, const gchar *, guint, GCancellable *, GError **);
G_END_DECLS
#endif
