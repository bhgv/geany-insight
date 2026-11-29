/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Reindex immutable Python sources, resolve explicit bases/imports and report static method provenance through complete C3 orders.
 * RU: Переиндексирует неизменяемые исходники Python, разрешает явные базы/импорты и показывает статическое происхождение методов по полному C3. */
#include "class_python.h"
#include "source_mask.h"
#include "../../src/insight-index.h"
#include "../core/class_mro.h"
#include "../core/structure_select.h"
#include <string.h>
typedef struct PyClass PyClass;
typedef struct {
    gchar *name;
    gsize begin, end;
    PyClass *target;
    gboolean object;
} PyBase;
typedef struct {
    const InsightSymbol *symbol;
    gsize start, begin, end, finish;
    gboolean method, decorated, descriptor;
} PyMember;
typedef struct {
    gchar *path, *text, *mask;
    GArray *lines;
    InsightNativeSource native;
} PySource;
struct PyClass {
    const InsightSymbol *symbol;
    PySource *source;
    gchar *scope, *name, *qualified;
    gsize begin, end, body, token;
    guint id;
    GPtrArray *bases, *members;
    GHashTable *bindings;
    gboolean mro_unknown, bindings_unknown, reachable;
};
typedef struct {
    InsightIndex *index;
    GHashTable *sources;
    GPtrArray *classes;
    InsightClassReport *report;
    GCancellable *cancel;
    const gchar *root;
} PyWork;

/* EN: Free base data and its written name; target is borrowed from the enclosing class graph.
 * RU: Освобождает базу data и написанное имя; target заимствован из графа классов. */
static void py_base_free(gpointer data)
{
    PyBase *base = data;
    g_free(base->name);
    g_free(base);
}

/* EN: Release source data, its normalized lexical mask, line offsets and immutable native binding cache.
 * RU: Освобождает исходник data, нормализованную маску, позиции строк и неизменяемый кэш привязок. */
static void py_source_free(gpointer data)
{
    PySource *source = data;
    insight_native_python_bindings_free(source->native.python);
    g_free(source->path);
    g_free(source->text);
    g_free(source->mask);
    g_array_unref(source->lines);
    g_free(source);
}

/* EN: Release class data and owned edges/members; symbol/source/target pointers remain owned by the worker.
 * RU: Освобождает класс data и собственные рёбра/члены; symbol/source/target остаются у работника. */
static void py_class_free(gpointer data)
{
    PyClass *klass = data;
    g_free(klass->scope);
    g_free(klass->name);
    g_free(klass->qualified);
    g_ptr_array_unref(klass->bases);
    g_ptr_array_unref(klass->members);
    g_hash_table_unref(klass->bindings);
    g_free(klass);
}

/* EN: Normalize native scope into owned dotted Python form; NULL produces the module scope.
 * RU: Нормализует native scope в собственную точечную форму Python; NULL даёт область модуля. */
static gchar *py_scope(const gchar *scope)
{
    gchar **parts = g_strsplit(scope ? scope : "", "::", -1);
    gchar *result = g_strjoinv(".", parts);
    g_strfreev(parts);
    return result;
}

/* EN: Return the byte start of one-based line in source, or its length when absent.
 * RU: Возвращает байтовое начало строки line (с единицы) в source либо длину при отсутствии. */
static gsize py_line(PySource *source, gulong line)
{
    return line && line <= source->lines->len ? g_array_index(source->lines, gsize, line - 1) : source->native.length;
}

/* EN: Skip bounded whitespace in source at offset, optionally including physical newlines and escaped continuations.
 * RU: Пропускает ограниченные пробелы source с offset, необязательно включая физические переводы строк и продолжения. */
static gsize py_space(PySource *source, gsize offset, gboolean multiline)
{
    while (offset < source->native.length)
    {
        gchar c = source->mask[offset];
        if (c == ' ' || c == '\t' || (multiline && (c == '\r' || c == '\n')))
            offset++;
        else if (multiline && c == '\\' && offset + 1 < source->native.length &&
            (source->mask[offset + 1] == '\r' || source->mask[offset + 1] == '\n'))
            offset += 2;
        else
            break;
    }
    return offset;
}

