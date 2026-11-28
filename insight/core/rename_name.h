/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Validate bounded portable C/C++ rename identifiers without GLib, compiler execution or normalization.
 * RU: Проверяет ограниченные переносимые имена C/C++ без GLib, запуска компилятора и нормализации. */
#ifndef INSIGHT_RENAME_NAME_H
#define INSIGHT_RENAME_NAME_H
#include <stddef.h>
int insight_rename_name_valid(const char *, size_t);
#endif
