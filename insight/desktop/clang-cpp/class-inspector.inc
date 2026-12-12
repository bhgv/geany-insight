/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Inspect one concrete C++ class through Clang declarations, compiler lookup and exact override/friend relationships.
 * RU: Исследует конкретный класс C++ по объявлениям Clang, поиску компилятора и точным связям override/friend. */
namespace {
class ClassInspector {
    clang::ASTUnit &ast;
    clang::ASTContext &context;
    clang::SourceManager &sm;
    GCancellable *cancel;
    std::vector<clang::CXXRecordDecl *> candidates, ancestry;
    std::set<const clang::Decl *> visited;
    unsigned work = 0;
public:
    InsightClassReport *report = nullptr;

    /* EN: Bind unit/cancel for one AST lifetime; returned report contains only owned strings/snapshots.
     * RU: Связывает unit/cancel на время одного AST; возвращаемый отчёт содержит только собственные строки/снимки. */
    ClassInspector(clang::ASTUnit &unit, GCancellable *cancel) : ast(unit), context(unit.getASTContext()),
        sm(context.getSourceManager()), cancel(cancel)
    {
    }

    /* EN: Return whether bounded declaration traversal can continue under cancellation.
     * RU: Проверяет возможность ограниченного обхода объявлений с учётом отмены. */
    bool active()
    {
        return ++work < 100000 && candidates.size() < 4096 && (!cancel || !g_cancellable_is_cancelled(cancel));
    }

    /* EN: Format decl's diagnostic name with enclosing namespaces and concrete template arguments.
     * RU: Форматирует диагностическое имя decl с пространствами имён и конкретными аргументами шаблона. */
    std::string name(const clang::NamedDecl *decl)
    {
        std::string value;
        llvm::raw_string_ostream stream(value);
        clang::PrintingPolicy policy(context.getLangOpts());
        policy.SuppressTagKeyword = true;
        decl->getNameForDiagnostic(stream, policy, true);
        stream.flush();
        return value;
    }

    /* EN: Collect complete non-system classes in scope up to depth 64, including instantiated class-template specializations.
     * RU: Собирает полные несистемные классы scope до глубины 64, включая инстанцированные специализации шаблонов классов. */
    void collect(clang::DeclContext *scope, unsigned depth)
    {
        if (depth > 64 || !active())
            return;
        for (clang::Decl *decl : scope->decls())
        {
            if (!active())
                return;
            if (!visited.insert(decl).second || sm.isInSystemHeader(decl->getLocation()))
                continue;
            if (auto *record = llvm::dyn_cast<clang::CXXRecordDecl>(decl))
            {
                if (record->isCompleteDefinition() && !record->isImplicit())
                {
                    if (candidates.size() < 4096)
                        candidates.push_back(record);
                    collect(record, depth + 1);
                }
            }
            else if (auto *space = llvm::dyn_cast<clang::NamespaceDecl>(decl))
                collect(space, depth + 1);
            else if (auto *linkage = llvm::dyn_cast<clang::LinkageSpecDecl>(decl))
                collect(linkage, depth + 1);
            else if (auto *templated = llvm::dyn_cast<clang::ClassTemplateDecl>(decl))
            {
                auto *primary = templated->getTemplatedDecl();
                if (primary->isCompleteDefinition() && candidates.size() < 4096)
                    candidates.push_back(primary);
                for (auto *specialization : templated->specializations())
                    if (specialization->isCompleteDefinition() && candidates.size() < 4096)
                        candidates.push_back(specialization);
            }
        }
    }

    /* EN: Return whether range contains the main-file caret; width receives its byte extent when valid.
     * RU: Проверяет включение курсора caret главного файла в range; width получает байтовую длину при успехе. */
    bool contains(clang::SourceRange range, guint caret, unsigned &width)
    {
        auto begin = sm.getExpansionLoc(range.getBegin());
        auto end = sm.getExpansionLoc(range.getEnd());
        if (begin.isInvalid() || end.isInvalid() || !sm.isWrittenInMainFile(begin) || !sm.isWrittenInMainFile(end))
            return false;
        unsigned first = sm.getFileOffset(begin);
        unsigned last = sm.getFileOffset(end) + clang::Lexer::MeasureTokenLength(end, sm, context.getLangOpts());
        width = last >= first ? last - first : 0;
        return first <= caret && caret <= last;
    }

