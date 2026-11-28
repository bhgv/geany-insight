/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Build and validate immutable compiler-bound rename batches; applying editor changes belongs to the GUI layer.
 * RU: Строит и проверяет неизменяемые пакеты переименования по привязкам компилятора; правки редактора выполняет GUI-слой. */
#ifndef INSIGHT_SEMANTIC_RENAME_H
#define INSIGHT_SEMANTIC_RENAME_H
#include "clang_backend.h"
#include "replace_files.h"
typedef struct {
    gchar *path, *before, *after, *include_language;
    guint id;
    gboolean readonly;
    InsightReplacePlan *plan;
    InsightClangResult *analysis;
} InsightRenameFile;
typedef struct {
    gchar *origin, *new_name, *old_name, *usr, *root, *resources;
    guint offset, hits, affected;
    GPtrArray *files;
    GHashTable *dependencies;
} InsightRenameBatch;
InsightRenameBatch *insight_rename_batch_new(const gchar *, guint, const gchar *, const gchar *, const gchar *);
gboolean insight_rename_batch_add(InsightRenameBatch *, const gchar *, const gchar *, const gchar *, guint, gboolean, GError **);
gboolean insight_rename_prepare(InsightRenameBatch *, GCancellable *, GError **);
gboolean insight_rename_dependencies_fresh(const InsightRenameBatch *, GError **);
void insight_rename_batch_free(InsightRenameBatch *);
#endif
