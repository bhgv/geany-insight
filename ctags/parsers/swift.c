/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Indexes Swift declarations and their type scopes for TagManager.
 * RU: Индексирует объявления Swift и их области типов для TagManager. */

#include "general.h"

#include <ctype.h>
#include <string.h>

#include "entry.h"
#include "parse.h"
#include "read.h"
#include "vstring.h"

#include "swift/lexer.inc"

typedef enum
{
	SWIFT_NONE = -1,
	SWIFT_CLASS,
	SWIFT_STRUCT,
	SWIFT_ENUM,
	SWIFT_PROTOCOL,
	SWIFT_FUNCTION,
	SWIFT_METHOD,
	SWIFT_VARIABLE,
	SWIFT_PROPERTY,
	SWIFT_CASE,
	SWIFT_TYPE_ALIAS,
	SWIFT_MACRO
} SwiftKind;

static kindDefinition swiftKinds[] = {
	{true, 'c', "class", "classes and actors"},
	{true, 's', "struct", "structures"},
	{true, 'g', "enum", "enumerations"},
	{true, 'i', "protocol", "protocols"},
	{true, 'f', "function", "functions"},
	{true, 'm', "method", "methods"},
	{true, 'v', "variable", "global bindings"},
	{true, 'p', "property", "properties"},
	{true, 'e', "case", "enumeration cases"},
	{true, 't', "typealias", "type aliases and associated types"},
	{true, 'M', "macro", "macros"},
};

typedef struct
{
	SwiftKind kind;
	vString *name;
	unsigned int depth;
} SwiftScope;

/* EN: Return whether lexer is on an identifier with a nonempty spelling.
 * RU: Проверяет, указывает ли lexer на идентификатор с непустым именем. */
static bool swiftHasName(const SwiftLexer *lexer)
{
	return (lexer->token == SWIFT_WORD || lexer->token == SWIFT_ESCAPED_WORD) &&
		vStringLength(lexer->text) != 0;
}

/* EN: Test whether lexer holds the unescaped keyword word.
 * RU: Проверяет, содержит ли lexer ключевое слово word без экранирования. */
static bool swiftIsWord(const SwiftLexer *lexer, const char *word)
{
	return lexer->token == SWIFT_WORD && strcmp(vStringValue(lexer->text), word) == 0;
}

/* EN: Emit name at line/position with kind, optional signature and type scope.
 * RU: Создаёт тег name вида kind на line/position с необязательными signature и scope. */
static void swiftTag(const char *name, SwiftKind kind, unsigned long line, MIOPos position,
	const SwiftScope *scope, const vString *signature)
{
	tagEntryInfo entry;
	initTagEntry(&entry, name, kind);
	updateTagLine(&entry, line, position);
	if (scope->name)
	{
		entry.extensionFields.scopeName = vStringValue(scope->name);
		entry.extensionFields.scopeKindIndex = scope->kind;
	}
	if (signature)
		entry.extensionFields.signature = vStringValue(signature);
	makeTagEntry(&entry);
}

/* EN: Skip the paired region beginning at lexer, including its closing token.
 * closer names the closing token. An incomplete region consumes to EOF.
 * RU: Пропускает парную конструкцию от lexer до закрывающей лексемы closer
 * включительно. Незакрытую конструкцию читает до EOF. */
static void swiftSkipPair(SwiftLexer *lexer, int closer)
{
	int opener = lexer->token;
	unsigned int depth = 1;
	swiftNext(lexer);
	while (depth && lexer->token != EOF)
	{
		if (lexer->token == opener)
			depth++;
		else if (lexer->token == closer)
			depth--;
		swiftNext(lexer);
	}
}

/* EN: Capture a callable parameter list at lexer as a single line and advance
 * past it. Return an owned signature or NULL for incomplete/oversized lists.
 * RU: Сохраняет список параметров lexer в одну строку и сдвигается за него.
 * Возвращает выделенную сигнатуру либо NULL для незаконченного или длинного списка. */