    /* EN: Select one exact qualified/simple query or the closest enclosing class/method at caret; ambiguity returns NULL.
     * RU: Выбирает точный квалифицированный/простой query либо ближайший класс/метод у caret; неоднозначность даёт NULL. */
    clang::CXXRecordDecl *select(const gchar *query, guint caret)
    {
        while (query && g_str_has_prefix(query, "::"))
            query += 2;
        clang::CXXRecordDecl *chosen = nullptr;
        unsigned smallest = ~0u;
        std::set<const clang::Decl *> matches;
        for (auto *record : candidates)
        {
            if (query && *query)
            {
                if (name(record) != query && record->getNameAsString() != query)
                    continue;
                matches.insert(record->getCanonicalDecl());
                chosen = record;
            }
            else
            {
                unsigned width = 0;
                if (contains(record->getSourceRange(), caret, width) && width < smallest)
                {
                    chosen = record;
                    smallest = width;
                }
                for (auto *method : record->methods())
                    if (const auto *definition = method->getDefinition())
                        if (contains(definition->getSourceRange(), caret, width) && width < smallest)
                        {
                            chosen = record;
                            smallest = width;
                        }
            }
        }
        return query && *query && matches.size() != 1 ? nullptr : chosen;
    }

    /* EN: Attach location's normalized source token to row; unavailable/oversized/macro locations stay visible but non-navigable.
     * RU: Привязывает нормализованный токен location к row; недоступные/большие/макросные позиции остаются видимыми без перехода. */
    void locate(InsightClassRow *row, clang::SourceLocation location)
    {
        if (location.isInvalid() || location.isMacroID())
        {
            report->partial = TRUE;
            return;
        }
        auto at = sm.getSpellingLoc(location);
        bool invalid = false;
        llvm::StringRef buffer = sm.getBufferData(sm.getFileID(at), &invalid);
        if (invalid || buffer.size() > 1024u * 1024u || buffer.find('\0') != llvm::StringRef::npos)
        {
            report->partial = TRUE;
            return;
        }
        std::string text = buffer.str();
        unsigned begin = sm.getFileOffset(at);
        unsigned size = clang::Lexer::MeasureTokenLength(at, sm, context.getLangOpts());
        if (text.size() >= 3 && !std::memcmp(text.data(), "\xef\xbb\xbf", 3))
        {
            text.erase(0, 3);
            begin = begin >= 3 ? begin - 3 : 0;
        }
        gchar *path = insight_canonicalize_filename(sm.getFilename(at).str().c_str(), nullptr);
        insight_class_report_locate(report, row, path, text.c_str(), begin, begin + size, sm.getSpellingLineNumber(at));
        g_free(path);
    }

    /* EN: Capture member's declaration identity and location in row, preferring definition when present.
     * RU: Сохраняет в row идентичность и положение member, выбирая definition при наличии. */
    void locate_member(InsightClassRow *row, const clang::NamedDecl *member, const clang::NamedDecl *definition)
    {
        if ((llvm::isa<clang::VarDecl>(member) || llvm::isa<clang::CXXMethodDecl>(member)) &&
            member->isExternallyVisible())
        {
            llvm::SmallString<160> identity;
            if (!clang::index::generateUSRForDecl(member->getCanonicalDecl(), identity))
                row->definition_usr = g_strndup(identity.data(), identity.size());
        }
        row->has_definition = definition != nullptr;
        locate(row, definition ? definition->getLocation() : member->getLocation());
    }

    /* EN: Return the declared access label for access; inheritance access remains an independently displayed base-edge property.
     * RU: Возвращает метку объявленного доступа access; доступ наследования показывается отдельно как свойство ребра базы. */
    const char *access(clang::AccessSpecifier access)
    {
        return access == clang::AS_private ? "private" : access == clang::AS_protected ? "protected" : "public";
    }

    /* EN: Append record under parent with edge details; path identities stop cycles and retain repeated diamond paths honestly.
     * RU: Добавляет record под parent с описанием edge; идентичности path останавливают циклы и сохраняют повторные пути ромба. */
    void bases(clang::CXXRecordDecl *record, gint parent, const std::string &edge,
        std::set<const clang::Decl *> path, unsigned depth)
    {
        if (!active() || depth > 32 || report->bases->len >= 2000)
        {
            report->partial = TRUE;
            return;
        }
        record = record->getDefinition();
        if (!record)
        {
            report->partial = TRUE;
            return;
        }
        auto *row = insight_class_row_new(name(record).c_str(), "", edge.c_str(), parent < 0 ? "Selected class" : "Base class");
        row->parent = parent;
        gint index = report->bases->len;
        g_ptr_array_add(report->bases, row);
        locate(row, record->getLocation());
        if (!path.insert(record->getCanonicalDecl()).second)
        {
            report->partial = TRUE;
            return;
        }
        if (std::find(ancestry.begin(), ancestry.end(), record) == ancestry.end())
            ancestry.push_back(record);
        for (const auto &base : record->bases())
        {
            auto *target = base.getType()->getAsCXXRecordDecl();
            std::string description = access(base.getAccessSpecifier());
            if (base.isVirtual())
                description += " virtual";
            if (target && target->getDefinition())
                bases(target, index, description, path, depth + 1);
            else
                report->partial = TRUE;
        }
    }

#include "class-methods.inc"
#include "class-data-members.inc"
};
}

