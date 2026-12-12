/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Git storage for independent source variants in the private project history.
 * RU: Git-хранилище отдельных вариантов исходника в закрытой истории проекта. */
#ifndef INSIGHT_SOURCE_VARIANT_GIT_H
#define INSIGHT_SOURCE_VARIANT_GIT_H

#include <glib.h>

gchar *insight_variant_git_prefix(const gchar *source);
typedef struct
{
	gchar *ref, *tip;
} InsightVariantBranch;

typedef struct
{
	gchar *commit;
	gint64 time;
} InsightVariantRevision;

GPtrArray *insight_variant_git_list(const gchar *directory, const gchar *prefix);
GHashTable *insight_variant_git_descriptions(const gchar *directory, const gchar *prefix);
gboolean insight_variant_git_describe(const gchar *directory, const gchar *ref, const gchar *description);
GPtrArray *insight_variant_git_revisions(const gchar *directory, const gchar *tip);
gchar *insight_variant_git_commit(const gchar *directory, const gchar *ref, const gchar *parent,
	const gchar *expected, const gchar *text);

#endif