static vString *swiftSignature(SwiftLexer *lexer)
{
	vString *signature = vStringNewInit("(");
	lexer->capture = signature;
	unsigned int depth = 1;
	while (depth && lexer->token != EOF)
	{
		swiftNext(lexer);
		if (lexer->token == '(')
			depth++;
		else if (lexer->token == ')')
			depth--;
	}
	lexer->capture = NULL;
	if (!depth)
		swiftNext(lexer);
	if (depth || vStringLength(signature) >= SWIFT_SIGNATURE_LIMIT)
	{
		vStringDelete(signature);
		return NULL;
	}
	return signature;
}

/* EN: Return whether token can occur in an ASCII Swift operator name.
 * RU: Проверяет, может ли token входить в ASCII-имя оператора Swift. */
static bool swiftOperator(int token)
{
	return token > 0 && token < 128 && strchr("/=-+!*%<>&|^~?.", token) != NULL;
}

/* EN: Read a Swift function, initializer, deinitializer or subscript from lexer
 * and tag it under scope. Record a complete parameter list when present.
 * RU: Читает функцию, инициализатор, деинициализатор или индексатор из lexer
 * и создаёт тег в scope. Сохраняет полный список параметров, если он есть. */
static void swiftCallable(SwiftLexer *lexer, const SwiftScope *scope)
{
	bool named = swiftIsWord(lexer, "func");
	bool initializer = swiftIsWord(lexer, "init");
	vString *name = vStringNew();
	if (named)
		swiftNext(lexer);
	unsigned long line = lexer->tokenLine;
	MIOPos position = lexer->tokenPosition;
	if (swiftHasName(lexer))
	{
		vStringCopy(name, lexer->text);
		swiftNext(lexer);
	}
	else if (named)
	{
		while (swiftOperator(lexer->token) && lexer->tokenLine == line)
		{
			vStringPut(name, lexer->token);
			swiftNext(lexer);
		}
	}
	if (initializer && (lexer->token == '?' || lexer->token == '!'))
		swiftNext(lexer);
	if (vStringLength(name) && lexer->token == '<')
		swiftSkipPair(lexer, '>');
	bool hasParameters = lexer->token == '(';
	vString *signature = hasParameters ? swiftSignature(lexer) : NULL;
	if (vStringLength(name) && (hasParameters || strcmp(vStringValue(name), "deinit") == 0))
	{
		SwiftKind kind = scope->name ? SWIFT_METHOD : SWIFT_FUNCTION;
		swiftTag(vStringValue(name), kind, line, position, scope, signature);
	}
	if (signature)
		vStringDelete(signature);
	vStringDelete(name);
}

/* EN: Match the type declaration keyword in lexer to its tag kind, or return
 * SWIFT_NONE. Swift extensions are handled separately from type definitions.
 * RU: Возвращает вид тега по слову объявления типа lexer либо SWIFT_NONE.
 * Расширения Swift обрабатываются отдельно от определений типов. */
static SwiftKind swiftTypeKind(const SwiftLexer *lexer)
{
	if (swiftIsWord(lexer, "class") || swiftIsWord(lexer, "actor"))
		return SWIFT_CLASS;
	if (swiftIsWord(lexer, "struct"))
		return SWIFT_STRUCT;
	if (swiftIsWord(lexer, "enum"))
		return SWIFT_ENUM;
	if (swiftIsWord(lexer, "protocol"))
		return SWIFT_PROTOCOL;
	return SWIFT_NONE;
}

static void swiftDeclarations(SwiftLexer *lexer, const SwiftScope *scope);

/* EN: Read the type or extension in lexer into parent and visit its member
 * declarations. kind == SWIFT_NONE denotes an extension of an existing type.
 * RU: Читает тип или расширение из lexer в parent и обходит объявления членов.
 * kind == SWIFT_NONE обозначает расширение существующего типа. */
