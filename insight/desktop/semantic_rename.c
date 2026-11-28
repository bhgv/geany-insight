/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Stage bounded exact-token rename plans, reject incomplete bindings, and reparse the complete proposed workspace before review.
 * RU: Готовит ограниченные планы точных токенов, отвергает неполные привязки и повторно разбирает весь результат до предпросмотра. */
#include "semantic_rename.h"
#include "../core/rename_name.h"
#include "../core/occurrences.h"
#include "source_mask.h"
#include <string.h>

/* EN: Release file data and every owned snapshot/plan/analysis resource.
 * RU: Освобождает данные файла data и все собственные снимки/планы/результаты анализа. */
static void rename_file_free(gpointer data)
{
    InsightRenameFile *file = data;
    g_free(file->path);
    g_free(file->before);
    g_free(file->after);
    g_free(file->include_language);
    insight_replace_plan_free(file->plan);
    insight_clang_result_free(file->analysis);
    g_free(file);
}

/* EN: Create an owned batch for origin/offset/new_name under root/resources; no source is read or modified.
 * RU: Создаёт собственный пакет origin/offset/new_name с root/resources; исходники не читаются и не меняются. */
InsightRenameBatch *insight_rename_batch_new(const gchar *origin, guint offset, const gchar *new_name,
    const gchar *root, const gchar *resources)
{
    InsightRenameBatch *batch = g_new0(InsightRenameBatch, 1);
    batch->origin = g_strdup(origin);
    batch->offset = offset;
    batch->new_name = g_strdup(new_name);
    batch->root = g_strdup(root);
    batch->resources = g_strdup(resources);
    batch->files = g_ptr_array_new_with_free_func(rename_file_free);
    batch->dependencies = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    return batch;
}

/* EN: Free owned batch and its immutable inputs/proofs; accepts NULL and never changes source files.
 * RU: Освобождает собственный batch и неизменяемый вход/доказательства; принимает NULL и не меняет исходники. */
void insight_rename_batch_free(InsightRenameBatch *batch)
{
    if (!batch)
        return;
    g_free(batch->origin);
    g_free(batch->new_name);
    g_free(batch->old_name);
    g_free(batch->usr);
    g_free(batch->root);
    g_free(batch->resources);
    g_ptr_array_unref(batch->files);
    g_hash_table_unref(batch->dependencies);
    g_free(batch);
}

/* EN: Capture path/text/include_language/id/readonly into batch; NULL text is read later, invalid/duplicate/oversized inputs return FALSE/error.
 * RU: Захватывает path/text/include_language/id/readonly в batch; NULL text читается позже, неверный/повторный/большой ввод даёт FALSE/error. */
gboolean insight_rename_batch_add(InsightRenameBatch *batch, const gchar *path, const gchar *text,
    const gchar *include_language, guint id, gboolean readonly, GError **error)
{
    if (!batch || !path || !g_path_is_absolute(path) || batch->files->len >= 256 ||
        (text && (strlen(text) > INSIGHT_REPLACE_FILE_LIMIT || !g_utf8_validate(text, -1, NULL))))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Rename scope requires up to 256 named UTF-8 files, 1 MiB each");
        return FALSE;
    }
    for (guint n = 0; n < batch->files->len; n++)
        if (!strcmp(((InsightRenameFile *)g_ptr_array_index(batch->files, n))->path, path))
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_EXISTS, "Duplicate rename source path");
            return FALSE;
        }
    InsightRenameFile *file = g_new0(InsightRenameFile, 1);
    file->path = g_strdup(path);
    file->before = g_strdup(text);
    file->include_language = g_strdup(include_language);
    file->id = id;
    file->readonly = readonly;
    g_ptr_array_add(batch->files, file);
    return TRUE;
}

/* EN: Return borrowed input file for path in batch, or NULL outside the explicit source scope.
 * RU: Возвращает заимствованный входной файл path из batch либо NULL вне явной области исходников. */
static InsightRenameFile *rename_file(const InsightRenameBatch *batch, const gchar *path)
{
    for (guint n = 0; n < batch->files->len; n++)
    {
        InsightRenameFile *file = g_ptr_array_index(batch->files, n);
        if (!g_strcmp0(file->path, path))
            return file;
    }
    return NULL;
}

/* EN: Return an owned dependency stamp for native path, matching compiler include/config coverage; absent paths use "missing".
 * RU: Возвращает собственную метку native path по формату зависимостей/конфигурации компилятора; отсутствующие пути дают "missing". */
static gchar *rename_dependency_stamp(const gchar *path)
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

/* EN: Recheck all captured compiler/header dependencies in batch; FALSE/error prevents applying stale semantic proofs.
 * RU: Повторно проверяет зависимости компилятора/заголовков batch; FALSE/error запрещает применять устаревшие доказательства. */
gboolean insight_rename_dependencies_fresh(const InsightRenameBatch *batch, GError **error)
{
    GHashTableIter iter;
    gpointer path, previous;
    g_hash_table_iter_init(&iter, batch->dependencies);
    while (g_hash_table_iter_next(&iter, &path, &previous))
    {
        gchar *now = rename_dependency_stamp(path);
        gboolean same = !strcmp(now, previous);
        g_free(now);
        if (!same)
        {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_WRONG_ETAG, "A compiler configuration or header dependency changed. Preview again.");
            return FALSE;
        }
    }
    return TRUE;
}

#include "semantic-rename/bindings.inc"
#include "semantic-rename/prepare.inc"
