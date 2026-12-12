/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Store bounded immutable class-inspection rows and source/dependency guards without retaining AST or editor pointers.
 * RU: Хранит ограниченные неизменяемые строки инспектора и защиты исходников/зависимостей без указателей AST и редактора. */
#include "class_report.h"
#include <string.h>

/* EN: Free owned row data and every copied display/location field.
 * RU: Освобождает собственную строку data и все скопированные поля показа/позиции. */
static void class_row_free(gpointer data)
{
    InsightClassRow *row = data;
    g_free(row->name);
    g_free(row->owner);
    g_free(row->signature);
    g_free(row->state);
    g_free(row->detail);
    g_free(row->path);
    g_free(row->definition_usr);
    g_free(row->definition_owner);
    g_free(row);
}

/* EN: Create an owned report for name/language with empty categories and immutable-source storage.
 * RU: Создаёт собственный отчёт name/language с пустыми категориями и хранилищем неизменяемых исходников. */
InsightClassReport *insight_class_report_new(const gchar *name, const gchar *language)
{
    InsightClassReport *report = g_new0(InsightClassReport, 1);
    report->name = g_strdup(name);
    report->language = g_strdup(language);
    report->bases = g_ptr_array_new_with_free_func(class_row_free);
    report->methods = g_ptr_array_new_with_free_func(class_row_free);
    report->chains = g_ptr_array_new_with_free_func(class_row_free);
    report->friends = g_ptr_array_new_with_free_func(class_row_free);
    report->order = g_ptr_array_new_with_free_func(class_row_free);
    report->data_members = g_ptr_array_new_with_free_func(class_row_free);
    report->sources = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    report->dependencies = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    return report;
}

/* EN: Release report and all owned snapshots/rows; accepts NULL and never writes source files.
 * RU: Освобождает report и все собственные снимки/строки; принимает NULL и не записывает исходники. */
void insight_class_report_free(InsightClassReport *report)
{
    if (!report)
        return;
    g_free(report->name);
    g_free(report->language);
    g_free(report->notice);
    g_ptr_array_unref(report->bases);
    g_ptr_array_unref(report->methods);
    g_ptr_array_unref(report->chains);
    g_ptr_array_unref(report->friends);
    g_ptr_array_unref(report->order);
    g_ptr_array_unref(report->data_members);
    g_hash_table_unref(report->sources);
    g_hash_table_unref(report->dependencies);
    g_free(report);
}

/* EN: Allocate an owned row for name/owner/signature/state; caller attaches it to one report category and supplies optional location/detail.
 * RU: Создаёт собственную строку name/owner/signature/state; вызывающий добавляет её в категорию и задаёт необязательные позицию/detail. */
InsightClassRow *insight_class_row_new(const gchar *name, const gchar *owner, const gchar *signature, const gchar *state)
{
    InsightClassRow *row = g_new0(InsightClassRow, 1);
    row->name = g_strdup(name);
    row->owner = g_strdup(owner);
    row->signature = g_strdup(signature);
    row->state = g_strdup(state);
    row->parent = -1;
    return row;
}

/* EN: Capture NUL-terminated UTF-8 text for absolute path in report; conflicts or 1 MiB/file, 16 MiB total bounds return FALSE/error.
 * RU: Захватывает UTF-8 text с NUL-терминатором для абсолютного path в report; конфликт либо пределы 1 МиБ/файл и 16 МиБ дают FALSE/error. */
gboolean insight_class_report_capture(InsightClassReport *report, const gchar *path, const gchar *text, GError **error)
{
    gsize length = text ? strlen(text) : 0;
    const gchar *previous = path ? g_hash_table_lookup(report->sources, path) : NULL;
    if (previous && text && !strcmp(previous, text))
        return TRUE;
    if (!path || !text || !g_path_is_absolute(path) || !g_utf8_validate(text, length, NULL) || previous ||
        length > 1024u * 1024u || report->bytes + length > 16u * 1024u * 1024u)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Class inspection source snapshots are inconsistent or exceed 1 MiB per file / 16 MiB total");
        return FALSE;
    }
    report->bytes += length;
    g_hash_table_insert(report->sources, g_strdup(path), g_strdup(text));
    return TRUE;
}

/* EN: Attach normalized path/text and exact begin/end/line to row in report; failed bounds mark partial and leave it non-navigable.
 * RU: Привязывает нормализованные path/text и точные begin/end/line к row отчёта report; неверные пределы отмечают неполноту и запрещают переход. */
gboolean insight_class_report_locate(InsightClassReport *report, InsightClassRow *row, const gchar *path,
    const gchar *text, gsize begin, gsize end, guint line)
{
    gsize length = text ? strlen(text) : 0;
    if (begin > end || end > length || !insight_class_report_capture(report, path, text, NULL))
    {
        report->partial = TRUE;
        return FALSE;
    }
    gchar *location = g_strdup(path);
    g_free(row->path);
    row->path = location;
    row->begin = begin;
    row->end = end;
    row->line = line;
    gsize first = begin;
    while (first && text[first - 1] != '\n' && text[first - 1] != '\r')
        first--;
    row->column = (guint)g_utf8_strlen(text + first, begin - first) + 1;
    return TRUE;
}

/* EN: Return an owned native path stamp matching the existing compiler include/config format; missing paths remain explicit.
 * RU: Возвращает собственную метку native path в формате зависимостей/настроек компилятора; отсутствующие пути отмечаются явно. */
static gchar *class_stamp(const gchar *path)
{
    GFile *file = g_file_new_for_path(path);
    GFileInfo *info = g_file_query_info(file, "standard::size,time::modified,time::modified-usec", G_FILE_QUERY_INFO_NONE, NULL, NULL);
    g_object_unref(file);
    if (!info)
        return g_strdup("missing");
    gchar *stamp = g_strdup_printf("%" G_GUINT64_FORMAT ":%" G_GUINT64_FORMAT ":%u", (guint64)g_file_info_get_size(info),
        g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_TIME_MODIFIED),
        g_file_info_get_attribute_uint32(info, G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC));
    g_object_unref(info);
    return stamp;
}

/* EN: Record path's current dependency stamp in report; more than 4096 paths marks incomplete coverage.
 * RU: Записывает текущую метку зависимости path в report; более 4096 путей отмечают неполное покрытие. */
void insight_class_report_depend(InsightClassReport *report, const gchar *path)
{
    if (g_hash_table_size(report->dependencies) >= 4096 && !g_hash_table_contains(report->dependencies, path))
        report->partial = TRUE;
    else
        g_hash_table_replace(report->dependencies, g_strdup(path), class_stamp(path));
}

/* EN: Recheck every captured dependency of report; changed configuration/header stamps return FALSE/error before navigation.
 * RU: Проверяет все зависимости report; изменённые метки настроек/заголовков дают FALSE/error до перехода. */
gboolean insight_class_report_fresh(const InsightClassReport *report, GError **error)
{
    GHashTableIter iter;
    gpointer path, previous;
    g_hash_table_iter_init(&iter, report->dependencies);
    while (g_hash_table_iter_next(&iter, &path, &previous))
    {
        gchar *now = class_stamp(path);
        gboolean same = !strcmp(now, previous);
        g_free(now);
        if (!same)
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "Class inspection dependencies changed. Refresh the inspector.");
            return FALSE;
        }
    }
    return TRUE;
}