static void swiftType(SwiftLexer *lexer, const SwiftScope *parent, SwiftKind kind)
{
	swiftNext(lexer);
	if (!swiftHasName(lexer) || swiftIsWord(lexer, "func") ||
		swiftIsWord(lexer, "var") || swiftIsWord(lexer, "subscript"))
		return;

	SwiftScope scope = {kind == SWIFT_NONE ? SWIFT_STRUCT : kind, vStringNew(), parent->depth + 1};
	if (kind != SWIFT_NONE)
		swiftTag(vStringValue(lexer->text), kind, lexer->tokenLine, lexer->tokenPosition, parent, NULL);
	if (parent->name)
	{
		vStringCopy(scope.name, parent->name);
		vStringPut(scope.name, '.');
	}
	vStringCat(scope.name, lexer->text);
	swiftNext(lexer);
	while (kind == SWIFT_NONE && lexer->token == '.')
	{
		swiftNext(lexer);
		if (!swiftHasName(lexer))
			break;
		vStringPut(scope.name, '.');
		vStringCat(scope.name, lexer->text);
		swiftNext(lexer);
	}
	while (lexer->token != '{' && lexer->token != '}' && lexer->token != ';' && lexer->token != EOF)
	{
		if (swiftTypeKind(lexer) != SWIFT_NONE || swiftIsWord(lexer, "func") ||
			swiftIsWord(lexer, "let") || swiftIsWord(lexer, "var") || swiftIsWord(lexer, "extension"))
			break;
		swiftNext(lexer);
	}
	if (lexer->token == '{')
	{
		if (scope.depth < 128)
		{
			swiftNext(lexer);
			swiftDeclarations(lexer, &scope);
			if (lexer->token == '}')
				swiftNext(lexer);
		}
		else
			swiftSkipPair(lexer, '}');
	}
	vStringDelete(scope.name);
}

/* EN: Tag the simple binding or alias following lexer as kind under scope.
 * RU: Создаёт в scope тег вида kind для простого имени после lexer. */
static void swiftBinding(SwiftLexer *lexer, const SwiftScope *scope, SwiftKind kind)
{
	swiftNext(lexer);
	if (swiftHasName(lexer))
	{
		swiftTag(vStringValue(lexer->text), kind, lexer->tokenLine, lexer->tokenPosition, scope, NULL);
		swiftNext(lexer);
	}
}

/* EN: Tag a comma-separated list of enum cases after lexer under scope.
 * RU: Создаёт в scope теги вариантов перечисления после lexer, разделённых запятыми. */
static void swiftCases(SwiftLexer *lexer, const SwiftScope *scope)
{
	do
	{
		swiftNext(lexer);
		if (!swiftHasName(lexer))
			return;
		unsigned long line = lexer->tokenLine;
		swiftTag(vStringValue(lexer->text), SWIFT_CASE, line, lexer->tokenPosition, scope, NULL);
		swiftNext(lexer);
		if (lexer->token == '(')
			swiftSkipPair(lexer, ')');
		if (lexer->token == '=')
		{
			swiftNext(lexer);
			while (lexer->tokenLine == line && lexer->token != ',' && lexer->token != ';' &&
				lexer->token != '}' && lexer->token != EOF)
				swiftNext(lexer);
		}
	} while (lexer->token == ',');
}

/* EN: Skip the header of a top-level control statement in lexer so pattern
 * bindings in conditions cannot appear as file declarations.
 * RU: Пропускает заголовок оператора верхнего уровня в lexer, чтобы привязки
 * из условий не попадали в объявления файла. */
static void swiftSkipControl(SwiftLexer *lexer)
{
	swiftNext(lexer);
	while (lexer->token != '{' && lexer->token != '}' && lexer->token != ';' && lexer->token != EOF)
	{
		if (lexer->token == '(')
			swiftSkipPair(lexer, ')');
		else if (lexer->token == '[')
			swiftSkipPair(lexer, ']');
		else
			swiftNext(lexer);
	}
}

