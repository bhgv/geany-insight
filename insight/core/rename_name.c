/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Reject malformed/keyword rename identifiers before expensive semantic preview work.
 * RU: Отвергает неверные имена и ключевые слова до дорогого семантического предпросмотра. */
#include "rename_name.h"
#include "identifier.h"
#include <string.h>

/* EN: Validate name/length as one UTF-8 XID identifier up to 1024 bytes, excluding C/C++ keywords and reserved implementation forms.
 * RU: Проверяет name/length как один UTF-8 XID-идентификатор до 1024 байт, исключая ключевые слова C/C++ и зарезервированные формы. */
int insight_rename_name_valid(const char *name, size_t length)
{
    if (!name || !length || length > 1024 || memchr(name, 0, length))
        return 0;
    static const char *words[] = {"alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool",
        "break", "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept", "const",
        "consteval", "constexpr", "constinit", "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype",
        "default", "delete", "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false",
        "float", "for", "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept",
        "not", "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register",
        "reinterpret_cast", "requires", "restrict", "return", "short", "signed", "sizeof", "static", "static_assert",
        "static_cast", "struct", "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef",
        "typeof", "typeof_unqual", "typeid", "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq"};
    for (size_t n = 0; n < sizeof words / sizeof words[0]; n++)
        if (strlen(words[n]) == length && !memcmp(words[n], name, length))
            return 0;
    if (length >= 2 && name[0] == '_' && (name[1] == '_' || (name[1] >= 'A' && name[1] <= 'Z')))
        return 0;
    for (size_t n = 1; n < length; n++)
        if (name[n - 1] == '_' && name[n] == '_')
            return 0;
    for (size_t at = 0; at < length;)
    {
        uint32_t code = 0;
        size_t width = insight_identifier_decode(name, length, at, &code);
        if (!width || !(insight_identifier_flags(code) & (at ? 2 : 1)))
            return 0;
        at += width;
    }
    return 1;
}
