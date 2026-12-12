/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: ClassInspector method lookup, override edges and explicitly granting friendship; included inside its class definition.
 * RU: Поиск методов, рёбра переопределений и явно выдаваемая дружба ClassInspector; включается внутрь определения класса. */

    /* EN: Return whether method actually overrides target through Clang edges within depth 32; no name-based override guesses are used.
     * RU: Проверяет реальное переопределение target методом method по рёбрам Clang до depth 32; совпадение имён не считается override. */
    bool overrides(const clang::CXXMethodDecl *method, const clang::CXXMethodDecl *target, unsigned depth = 0)
    {
        if (depth > 32 || !active())
            return false;
        for (auto *base : method->overridden_methods())
            if (base->getCanonicalDecl() == target->getCanonicalDecl() || overrides(base, target, depth + 1))
                return true;
        return false;
    }

    /* EN: Prefer method's modern pure-virtual accessor; priority is an unused overload-selection tag.
     * RU: Предпочитает новый метод проверки pure virtual для method; priority — неиспользуемая метка перегрузки. */
    template<typename Method>
    static auto pure(const Method *method, int priority) -> decltype(method->isPureVirtual())
    {
        (void)priority;
        return method->isPureVirtual();
    }

    /* EN: Support method's legacy pure-virtual accessor; priority is an unused fallback-selection tag.
     * RU: Поддерживает прежний метод проверки pure virtual для method; priority — неиспользуемая метка резервной перегрузки. */
    template<typename Method>
    static auto pure(const Method *method, long priority) -> decltype(method->isPure())
    {
        (void)priority;
        return method->isPure();
    }

    /* EN: Return a borrowed method underlying decl, including using shadows and method templates; other bindings remain NULL.
     * RU: Возвращает заимствованный метод объявления decl, включая using и шаблоны методов; остальные привязки дают NULL. */
    clang::CXXMethodDecl *as_method(clang::NamedDecl *decl)
    {
        decl = decl->getUnderlyingDecl();
        if (auto *templated = llvm::dyn_cast<clang::FunctionTemplateDecl>(decl))
            decl = templated->getTemplatedDecl();
        return llvm::dyn_cast<clang::CXXMethodDecl>(decl);
    }

    /* EN: Add method's actual overridden targets as chain edges, retaining signatures and source destinations for every overload.
     * RU: Добавляет реальные переопределённые цели method как рёбра цепочки, сохраняя сигнатуры и исходники каждой перегрузки. */
    void override_rows(clang::CXXMethodDecl *method)
    {
        for (auto *base : method->overridden_methods())
        {
            if (report->chains->len >= 4096)
            {
                report->partial = TRUE;
                break;
            }
            std::string owner = name(method->getParent()) + "::" + method->getNameAsString();
            std::string declaring_class = name(base->getParent());
            std::string target = declaring_class + "::" + base->getNameAsString();
            auto *row = insight_class_row_new(target.c_str(), owner.c_str(), base->getType().getAsString().c_str(), "Overrides");
            locate_member(row, base, base->getDefinition());
            if (!row->has_definition && row->definition_usr)
                row->definition_owner = g_strdup(declaring_class.c_str());
            g_ptr_array_add(report->chains, row);
        }
    }

    /* EN: Collect reachable record methods, use compiler member-name lookup, and distinguish inherited/hidden/overridden/ambiguous declarations.
     * RU: Собирает достижимые методы record, использует поиск членов компилятора и различает наследование/скрытие/override/неоднозначность. */
    void members(clang::CXXRecordDecl *record)
    {
        struct Lookup {
            bool ambiguous = false;
            std::set<const clang::CXXMethodDecl *> methods;
        };
        std::map<std::string, Lookup> lookups;
        for (auto *owner : ancestry)
            for (auto *decl : owner->decls())
            {
                auto *named = llvm::dyn_cast<clang::NamedDecl>(decl);
                auto *method = named ? as_method(named) : nullptr;
                if (!method || method->isImplicit() || method->getParent() != owner)
                    continue;
                if (!active() || report->methods->len >= 4096)
                {
                    report->partial = TRUE;
                    return;
                }
                bool special = llvm::isa<clang::CXXConstructorDecl>(method) || llvm::isa<clang::CXXDestructorDecl>(method);
                if (special && owner != record)
                    continue;
                std::string key = method->getNameAsString();
                if (!special && !lookups.count(key))
                {
                    clang::LookupResult result(ast.getSema(), method->getDeclName(), record->getLocation(), clang::Sema::LookupMemberName);
                    result.suppressDiagnostics();
                    ast.getSema().LookupQualifiedName(result, record);
                    Lookup &lookup = lookups[key];
                    lookup.ambiguous = result.isAmbiguous();
                    for (auto *candidate : result)
                        if (auto *target = as_method(candidate))
                            lookup.methods.insert(target->getCanonicalDecl());
                }
                const char *state = "Own method";
                if (special)
                    state = "Own special member";
                else
                {
                    const Lookup &lookup = lookups[key];
                    bool selected = lookup.methods.count(method->getCanonicalDecl());
                    bool overridden = false;
                    for (auto *candidate : lookup.methods)
                        overridden |= overrides(candidate, method);
                    bool ambiguous = lookup.ambiguous;
                    if (owner != record && !method->isStatic())
                    {
                        clang::CXXBasePaths paths;
                        if (record->isDerivedFrom(owner, paths))
                            ambiguous |= paths.isAmbiguous(context.getCanonicalType(context.getRecordType(owner)));
                    }
                    state = ambiguous ? "Ambiguous lookup" : overridden ? "Overridden declaration" :
                        !selected ? "Hidden by name" : owner == record ? "Own method" : "Inherited lookup candidate";
                }
                auto *row = insight_class_row_new(key.c_str(), name(owner).c_str(), method->getType().getAsString().c_str(), state);
                std::string detail = access(method->getAccess());
                if (method->isStatic())
                    detail += " static";
                if (method->isVirtual())
                    detail += " virtual";
                if (pure(method, 0))
                    detail += " pure";
                if (method->hasAttr<clang::FinalAttr>())
                    detail += " final";
                row->detail = g_strdup(detail.c_str());
                locate_member(row, method, method->getDefinition());
                g_ptr_array_add(report->methods, row);
                override_rows(method);
            }
    }

    /* EN: Report friends of each declaring ancestor separately; friendship never becomes an inherited grant on the selected class.
     * RU: Показывает друзей каждого выдающего класса-предка отдельно; дружба не превращается в унаследованное право выбранного класса. */
    void friendships()
    {
        for (auto *owner : ancestry)
            for (auto *friend_decl : owner->friends())
            {
                if (!active() || report->friends->len >= 4096)
                {
                    report->partial = TRUE;
                    return;
                }
                std::string target;
                const char *state = "Friend declaration";
                std::string signature;
                if (auto *decl = friend_decl->getFriendDecl())
                {
                    target = name(decl);
                    if (auto *function = llvm::dyn_cast<clang::FunctionDecl>(decl))
                    {
                        state = "Friend function";
                        signature = function->getType().getAsString();
                    }
                    else
                        state = "Friend template or type";
                }
                else if (auto *type = friend_decl->getFriendType())
                {
                    if (auto *record = type->getType()->getAsCXXRecordDecl())
                    {
                        target = name(record);
                        state = "Friend class";
                    }
                    else
                    {
                        target = type->getType().getAsString();
                        state = "Unresolved friend type";
                        report->partial = TRUE;
                    }
                }
                auto *row = insight_class_row_new(target.c_str(), name(owner).c_str(), signature.c_str(), state);
                row->detail = g_strdup("Grant belongs to this class only; not inherited or transitive");
                locate(row, friend_decl->getLocation());
                g_ptr_array_add(report->friends, row);
            }
    }