/* EN: Visit declarations from lexer until the end of scope. Executable bodies,
 * parameter lists and member accesses are skipped to keep local syntax out of tags.
 * RU: Обходит объявления lexer до конца scope. Тела функций, списки параметров
 * и обращения к членам пропускаются, чтобы локальный синтаксис не попадал в теги. */
static void swiftDeclarations(SwiftLexer *lexer, const SwiftScope *scope)
{
	while (lexer->token != EOF)
	{
		SwiftKind type = swiftTypeKind(lexer);
		if (lexer->token == '}' && scope->depth)
			return;
		if (type != SWIFT_NONE || swiftIsWord(lexer, "extension"))
			swiftType(lexer, scope, type);
		else if (swiftIsWord(lexer, "func") || (scope->name && (swiftIsWord(lexer, "init") ||
			swiftIsWord(lexer, "deinit") || swiftIsWord(lexer, "subscript"))))
			swiftCallable(lexer, scope);
		else if (swiftIsWord(lexer, "let") || swiftIsWord(lexer, "var"))
			swiftBinding(lexer, scope, scope->name ? SWIFT_PROPERTY : SWIFT_VARIABLE);
		else if (swiftIsWord(lexer, "typealias") || swiftIsWord(lexer, "associatedtype"))
			swiftBinding(lexer, scope, SWIFT_TYPE_ALIAS);
		else if (swiftIsWord(lexer, "macro"))
			swiftBinding(lexer, scope, SWIFT_MACRO);
		else if (scope->kind == SWIFT_ENUM && swiftIsWord(lexer, "case"))
			swiftCases(lexer, scope);
		else if (!scope->name && swiftIsWord(lexer, "repeat"))
		{
			swiftNext(lexer);
			if (lexer->token == '{')
			{
				swiftSkipPair(lexer, '}');
				if (swiftIsWord(lexer, "while"))
					swiftNext(lexer);
			}
		}
		else if (!scope->name && (swiftIsWord(lexer, "if") || swiftIsWord(lexer, "while") ||
			swiftIsWord(lexer, "guard") || swiftIsWord(lexer, "for") || swiftIsWord(lexer, "switch")))
			swiftSkipControl(lexer);
		else if (lexer->token == '(')
			swiftSkipPair(lexer, ')');
		else if (lexer->token == '[')
			swiftSkipPair(lexer, ']');
		else if (lexer->token == '{')
			swiftSkipPair(lexer, '}');
		else if (lexer->token == '.' || lexer->token == '@')
		{
			swiftNext(lexer);
			if (swiftHasName(lexer))
				swiftNext(lexer);
		}
		else
			swiftNext(lexer);
	}
}

/* EN: Parse one Swift input supplied by ctags, then release its lexer buffer.
 * RU: Разбирает один входной файл Swift от ctags и освобождает буфер лексера. */
static void findSwiftTags(void)
{
	SwiftLexer lexer = {0};
	SwiftScope root = {SWIFT_NONE, NULL, 0};
	lexer.text = vStringNew();
	lexer.next = getcFromInputFile();
	swiftAdvance(&lexer);
	swiftNext(&lexer);
	swiftDeclarations(&lexer, &root);
	vStringDelete(lexer.text);
}

/* EN: Return the ctags definition for Swift input and its supported tag kinds.
 * RU: Возвращает описание парсера ctags для Swift и поддерживаемые виды тегов. */
extern parserDefinition *SwiftParser(void)
{
	static const char *const extensions[] = {"swift", NULL};
	parserDefinition *definition = parserNew("Swift");
	definition->kindTable = swiftKinds;
	definition->kindCount = ARRAY_SIZE(swiftKinds);
	definition->extensions = extensions;
	definition->parser = findSwiftTags;
	return definition;
}
