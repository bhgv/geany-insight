/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Visits type and namespace references without counting calls in unevaluated operands.
 * RU: Обходит ссылки на типы и пространства имён, не считая вызовы в невычисляемых операндах. */

/* EN: Record the namespace or alias named by loc and continue visiting its prefix.
 * RU: Записывает пространство имён или псевдоним из loc и продолжает обход префикса. */
 bool TraverseNestedNameSpecifierLoc(clang::NestedNameSpecifierLoc loc)
 {
  if(loc)
  {
#if CLANG_VERSION_MAJOR >= 23
   if(auto *name=loc.getAsNamespaceAndPrefix().Namespace)
    reference(name,loc.getLocalBeginLoc());
#else
   auto *name=loc.getNestedNameSpecifier();
   if(auto *space=name->getAsNamespace())
    reference(space,loc.getLocalBeginLoc());
   else if(auto *alias=name->getAsNamespaceAlias())
    reference(alias,loc.getLocalBeginLoc());
#endif
  }
  return active() && clang::RecursiveASTVisitor<Calls>::TraverseNestedNameSpecifierLoc(loc);
 }

/* EN: Visit prototype loc. In C++ suppress call edges in its unevaluated expressions.
 * traverse_qualifier preserves the traversal policy of Clang 23 and newer.
 * RU: Обходит прототип loc. В C++ не учитывает вызовы из невычисляемых выражений.
 * traverse_qualifier передаёт режим обхода Clang 23 и новее. */
#if CLANG_VERSION_MAJOR >= 23
 bool TraverseFunctionProtoTypeLoc(clang::FunctionProtoTypeLoc loc, bool traverse_qualifier)
#else
 bool TraverseFunctionProtoTypeLoc(clang::FunctionProtoTypeLoc loc)
#endif
 {
  auto visit=[&] {
#if CLANG_VERSION_MAJOR >= 23
   return clang::RecursiveASTVisitor<Calls>::TraverseFunctionProtoTypeLoc(loc,traverse_qualifier);
#else
   return clang::RecursiveASTVisitor<Calls>::TraverseFunctionProtoTypeLoc(loc);
#endif
  };
  return language.CPlusPlus ? without_calls(visit) : visit();
 }

/* EN: Visit decltype loc without call edges. traverse_qualifier is supplied by Clang 23 and newer.
 * RU: Обходит decltype loc без связей вызова. traverse_qualifier передаёт режим Clang 23 и новее. */
#if CLANG_VERSION_MAJOR >= 23
 bool TraverseDecltypeTypeLoc(clang::DecltypeTypeLoc loc, bool traverse_qualifier)
#else
 bool TraverseDecltypeTypeLoc(clang::DecltypeTypeLoc loc)
#endif
 {
  return without_calls([&] {
#if CLANG_VERSION_MAJOR >= 23
   return clang::RecursiveASTVisitor<Calls>::TraverseDecltypeTypeLoc(loc,traverse_qualifier);
#else
   return clang::RecursiveASTVisitor<Calls>::TraverseDecltypeTypeLoc(loc);
#endif
  });
 }
