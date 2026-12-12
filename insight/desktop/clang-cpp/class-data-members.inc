/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Trace C++ fields and static data through Clang's member lookup.
 * RU: Определяет происхождение полей и статических данных через поиск членов Clang. */

    /* EN: Return decl's data declaration, unwrapping using shadows and variable templates.
     * RU: Возвращает объявление данных decl, раскрывая using и шаблоны переменных. */
    static clang::ValueDecl *as_data(clang::NamedDecl *decl)
    {
        decl = decl->getUnderlyingDecl();
        if (auto *templated = llvm::dyn_cast<clang::VarTemplateDecl>(decl))
            decl = templated->getTemplatedDecl();
        if (auto *field = llvm::dyn_cast<clang::FieldDecl>(decl))
            return field;
        if (auto *field = llvm::dyn_cast<clang::IndirectFieldDecl>(decl))
            return field;
        if (auto *variable = llvm::dyn_cast<clang::VarDecl>(decl))
            if (variable->isStaticDataMember())
                return variable;
        return nullptr;
    }

    /* EN: Collect data in record and its bases, preserving exact lookup states and definition locations.
     * RU: Собирает данные record и его предков с точными состояниями поиска и адресами определений. */
    void data_members(clang::CXXRecordDecl *record)
    {
        struct Lookup {
            bool ambiguous = false;
            std::set<const clang::Decl *> candidates;
        };
        std::map<std::string, Lookup> lookups;
        for (auto *owner : ancestry)
            for (auto *decl : owner->decls())
            {
                auto *named = llvm::dyn_cast<clang::NamedDecl>(decl);
                auto *data = named ? as_data(named) : nullptr;
                if (!data || !data->getIdentifier() || data->getDeclContext() != owner ||
                    llvm::isa<clang::UsingShadowDecl>(named))
                    continue;
                if (!active() || report->data_members->len >= 4096)
                {
                    report->partial = TRUE;
                    return;
                }
                std::string key = data->getNameAsString();
                auto inserted = lookups.try_emplace(key);
                Lookup &lookup = inserted.first->second;
                if (inserted.second)
                {
                    clang::LookupResult result(ast.getSema(), data->getDeclName(), record->getLocation(),
                        clang::Sema::LookupMemberName);
                    result.suppressDiagnostics();
                    ast.getSema().LookupQualifiedName(result, record);
                    lookup.ambiguous = result.isAmbiguous();
                    for (auto *candidate : result)
                        if (auto *target = as_data(candidate))
                            lookup.candidates.insert(target->getCanonicalDecl());
                }
                auto *variable = llvm::dyn_cast<clang::VarDecl>(data);
                bool selected = lookup.candidates.count(data->getCanonicalDecl()) != 0;
                bool ambiguous = lookup.ambiguous;
                if (selected && !variable && owner != record)
                {
                    clang::CXXBasePaths paths;
                    if (record->isDerivedFrom(owner, paths))
                        ambiguous |= paths.isAmbiguous(context.getCanonicalType(context.getRecordType(owner)));
                }
                const char *state = ambiguous ? "Ambiguous lookup" : !selected ? "Hidden by name" :
                    owner == record ? "Own data member" : "Inherited lookup candidate";
                std::string type = std::string(access(data->getAccess())) + " " + data->getType().getAsString();
                auto *row = insight_class_row_new(key.c_str(), name(owner).c_str(), type.c_str(), state);
                const auto *definition = variable ? variable->getDefinition() : nullptr;
                if (variable && variable->isExternallyVisible())
                {
                    llvm::SmallString<160> identity;
                    if (!clang::index::generateUSRForDecl(variable->getCanonicalDecl(), identity))
                        row->definition_usr = g_strndup(identity.data(), identity.size());
                }
                row->static_definition = definition != nullptr;
                row->detail = g_strdup(variable ? (definition ? "Static definition" : "Static declaration only") :
                    "Instance field");
                locate(row, definition ? definition->getLocation() : data->getLocation());
                g_ptr_array_add(report->data_members, row);
            }
    }
