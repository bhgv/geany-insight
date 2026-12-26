/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Collect exact identifier bindings for explicit rename analysis, preserving unsupported/macro/external proof blockers.
 * RU: Собирает точные привязки идентификаторов для явного переименования, сохраняя отказы для неподдержанного/макросов/внешних файлов. */
class RenameRecords : public clang::RecursiveASTVisitor<RenameRecords> {
    clang::SourceManager &sm;
    const clang::LangOptions &language;
    Calls &data;
    const gchar *path, *text;
    const InsightClangRenameOptions &options;
    GCancellable *cancel;
    size_t length;
    unsigned visited = 0;
    bool valid = true;
    std::set<std::tuple<unsigned, std::string, std::string>> recorded;

    /* EN: Return owned value stored with data rows until import; value is copied and no AST pointer escapes.
     * RU: Возвращает собственную копию value вместе со строками data до импорта; указатели AST не выходят наружу. */
    const gchar *own(const std::string &value)
    {
        gchar *copy = g_strdup(value.c_str());
        g_ptr_array_add(data.strings, copy);
        return copy;
    }

    /* EN: Return whether bounded work may continue, honoring cancellation and record/visit limits.
     * RU: Проверяет возможность продолжения ограниченной работы с учётом отмены и пределов строк/обхода. */
    bool active()
    {
        return valid && visited <= 500000 && data.rows->len < 200000 &&
            (!cancel || !g_cancellable_is_cancelled(cancel));
    }

    /* EN: Classify decl as a supported plain variable/parameter/field/nonvirtual function; templates and other roles remain blocked.
     * RU: Проверяет decl как обычную переменную/параметр/поле/невиртуальную функцию; шаблоны и остальные роли запрещены. */
    bool supported(const clang::NamedDecl *decl)
    {
        if (decl->getDeclContext()->isDependentContext() ||
            llvm::isa<clang::ClassTemplateSpecializationDecl>(clang::Decl::castFromDeclContext(decl->getDeclContext())))
            return false;
        if (const auto *function = llvm::dyn_cast<clang::FunctionDecl>(decl))
        {
            const auto *method = llvm::dyn_cast<clang::CXXMethodDecl>(function);
            return !function->isMain() && function->getTemplatedKind() == clang::FunctionDecl::TK_NonTemplate &&
                (!method || !method->isVirtual()) && function->getIdentifier();
        }
        if (const auto *variable = llvm::dyn_cast<clang::VarDecl>(decl))
            return !variable->getDescribedVarTemplate() && variable->getTemplateSpecializationKind() == clang::TSK_Undeclared;
        return llvm::isa<clang::FieldDecl>(decl);
    }

    /* EN: Return whether decl supplies an editable definition rather than only an external declaration.
     * RU: Проверяет, содержит ли decl редактируемое определение, а не только внешнее объявление. */
    bool definition(const clang::NamedDecl *decl)
    {
        if (llvm::isa<clang::FieldDecl>(decl) || llvm::isa<clang::ParmVarDecl>(decl))
            return true;
        if (const auto *function = llvm::dyn_cast<clang::FunctionDecl>(decl))
            return function->isThisDeclarationADefinition();
        if (const auto *variable = llvm::dyn_cast<clang::VarDecl>(decl))
            return variable->isThisDeclarationADefinition() != clang::VarDecl::DeclarationOnly;
        return false;
    }

    /* EN: Prefer designator's newer field-declaration accessor; priority selects this overload without version assumptions.
     * RU: Предпочитает новый метод получения объявления поля designator; priority выбирает перегрузку без предположений о версии. */
    template<typename Designator>
    static auto field_declaration(const Designator &designator, int priority) -> decltype(designator.getFieldDecl())
    {
        (void)priority;
        return designator.getFieldDecl();
    }

    /* EN: Fall back to designator's legacy field accessor; priority is an overload tag and the result remains borrowed from the AST.
     * RU: Использует прежний метод получения поля designator; priority — метка перегрузки, результат остаётся заимствованным из AST. */
    template<typename Designator>
    static auto field_declaration(const Designator &designator, long priority) -> decltype(designator.getField())
    {
        (void)priority;
        return designator.getField();
    }