/* EN: Return whether byte c can continue a conservative UTF-8 Python name; final native parsing supplies validated declaration names.
 * RU: Проверяет байт c как продолжение консервативного UTF-8 имени Python; проверенные имена объявлений даёт нативный парсер. */
static gboolean py_ident(gchar c)
{
    return g_ascii_isalnum(c) || c == '_' || (guchar)c >= 128;
}

/* EN: Capture and freshly index every absolute path/text in inputs, honoring worker cancel/error and bounded source/class budgets.
 * RU: Захватывает и заново индексирует все абсолютные path/text из inputs с cancel/error работника и пределами исходников/классов. */
static gboolean py_inputs(PyWork *work, GHashTable *inputs, GError **error)
{
    GHashTableIter iter;
    gpointer path, text;
    if (g_hash_table_size(inputs) > 256)
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Class inspection supports up to 256 captured sources");
        return FALSE;
    }
    g_hash_table_iter_init(&iter, inputs);
    while (g_hash_table_iter_next(&iter, &path, &text))
    {
        if (work->cancel && g_cancellable_set_error_if_cancelled(work->cancel, error))
            return FALSE;
        if (!insight_class_report_capture(work->report, path, text, error))
            return FALSE;
        PySource *source = g_new0(PySource, 1);
        source->path = g_strdup(path);
        source->text = g_strdup(text);
        source->mask = insight_source_code_mask(text, strlen(text), INSIGHT_CODE_PYTHON, error);
        source->lines = g_array_new(FALSE, FALSE, sizeof(gsize));
        gsize first = 0;
        g_array_append_val(source->lines, first);
        for (gsize n = 0; source->text[n]; n++)
            if (source->text[n] == '\n')
            {
                first = n + 1;
                g_array_append_val(source->lines, first);
            }
        g_hash_table_insert(work->sources, source->path, source);
        if (!source->mask)
            return FALSE;
        source->native = (InsightNativeSource){source->text, source->mask, strlen(text), NULL};
        gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, error);
        TMSourceFile *file = native ? tm_source_file_new(native, "Python") : NULL;
        g_free(native);
        if (!file || !insight_native_parse(work->index, file, path, text, strlen(text)))
        {
            if (file)
                tm_source_file_free(file);
            if (!error || !*error)
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Cannot index a captured Python source");
            return FALSE;
        }
        tm_source_file_free(file);
    }
    return TRUE;
}

#include "class-python/declarations.inc"
#include "class-python/bases.inc"
#include "class-python/members.inc"
#include "class-python/report.inc"

/* EN: Inspect name/caret at origin from captured inputs/root; cancel/error returns NULL and project Python code is never executed.
 * RU: Исследует name/caret файла origin по захваченным inputs/root; cancel/error даёт NULL, код проекта Python не исполняется. */
InsightClassReport *insight_python_class_report(GHashTable *inputs, const gchar *origin, const gchar *root,
    const gchar *name, guint caret, GCancellable *cancel, GError **error)
{
    PyWork work = {0};
    work.index = insight_index_new();
    work.sources = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, py_source_free);
    work.classes = g_ptr_array_new_with_free_func(py_class_free);
    work.report = insight_class_report_new("", "Python / static C3");
    work.cancel = cancel;
    work.root = root;
    gboolean valid = py_inputs(&work, inputs, error) && py_declarations(&work, error);
    PyClass *selected = valid ? py_select(&work, origin, name, caret, error) : NULL;
    if (selected)
    {
        g_free(work.report->name);
        work.report->name = g_strdup(selected->qualified);
        py_resolve_all(&work);
        GHashTable *path = g_hash_table_new(g_direct_hash, g_direct_equal);
        py_tree(&work, selected, -1, path, 0);
        g_hash_table_unref(path);
        valid = py_report(&work, selected, error);
    }
    else
        valid = FALSE;
    if (cancel && g_cancellable_set_error_if_cancelled(cancel, valid ? error : NULL))
        valid = FALSE;
    g_hash_table_unref(work.sources);
    g_ptr_array_unref(work.classes);
    insight_index_free(work.index);
    if (!valid)
    {
        insight_class_report_free(work.report);
        return NULL;
    }
    return work.report;
}
