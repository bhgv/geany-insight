/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Tokenizes the Swift source used by the declaration parser.
 * RU: Выделяет лексемы Swift для разбора объявлений. */

enum
{
	SWIFT_WORD = 256,
	SWIFT_ESCAPED_WORD,
	SWIFT_LITERAL,
	SWIFT_SIGNATURE_LIMIT = 4096
};

typedef struct
{
	int current;
	int next;
	unsigned long line;
	MIOPos position;
	int token;
	unsigned long tokenLine;
	MIOPos tokenPosition;
	vString *text;
	vString *capture;
} SwiftLexer;

/* EN: Advance lexer by one byte and retain the location of its new current byte.
 * RU: Сдвигает lexer на байт и сохраняет позицию нового текущего байта. */
static void swiftAdvance(SwiftLexer *lexer)
{
	if (lexer->capture && lexer->current != EOF &&
		vStringLength(lexer->capture) < SWIFT_SIGNATURE_LIMIT)
	{
		int byte = lexer->current;
		vStringPut(lexer->capture, byte == '\n' || byte == '\r' ? ' ' : byte);
	}
	lexer->current = lexer->next;
	lexer->line = getInputLineNumber();
	lexer->position = getInputFilePosition();
	lexer->next = getcFromInputFile();
}

/* EN: Return whether byte begins an identifier, including UTF-8 names.
 * RU: Проверяет, начинает ли byte идентификатор, включая имена в UTF-8. */