    /* EN: Append one exact/bounded proof for decl at location, marking declaration tokens and noneditable spelling locations explicitly.
     * RU: Добавляет точное ограниченное доказательство decl в location, явно отмечая объявления и нередактируемые позиции написания. */
    void record(const clang::NamedDecl *decl, clang::SourceLocation location, bool declaration)
    {
        if (!active() || !decl || decl->isImplicit() || !decl->getIdentifier() || location.isInvalid())
            return;
        std::string name = decl->getIdentifier()->getName().str();
        auto expansion = sm.getExpansionLoc(location);
        bool main = sm.isWrittenInMainFile(expansion);
        if (!main && (!options.usr || !options.name || name != options.name))
            return;
        llvm::SmallString<128> identity;
        if (clang::index::generateUSRForDecl(decl->getCanonicalDecl(), identity) || identity.empty())
            return;
        std::string usr = identity.str().str();
        if (!main && usr != options.usr)
            return;
        auto declaration_location = sm.getSpellingLoc(decl->getCanonicalDecl()->getLocation());
        std::string declared_file = sm.getFilename(declaration_location).str();
        gchar *canonical = declared_file.empty() ? nullptr : insight_canonicalize_filename(declared_file.c_str(), nullptr);
        declared_file = canonical ? canonical : "";
        g_free(canonical);
        std::string kind = declaration ? (definition(decl) ? "@renamedef" : "@renamedecl") : "@renameref";
        std::string span;
        unsigned line = 1;
        const char *eligibility = supported(decl) ?
            (decl->getDeclContext()->isFileContext() ? "eligible-global" : "eligible") : "unsupported";
        if (!main)
        {
            kind = "@renameoutside";
            auto file = sm.getFilename(expansion).str();
            canonical = file.empty() ? nullptr : insight_canonicalize_filename(file.c_str(), nullptr);
            span = canonical ? canonical : "";
            g_free(canonical);
            unsigned begin = sm.getFileOffset(expansion);
            unsigned size = clang::Lexer::MeasureTokenLength(expansion, sm, language);
            eligibility = own(std::to_string(begin) + ":" + std::to_string(begin + size) + ":1");
            line = sm.getSpellingLineNumber(expansion);
        }
        else
        {
            unsigned begin = sm.getFileOffset(expansion);
            unsigned size = clang::Lexer::MeasureTokenLength(expansion, sm, language);
            if (begin > length || !size || size > length - begin)
                return;
            bool literal = !location.isMacroID() && size == name.size() && !std::memcmp(text + begin, name.data(), size);
            if (!literal)
            {
                kind = "@renameblocked";
                eligibility = "macro or nonliteral spelling";
            }
            if (!recorded.emplace(begin, usr, kind).second)
                return;
            size_t first = begin;
            while (first && text[first - 1] != '\n' && text[first - 1] != '\r')
                first--;
            unsigned column = (unsigned)g_utf8_strlen(text + first, begin - first) + 1;
            span = std::to_string(begin) + ":" + std::to_string(begin + size) + ":" + std::to_string(column);
            line = sm.getSpellingLineNumber(expansion);
        }
        InsightSymbol row = {own(name), path, own(usr), own(kind), line,
            own(span), own(eligibility), own(declared_file)};
        g_array_append_val(data.rows, row);
    }

    /* EN: Preserve an unresolved identifier name/location in the main file so coverage cannot silently omit a same-name token.
     * RU: Сохраняет неразрешённое имя name/location главного файла, чтобы проверка покрытия не пропустила одноимённый токен. */
    void unknown(clang::DeclarationName name, clang::SourceLocation location)
    {
        const auto *identifier = name.getAsIdentifierInfo();
        if (!active() || !identifier || location.isInvalid() || location.isMacroID() || !sm.isWrittenInMainFile(location))
            return;
        std::string word = identifier->getName().str();
        unsigned begin = sm.getFileOffset(location);
        if (begin > length || word.size() > length - begin || std::memcmp(text + begin, word.data(), word.size()))
            return;
        std::string span = std::to_string(begin) + ":" + std::to_string(begin + word.size()) + ":1";
        InsightSymbol row = {own(word), path, "", "@renameunknown", sm.getSpellingLineNumber(location),
            own(span), "unresolved name", ""};
        g_array_append_val(data.rows, row);
    }

public:
    /* EN: Bind context/source path/text, shared output rows, rename options and cancel for this AST's lifetime only.
     * RU: Связывает context, path/text исходника, общие строки output, параметры options и cancel только на время жизни AST. */
    RenameRecords(clang::ASTContext &context, const gchar *path, const gchar *text, Calls &output,
        const InsightClangRenameOptions &options, GCancellable *cancel) :
        sm(context.getSourceManager()), language(context.getLangOpts()), data(output), path(path), text(text),
        options(options), cancel(cancel), length(std::strlen(text))
    {
    }

    /* EN: Include instantiated spellings to detect conflicting identities at one editable token.
     * RU: Включает инстанцированные написания для выявления разных идентичностей у одного редактируемого токена. */
    bool shouldVisitTemplateInstantiations() const
    {
        return true;
    }

    /* EN: Bound stmt visits; stmt is unused and FALSE cancels incomplete metadata publication.
     * RU: Ограничивает посещения stmt; stmt не используется, FALSE запрещает публикацию неполных метаданных. */
    bool VisitStmt(clang::Stmt *stmt)
    {
        (void)stmt;
        visited++;
        return active();
    }

