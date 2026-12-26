/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Resolves tag declarations through the installed Clang API.
 * RU: Получает тип объявления тега через API установленного Clang. */

/* EN: Return decl's type without an elaborated keyword or declaration ownership.
 * RU: Возвращает тип decl без ключевого слова и владения объявлением. */
static clang::QualType tag_type(const clang::TagDecl *decl)
{
#if CLANG_VERSION_MAJOR >= 23
 return decl->getASTContext().getTagType(clang::ElaboratedTypeKeyword::None, {}, decl, false);
#else
 return decl->getASTContext().getTypeDeclType(decl);
#endif
}