static bool swiftWordStart(int byte)
{
	return (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') ||
		byte == '_' || byte >= 0x80;
}

/* EN: Return whether byte can continue a Swift identifier.
 * RU: Проверяет, может ли byte продолжать идентификатор Swift. */
static bool swiftWordPart(int byte)
{
	return swiftWordStart(byte) || (byte >= '0' && byte <= '9');
}

/* EN: Skip lexer input to a newline or EOF, leaving the boundary unconsumed.
 * RU: Пропускает ввод lexer до перевода строки или EOF, оставляя границу. */
static void swiftSkipLine(SwiftLexer *lexer)
{
	while (lexer->current != '\n' && lexer->current != EOF)
		swiftAdvance(lexer);
}

/* EN: Consume the current comment in lexer, including nested block comments.
 * Return false without consuming bytes when there is no comment.
 * RU: Поглощает текущий комментарий lexer, включая вложенные блоки.
 * Возвращает false без чтения, если комментария нет. */
static bool swiftSkipComment(SwiftLexer *lexer)
{
	if (lexer->current != '/')
		return false;
	if (lexer->next == '/')
	{
		swiftSkipLine(lexer);
		return true;
	}
	if (lexer->next != '*')
		return false;

	unsigned int depth = 1;
	swiftAdvance(lexer);
	swiftAdvance(lexer);
	while (depth && lexer->current != EOF)
	{
		if (lexer->current == '/' && lexer->next == '*')
		{
			depth++;
			swiftAdvance(lexer);
		}
		else if (lexer->current == '*' && lexer->next == '/')
		{
			depth--;
			swiftAdvance(lexer);
		}
		swiftAdvance(lexer);
	}
	return true;
}

/* EN: Consume up to count copies of byte in lexer and report the number read.
 * RU: Поглощает до count повторов byte в lexer и возвращает их количество. */
static size_t swiftConsume(SwiftLexer *lexer, int byte, size_t count)
{
	size_t consumed = 0;
	while (consumed < count && lexer->current == byte)
	{
		consumed++;
		swiftAdvance(lexer);
	}
	return consumed;
}

static void swiftSkipLiteral(SwiftLexer *lexer, size_t hashes, unsigned int nesting);

/* EN: Skip from the opening parenthesis of an interpolation in lexer to its
 * closing parenthesis. nesting bounds recursion through nested string literals.
 * RU: Пропускает интерполяцию lexer от открывающей скобки до закрывающей.
 * nesting ограничивает рекурсию через вложенные строковые литералы. */
static void swiftSkipInterpolation(SwiftLexer *lexer, unsigned int nesting)
{
	unsigned int parens = 1;
	swiftAdvance(lexer);
	while (parens && lexer->current != EOF)
	{
		if (swiftSkipComment(lexer))
			continue;
		size_t hashes = swiftConsume(lexer, '#', (size_t)-1);
		if (lexer->current == '"' || (hashes && lexer->current == '/'))
		{
			swiftSkipLiteral(lexer, hashes, nesting + 1);
			continue;
		}
		if (lexer->current == '(')
			parens++;
		else if (lexer->current == ')')
			parens--;
		swiftAdvance(lexer);
	}
}

/* EN: Skip the string or extended regex literal starting at lexer, after
 * hashes opening delimiter bytes. At excessive interpolation nesting, consume
 * to EOF to keep incomplete or generated input from exhausting the call stack.
 * RU: Пропускает строку или регулярное выражение lexer после hashes символов #.
 * При чрезмерной вложенности читает до EOF, защищая стек вызовов. */
static void swiftSkipLiteral(SwiftLexer *lexer, size_t hashes, unsigned int nesting)
{
	int delimiter = lexer->current;
	size_t width = 1;
	swiftAdvance(lexer);
	if (delimiter == '"' && lexer->current == '"' && lexer->next == '"')
	{
		width = 3;
		swiftAdvance(lexer);
		swiftAdvance(lexer);
	}
	bool multiline = width == 3 || delimiter == '/';
	while (lexer->current != EOF && (multiline || lexer->current != '\n'))
	{
		if (nesting >= 64)
		{
			swiftAdvance(lexer);
			continue;
		}
		if (lexer->current == delimiter)
		{
			if (swiftConsume(lexer, delimiter, width) == width &&
				swiftConsume(lexer, '#', hashes) == hashes)
				return;
			continue;
		}
		if (lexer->current == '\\')
		{
			swiftAdvance(lexer);
			if (swiftConsume(lexer, '#', hashes) == hashes)
			{
				if (lexer->current == '(')
					swiftSkipInterpolation(lexer, nesting);
				else if (lexer->current != EOF && (multiline || lexer->current != '\n'))
					swiftAdvance(lexer);
			}
			continue;
		}
		swiftAdvance(lexer);
	}
}

/* EN: Read an identifier or backticked name into lexer->text. Malformed
 * backtick names end at newline so subsequent declarations can still be read.
 * RU: Читает в lexer->text идентификатор или имя в обратных кавычках.
 * Незакрытая кавычка ограничена строкой, чтобы сохранить следующие объявления. */
static void swiftReadWord(SwiftLexer *lexer)
{
	bool escaped = lexer->current == '`';
	lexer->token = escaped ? SWIFT_ESCAPED_WORD : SWIFT_WORD;
	if (escaped)
		swiftAdvance(lexer);
	while (swiftWordPart(lexer->current))
	{
		vStringPut(lexer->text, lexer->current);
		swiftAdvance(lexer);
	}
	if (escaped && lexer->current == '`')
		swiftAdvance(lexer);
}

/* EN: Advance lexer to the next meaningful token. A literal hides its contents;
 * lexer retains the token location even when a comment or string spans lines.
 * RU: Читает следующую значимую лексему lexer. Содержимое литералов скрыто;
 * позиция лексемы сохраняется и для многострочных конструкций. */
static void swiftNext(SwiftLexer *lexer)
{
	vStringClear(lexer->text);
	for (;;)
	{
		while (lexer->current != EOF && isspace(lexer->current))
			swiftAdvance(lexer);
		if (swiftSkipComment(lexer))
			continue;
		if (lexer->line == 1 && lexer->current == '#' && lexer->next == '!')
		{
			swiftSkipLine(lexer);
			continue;
		}
		break;
	}

	lexer->tokenLine = lexer->line;
	lexer->tokenPosition = lexer->position;
	lexer->token = lexer->current;
	size_t hashes = swiftConsume(lexer, '#', (size_t)-1);
	if (lexer->current == '"' || (hashes && lexer->current == '/'))
	{
		lexer->token = SWIFT_LITERAL;
		swiftSkipLiteral(lexer, hashes, 0);
	}
	else if (hashes)
	{
		while (swiftWordPart(lexer->current))
			swiftAdvance(lexer);
	}
	else if (swiftWordStart(lexer->current) || lexer->current == '`')
		swiftReadWord(lexer);
	else if (lexer->current != EOF)
		swiftAdvance(lexer);
}
