/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify rename identifier boundaries, keywords, reserved names and exact UTF-8/XID handling.
 * RU: Проверяет границы имён, ключевые/зарезервированные слова и точную обработку UTF-8/XID. */
#include "../core/rename_name.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* EN: Run identifier validation cases; zero means every valid/invalid boundary matched the expected result.
 * RU: Выполняет проверки имён; ноль означает совпадение всех допустимых/недопустимых границ с ожиданиями. */
int main(void)
{
    const char *valid[] = {"renamed_count", "value2", "_local", "счётчик", "变量", "e\xcc\x81"};
    const char *invalid[] = {"", "2value", "class", "co_await", "_Atomic", "_Private", "__internal", "value__x", "typeof",
        "two words", "scope::name", "a.b", "$gnu", "x()", "\xff", "\xcc\x81name", "😀value"};
    for (size_t n = 0; n < sizeof valid / sizeof valid[0]; n++)
        assert(insight_rename_name_valid(valid[n], strlen(valid[n])));
    for (size_t n = 0; n < sizeof invalid / sizeof invalid[0]; n++)
        assert(!insight_rename_name_valid(invalid[n], strlen(invalid[n])));
    assert(!insight_rename_name_valid(NULL, 1));
    assert(!insight_rename_name_valid("a\0b", 3));
    char long_name[1025];
    memset(long_name, 'a', sizeof long_name);
    assert(insight_rename_name_valid(long_name, 1024));
    assert(!insight_rename_name_valid(long_name, 1025));
    puts("Rename identifiers: UTF-8/XID, keywords, reserved forms and length boundaries passed");
    return 0;
}
