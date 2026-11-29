/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Inspect captured Python declarations with bundled indexing and static C3, without importing or executing project modules.
 * RU: Исследует захваченные объявления Python встроенным индексатором и статическим C3 без импорта и исполнения модулей проекта. */
#ifndef INSIGHT_CLASS_PYTHON_H
#define INSIGHT_CLASS_PYTHON_H
#include "class_report.h"
InsightClassReport *insight_python_class_report(GHashTable *, const gchar *, const gchar *, const gchar *, guint, GCancellable *, GError **);
#endif