/* EN: Inspect name/caret in path/text with sanitized root/resources/overlays; cancel/error discards all AST state and publishes no partial success.
 * RU: Исследует name/caret в path/text с безопасными root/resources/overlays; cancel/error уничтожает AST и не публикует частичный успех. */
extern "C" InsightClassReport *insight_clang_cpp_class_report(const gchar *path, const gchar *text, const gchar *root,
    const gchar *resources, GHashTable *overlays, const gchar *name, guint caret, GCancellable *cancel, GError **error)
{
    if (!path || !text || std::strlen(text) > 1024u * 1024u || !g_utf8_validate(text, -1, nullptr))
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Class inspector requires a named UTF-8 source up to 1 MiB");
        return nullptr;
    }
    if (cancel && g_cancellable_set_error_if_cancelled(cancel, error))
        return nullptr;
    std::map<std::string, std::string> configurations;
    if (root)
        for (const auto *relative : {"compile_commands.json", "build/compile_commands.json"})
        {
            gchar *dependency = g_build_filename(root, relative, nullptr);
            configurations.emplace(dependency, file_stamp(dependency));
            g_free(dependency);
        }
    InsightClangResult settings = {};
    auto flags = flags_for(path, root, resources, &settings);
    bool ambiguous = settings.ambiguous_command;
    g_free(settings.command_source);
    g_free(settings.parse_language);
    flags.emplace_back("-Xclang");
    flags.emplace_back("-detailed-preprocessing-record");
    const gchar *dot = std::strrchr(path, '.');
    if (dot && !g_ascii_strcasecmp(dot, ".inc"))
    {
        flags.emplace_back("-x");
        flags.emplace_back("c++");
    }
    auto captured = mappings(path, overlays);
    Diagnostics diagnostics;
    auto ast = clang::tooling::buildASTFromCodeWithArgs(text, flags, path, "clang-tool",
        std::make_shared<clang::PCHContainerOperations>(), clang::tooling::getClangStripDependencyFileAdjuster(), captured, &diagnostics);
    if (!ast || diagnostics.errors || ambiguous || !ast->getASTContext().getLangOpts().CPlusPlus || !ast->hasSema())
    {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Class inspection needs complete C++ analysis. Check compile_commands.json.\n%s", diagnostics.text.c_str());
        return nullptr;
    }
    ClassInspector inspector(*ast, cancel);
    inspector.collect(ast->getASTContext().getTranslationUnitDecl(), 0);
    auto *record = inspector.select(name, caret);
    if (!record || record->getTypeForDecl()->isDependentType() || !inspector.active())
    {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
            "Enter one unambiguous concrete C++ class name, or put the caret inside its class/method definition");
        return nullptr;
    }
    inspector.report = insight_class_report_new(inspector.name(record).c_str(), "C++ / Clang");
    inspector.bases(record, -1, "", {}, 0);
    inspector.members(record);
    inspector.data_members(record);
    inspector.friendships();
    if (diagnostics.errors)
    {
        insight_class_report_free(inspector.report);
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Compiler member lookup is incomplete.\n%s", diagnostics.text.c_str());
        return nullptr;
    }
    if (auto *preprocessing = ast->getPreprocessor().getPreprocessingRecord())
        for (auto *entity : *preprocessing)
            if (auto *include = llvm::dyn_cast<clang::InclusionDirective>(entity))
                if (auto file = include->getFile())
                    insight_class_report_depend(inspector.report, file->getName().str().c_str());
    for (const auto &dependency : configurations)
        g_hash_table_insert(inspector.report->dependencies, g_strdup(dependency.first.c_str()), g_strdup(dependency.second.c_str()));
    if (cancel && g_cancellable_set_error_if_cancelled(cancel, error))
    {
        insight_class_report_free(inspector.report);
        return nullptr;
    }
    inspector.report->notice = g_strdup("Clang class lookup; declared access and base paths are shown separately. Friendship belongs only to its granting class.");
    return inspector.report;
}
