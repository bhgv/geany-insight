/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Launch editable source variants and comparisons from the project history.
 * RU: Открывает редактируемые варианты и сравнения из истории проекта. */
#ifndef INSIGHT_SOURCE_VARIANTS_H
#define INSIGHT_SOURCE_VARIANTS_H

#include "document.h"

void insight_source_variants_attach(GtkWidget *diff, const gchar *directory, const gchar *path,
	const gchar *before, const gchar *after, const gchar *before_tip, const gchar *after_tip);
void insight_source_variants_from_editor(const gchar *directory, GeanyDocument *doc, gboolean fork);
gboolean insight_source_variant_save(GeanyDocument *doc, gboolean force, gboolean *saved);

#endif