    /* EN: Record a named declaration decl, retaining unsupported roles for completeness checks.
     * RU: Записывает объявление decl, сохраняя неподдержанные роли для проверки полноты. */
    bool VisitNamedDecl(clang::NamedDecl *decl)
    {
        if (!llvm::isa<clang::UsingDecl>(decl) && !llvm::isa<clang::UsingShadowDecl>(decl))
            record(decl, decl->getLocation(), true);
        return active();
    }

    /* EN: Bind using shadow decl's written name to its target, exposing overloaded using tokens as ambiguous.
     * RU: Привязывает имя using-объявления decl к цели, выявляя неоднозначность перегруженного using-токена. */
    bool VisitUsingShadowDecl(clang::UsingShadowDecl *decl)
    {
        record(decl->getTargetDecl(), decl->getLocation(), false);
        return active();
    }

    /* EN: Record the resolved reference expr and continue only while metadata is complete.
     * RU: Записывает разрешённую ссылку expr и продолжает только при полных метаданных. */
    bool VisitDeclRefExpr(clang::DeclRefExpr *expr)
    {
        record(expr->getDecl(), expr->getLocation(), false);
        return active();
    }

    /* EN: Record expr's resolved member token without guessing receiver types.
     * RU: Записывает разрешённый токен члена expr без угадывания типов получателя. */
    bool VisitMemberExpr(clang::MemberExpr *expr)
    {
        record(expr->getMemberDecl(), expr->getMemberLoc(), false);
        return active();
    }

    /* EN: Record initializer's explicit field name and traverse its expression through the standard visitor.
     * RU: Записывает явное имя поля initializer и обходит выражение стандартным посетителем. */
    bool TraverseConstructorInitializer(clang::CXXCtorInitializer *initializer)
    {
        if (initializer->isMemberInitializer())
            record(initializer->getMember(), initializer->getMemberLocation(), false);
        return active() && clang::RecursiveASTVisitor<RenameRecords>::TraverseConstructorInitializer(initializer);
    }

    /* EN: Record explicit C designated fields in expr; array designators carry no identifier.
     * RU: Записывает явные C designator-поля expr; у обозначений массива идентификатора нет. */
    bool VisitDesignatedInitExpr(clang::DesignatedInitExpr *expr)
    {
        for (const auto &designator : expr->designators())
            if (designator.isFieldDesignator())
                record(field_declaration(designator, 0), designator.getFieldLoc(), false);
        return active();
    }

    /* EN: Preserve unresolved lookup expr for conservative same-name coverage checks.
     * RU: Сохраняет неразрешённый поиск expr для консервативной проверки одноимённых токенов. */
    bool VisitUnresolvedLookupExpr(clang::UnresolvedLookupExpr *expr)
    {
        unknown(expr->getName(), expr->getNameLoc());
        return active();
    }

    /* EN: Preserve unresolved member expr rather than inventing a target identity.
     * RU: Сохраняет неразрешённый член expr вместо выдумывания идентичности цели. */
    bool VisitUnresolvedMemberExpr(clang::UnresolvedMemberExpr *expr)
    {
        unknown(expr->getMemberName(), expr->getMemberLoc());
        return active();
    }

    /* EN: Preserve dependent expression expr; unsupported dependent spellings must not disappear from coverage.
     * RU: Сохраняет зависимое выражение expr; неподдержанные зависимые написания не должны исчезать из покрытия. */
    bool VisitDependentScopeDeclRefExpr(clang::DependentScopeDeclRefExpr *expr)
    {
        unknown(expr->getDeclName(), expr->getLocation());
        return active();
    }

    /* EN: Preserve dependent member expr's written identifier for explicit refusal when relevant.
     * RU: Сохраняет написанный идентификатор зависимого члена expr для явного отказа при совпадении. */
    bool VisitCXXDependentScopeMemberExpr(clang::CXXDependentScopeMemberExpr *expr)
    {
        unknown(expr->getMember(), expr->getMemberLoc());
        return active();
    }

    /* EN: Record tag type loc so unrelated same-name types remain distinguishable from variables/fields.
     * RU: Записывает тип loc, чтобы отличать одноимённые типы от переменных/полей. */
    bool VisitTagTypeLoc(clang::TagTypeLoc loc)
    {
        record(loc.getDecl(), loc.getNameLoc(), false);
        return active();
    }

    /* EN: Record typedef loc as an unsupported but known distinct identity.
     * RU: Записывает typedef loc как неподдержанную, но известную отдельную идентичность. */
    bool VisitTypedefTypeLoc(clang::TypedefTypeLoc loc)
    {
        record(loc.getTypePtr()->getDecl(), loc.getNameLoc(), false);
        return active();
    }
};
