/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Share sanitized Clang invocation setup while keeping explicit rename collection separate from normal analysis/cache contents.
 * RU: Объединяет безопасную настройку вызова Clang, отделяя явный сбор переименований от обычного анализа и кэша. */

/* EN: Parse UTF-8 path/text with root/resources/overlays; optional rename adds exact proof rows and an explicit .inc language.
 * cancel/error stop work; returned result owns all data and never retains the AST or borrowed overlay strings.
 * RU: Разбирает UTF-8 path/text с root/resources/overlays; rename добавляет точные доказательства и явный язык .inc.
 * cancel/error останавливают работу; результат владеет данными и не сохраняет AST/заимствованные строки overlays. */
static InsightClangResult *parse_clang_source(const gchar *path, const gchar *text, const gchar *root,
    const gchar *resources, GHashTable *overlays, const InsightClangRenameOptions *rename,
    GCancellable *cancel, GError **error)
{
    const gchar *dot = path ? std::strrchr(path, '.') : nullptr;
    bool include = rename && dot && !g_ascii_strcasecmp(dot, ".inc") && rename->include_language &&
        (!std::strcmp(rename->include_language, "c") || !std::strcmp(rename->include_language, "c++"));
    if (!path || !text || (!insight_clang_source(path) && !include) ||
        std::strlen(text) > 2u * 1024u * 1024u || !g_utf8_validate(text, -1, nullptr))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Clang requires a C/C++ UTF-8 source up to 2 MiB");
        return nullptr;
    }
    if (cancel && g_cancellable_set_error_if_cancelled(cancel, error))
        return nullptr;
    auto *result = g_new0(InsightClangResult, 1);
    result->symbols = insight_index_new();
    result->relations = insight_index_new();
    result->tokens = g_array_new(FALSE, FALSE, sizeof(InsightClangToken));
    result->attributes = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, nullptr);
    result->digest = g_compute_checksum_for_string(G_CHECKSUM_SHA256, text, -1);
    auto flags = flags_for(path, root, resources, result);
    if (include)
    {
        flags.emplace_back("-x");
        flags.emplace_back(rename->include_language);
    }
    flags.emplace_back("-Xclang");
    flags.emplace_back("-detailed-preprocessing-record");
    Diagnostics diagnostics;
    // EN: Tooling borrows mapped-header buffers until AST destruction; retain the backing strings throughout this scope.
    // RU: Tooling заимствует буферы заголовков до уничтожения AST; строки сохраняются в этой области видимости.
    auto captured = mappings(path, overlays);
    auto ast = clang::tooling::buildASTFromCodeWithArgs(text, flags, path, "clang-tool",
        std::make_shared<clang::PCHContainerOperations>(), clang::tooling::getClangStripDependencyFileAdjuster(),
        captured, &diagnostics);
    result->diagnostics = g_utf8_make_valid(diagnostics.text.c_str(), diagnostics.text.size());
    result->errors = diagnostics.errors;
    if (!ast)
    {
        insight_clang_result_free(result);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Clang could not parse the translation unit");
        return nullptr;
    }
    GArray *empty = g_array_new(FALSE, FALSE, sizeof(InsightSymbol));
    Calls data(ast->getASTContext(), path, text, cancel, empty, result);
    g_array_unref(empty);
    if (!data.TraverseDecl(ast->getASTContext().getTranslationUnitDecl()))
        result->limited = TRUE;
    result->internal_calls = TRUE;
    preprocessing(*ast, data, path, text, result, cancel);
    if (rename && !result->limited)
    {
        RenameRecords records(ast->getASTContext(), path, text, data, *rename, cancel);
        if (!records.TraverseDecl(ast->getASTContext().getTranslationUnitDecl()))
            result->limited = TRUE;
        InsightSymbol proof = {"@renamefile", path, "", "@renamefile", 1, "", "complete", result->digest};
        g_array_append_val(data.rows, proof);
    }
    if (root)
        for (const auto *relative : {"compile_commands.json", "build/compile_commands.json"})
        {
            gchar *name = g_build_filename(root, relative, nullptr);
            gchar *stamp = g_strdup(file_stamp(name).c_str());
            g_ptr_array_add(data.strings, name);
            g_ptr_array_add(data.strings, stamp);
            InsightSymbol row = {name, path, "", "@clanginclude", 1, stamp, "", ""};
            g_array_append_val(data.rows, row);
        }
    InsightSymbol coverage = {"@file", path, "", "@file", 1, "", "", result->digest};
    g_array_append_val(data.rows, coverage);
    InsightSymbol compiler = {"@clangfile", path, "", "@clangfile", 1, "",
        (result->errors || result->ambiguous_command || result->limited) ? "partial" : "complete", result->digest};
    g_array_append_val(data.rows, compiler);
    if (!insight_index_update(result->symbols, path, (InsightSymbol *)data.symbols->data, data.symbols->len) ||
        !insight_index_update(result->relations, path, (InsightSymbol *)data.rows->data, data.rows->len))
        result->limited = TRUE;
    if (cancel && g_cancellable_set_error_if_cancelled(cancel, error))
    {
        insight_clang_result_free(result);
        return nullptr;
    }
    return result;
}

/* EN: Return ordinary compiler analysis of path/text using root/resources/overlays and cancel/error; rename metadata stays absent.
 * RU: Возвращает обычный анализ path/text с root/resources/overlays и cancel/error; метаданные переименования отсутствуют. */
extern "C" InsightClangResult *insight_clang_cpp_parse(const gchar *path, const gchar *text, const gchar *root,
    const gchar *resources, GHashTable *overlays, GCancellable *cancel, GError **error)
{
    return parse_clang_source(path, text, root, resources, overlays, nullptr, cancel, error);
}

/* EN: Return explicit rename proofs for path/text/options under root/resources/overlays; cancel/error publish no usable partial result.
 * RU: Возвращает явные доказательства переименования path/text/options с root/resources/overlays; cancel/error не публикуют пригодный частичный результат. */
extern "C" InsightClangResult *insight_clang_cpp_rename_parse(const gchar *path, const gchar *text, const gchar *root,
    const gchar *resources, GHashTable *overlays, const InsightClangRenameOptions *options, GCancellable *cancel, GError **error)
{
    InsightClangRenameOptions defaults = {};
    return parse_clang_source(path, text, root, resources, overlays, options ? options : &defaults, cancel, error);
}
