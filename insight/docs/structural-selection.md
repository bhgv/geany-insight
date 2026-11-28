# Структурное выделение

Эталон поведения:
https://www.sourceinsight.com/doc/v4/userguide/Manual/Concepts/Selection_Shortcuts.htm

**Edit → Structural selection**:

| Команда | Клавиши | Поведение |
| --- | --- | --- |
| Select enclosing block / expand | Ctrl+Alt+B | Выделяет наименьшую пару `()`, `[]` или `{}`, охватывающую курсор или всё выделение. Повторение выбирает следующий внешний блок. |
| Select matching brackets | Ctrl+Alt+M | Выделяет пару скобок, на которой или непосредственно после которой стоит курсор. |
| Select line | Ctrl+Alt+L | Вызывает штатное выделение текущей строки/строк Geany. |

Клавиши отличаются от Source Insight: штатные сочетания Geany, включая
Ctrl+- для масштаба, сохраняются. Команды не меняют текст файла.

Для блоков и пар используется существующая лексическая маска: скобки в
комментариях и строках не участвуют в поиске. Поддержаны C/C++, C#, Java,
JavaScript/TypeScript, Python, Lua и Sh; файлы UTF-8 до 2 MiB. Для Python/Lua
Ctrl+Alt+B также выбирает вложенные блоки отступов или `end`/`until`; повтор расширяет выделение к родительскому блоку. Ctrl+Alt+M остаётся командой пар скобок. Ограничения маски остаются:
нет AST, разрешения препроцессора, JS regex literals или интерполяции строк.
Несогласованные скобки не соединяются искусственно; при отсутствии внешнего
блока выделение сохраняется. Прямоугольное и множественное выделение отклоняются.
Select Function выбирает полную функцию; команды редактирования определений описаны ниже.

В `insight/examples/structural-selection.c` поставьте курсор внутри
`value + 1`. Три нажатия Ctrl+Alt+B выделят выражение со скобками, тело `if`,
затем тело функции. Строка и комментарий с фиктивными скобками не помешают.

Проверка ядра: `python3 insight/tests/run.py`. Тест также включён в CMake,
Meson и ручную Windows-сборку. Автоматический запуск Actions остаётся выключенным.

Select Function (Ctrl+Alt+F) selects from the parser definition line through the closing body brace, Python suite end, or Lua function `end`. It does not include earlier return-type or annotation lines. Function Up/Down (Ctrl+Alt+PageUp/PageDown) navigate parsed definitions.

Python supports async/multiline definitions, nested suites, continuation brackets, tabs (8-column indentation) and CRLF. Lua balances nested function/if/for/while/do/repeat blocks; masked comments and strings do not contribute keywords. Function selection chooses the smallest containing parsed definition. Function tracking, lexical Calls and Overview use the same ranges. Unsupported languages and unfinished delimiter bodies retain a no-range result; this is lexical structure, not compiler syntax/type validation. Decorators preceding the parser definition line are not included.

## Copy Symbol / Cut Symbol / Duplicate Symbol

В **Edit → Structural selection** добавлены команды копирования, вырезания и дублирования целой функции. Они выбирают наименьшую завершённую функцию, содержащую курсор или всё выделение. Те же команды доступны в контекстном меню **File Symbols**: там обрабатывается выбранная строка панели, даже если курсор находится в другой функции. Project Symbols пока не предоставляет эти операции.

| Команда | Результат |
| --- | --- |
| Copy Symbol | Текст полной функции попадает в обычный буфер обмена. Положение курсора и Undo не меняются; read-only разрешён. |
| Cut Symbol | Функция удаляется и копируется в буфер обмена; одно Undo возвращает её. |
| Duplicate Symbol | Копия вставляется сразу после функции и выделяется; буфер обмена не меняется. Одно Undo удаляет копию. Имя остаётся прежним. |

Диапазон включает отступ на строке определения, тело, оставшийся комментарий на завершающей строке и её перевод строки. В конце файла без EOL перед копией добавляется один разделитель в формате документа (LF/CRLF/CR). Python выбирает вложенную функцию; Lua учитывает вложенные `if`/`end`. Предыдущие строки с декораторами, аннотациями или типом возврата не включаются.

Поддержаны отдельно расположенные определения функций и методов в языках со скобками, Python и Lua. Это лексические границы с актуальными parser tags, а не AST: переменные, прототипы, неполные тела и несколько определений на одной строке отклоняются. Документ ограничен 2 МиБ, функция — 1 МиБ; нужны корректный UTF-8 без NUL и одно обычное выделение без виртуальных позиций. Изменённая строка выбранного символа проверяется заново, устаревший пункт панели не вырезает соседний код. Изменения в read-only запрещены.

![Три операции над функцией](media/symbol-edit.svg)

Реальный редактор Linux после Duplicate Symbol из File Symbols: вставленная функция выделена, следующая функция сохранена.

![Копия функции в редакторе](media/symbol-edit.jpg)

## Точное дублирование выделения

**Edit → Duplicate Line or Selection / Ctrl+D** дублирует именно выделенный фрагмент, включая части первой и последней строк, буквы, пробелы и переводы строк. Предварительное расширение многострочного выделения до полных строк больше не выполняется. Без выделения сохраняется дублирование текущей строки. Операция поддерживает обратное выделение и Undo/Redo; read-only запрещает изменение.

[Delimiter navigation and enclosing-pair browser / Переходы по скобкам](delimiter-navigation.md).

## Дополнение: Paste Symbol и редактирование определений

Команды Copy/Cut/Duplicate Symbol теперь работают не только с функциями, но и с поддерживаемыми именованными class/struct/union/enum/namespace/interface, включая классы Python. Выбирается наименьшее полное определение, охватывающее курсор или выделение; в File Symbols — выбранная строка независимо от курсора. Диапазон подтверждается свежими тегами и лексической маской. Переменные, прототипы, незавершённые тела, объявления с дополнительным именем после закрывающей скобки и соседние определения на одной строке отклоняются.

**Paste Symbol…** доступна в Edit → Structural selection и контекстном меню File Symbols. После асинхронного чтения буфера обмена открывает два окна с подсветкой и номерами строк: полный исходник до и после вставки **перед** определением. Apply не заменяет тело или текущее выделение; Cancel ничего не вставляет. Если в конце вставляемого текста нет перевода строки, добавляется окончание строки документа. Байты и окончания строк, полученные через GTK, сохраняются точно; отступы и имена не корректируются. Содержимое буфера — обычный текст UTF-8, а не синтаксическое дерево. Файлы на диск не записываются.

Для всех четырёх команд можно назначить клавиши в группе Editor; стандартных сочетаний нет. Cut/Duplicate/Paste используют общий план и один Undo/Redo. Перед изменением повторно проверяются документ, имя файла, тип языка, полный текст, счётчик правок, обычное выделение, активная вкладка и разрешение редактирования. Даже правка с последующим Undo блокирует старый вариант Paste. Закрытие, переименование и переключение исходника также отменяют применение. Проверяется фактический результат вставки, включая подмену расширением; при вмешательстве сообщение предложит проверить исходник и воспользоваться Undo.

Copy допускает исходник только для чтения. Прямоугольные, множественные выделения и виртуальные позиции не поддерживаются. Ограничения: 2 МиБ исходника, 1 МиБ определения или текста буфера обмена. Это лексическое распознавание границ, а не семантический рефакторинг.

![Редактирование определений](media/paste-symbol.svg)

[Подробности и ссылки на команды Source Insight](en/structural-selection.md).

![Реальный просмотр Paste Symbol в Linux](media/paste-symbol.jpg)

Окно полного редактора под Linux/Xvfb; искусственные C-примеры из native-теста. Справа выделена вставка перед исходной функцией.

## Select matching quotes and literals

**Edit → Structural selection → Select matching brackets or quotes**, **Ctrl+Alt+M**, now selects completed lexical literals as well as code brackets. Place the caret on, or just after, an opening/closing delimiter. Selection includes the delimiters and uses source byte positions, including UTF-8 and CRLF. It does not edit text, clipboard or Undo and works in read-only documents.

Supported forms follow the existing lexical dialects: C/C++ quoted strings and characters, C++ raw strings, Verilog double-quoted strings, Python ordinary/triple quotes, Lua ordinary/long-bracket literals, JavaScript quotes/templates and shell quotes. Comments, unfinished tokens, C++ digit separators and Verilog numeric apostrophes/escaped identifiers do not become literals. Interpolation is treated as opaque text; this is lexical selection, not an AST. Encoding/language prefixes before ordinary quotes are excluded, while raw/long delimiters belong to their token.

An actual code bracket at the caret takes precedence over the preceding literal. Otherwise a literal boundary takes precedence over an adjacent preceding bracket; this lets the opening quote in `f("value")` select the string. At a shared boundary between adjacent literals, the next literal wins. Unsupported languages, multiple/rectangular selections and virtual-space selections retain their position. Source size is limited to 2 MiB.

![Matching literal selection](media/literal-selection.svg)

Reference: [Source Insight Select Match](https://www.sourceinsight.com/doc/v4/userguide/Manual/Command_Reference/Select_Match.htm). Existing bracket and enclosing-block shortcuts are unchanged.

## Expand and shrink as one selection workflow

| Action | Shortcut |
| --- | --- |
| Expand to enclosing block | Ctrl+Alt+B |
| Select matching bracket or literal | Ctrl+Alt+M |
| Select current line | Ctrl+Alt+L |
| Select enclosing function | Ctrl+Alt+F |
| Restore previous structural selection | Ctrl+Alt+Shift+B |

**Shrink structural selection** restores the previous exact anchor and caret, including reversed selections. For example, select a string, expand to its argument parentheses, expand to the enclosing block, then shrink through the same ranges back to the original caret. Line and Function selections participate in the same history. A repeated command that leaves the range unchanged adds no duplicate entry. This reversible selection history is an editor extension; it is not a claim of a corresponding Source Insight command.

Each editor owns up to 128 prior ranges. Switching documents preserves each independent stack; closing a document discards it. Text modifications, including Undo/Redo, clear the stack even if the original bytes are restored. Mouse clicks, observed manual selection moves and source file-type changes invalidate it as well. A complex/multiple/virtual-space selection is refused; no source mutation, clipboard operation or text Undo entry is introduced. The stack is transient and is not saved in project settings. Restoring an empty/invalidated stack leaves the current selection untouched.

## Структурная работа с Verilog и SystemVerilog

![Общие границы HDL для команд и обзора](media/hdl-structure.svg)

**Выделить охватывающий блок / расширить** (`Ctrl+Alt+B`) распознаёт пары `begin/end`, `case/casex/casez/randcase/endcase`, `fork/join/join_any/join_none`, `generate/endgenerate`, а также полные функции, задачи, модули, интерфейсы, пакеты, классы, программы и поддержанные декларативные контейнеры. Повтор расширяет диапазон к следующему родителю; обычные скобки тоже участвуют. Выделение начинается с ключевого слова и включает завершающую метку вида `end : name`. **Сузить структурное выделение** возвращает предыдущий диапазон.

**Select Function** (`Ctrl+Alt+F`) выделяет полную функцию или задачу от строки нативного парсера до `endfunction`/`endtask`, включая необязательную завершающую метку. Поддержаны обычные и ANSI-заголовки, `automatic`/`static`, методы и тела без `begin`. **Function Up/Down** (`Ctrl+Alt+PageUp/PageDown`) пропускают прототипы и незавершённые тела HDL.

**Copy/Cut/Duplicate/Paste Symbol** используют тот же диапазон, подтверждённый свежим именем и строкой парсера. Для HDL доступны также полные модули, программы, интерфейсы, пакеты и классы: выбирается наименьшее подходящее определение вокруг курсора/выделения либо явный символ File Symbols. Копирование включает отступ строки объявления, метку завершения, концевой комментарий и окончание строки. Код соседа на той же завершающей строке отклоняет редактирование. Копирование разрешено при read-only; изменение требует записи в буфер. Дублирование, вырезание и вставка сохраняют прежние единый Undo/Redo и защиту от устаревшего предпросмотра. Файлы на диске не записываются.

**Symbol Info** показывает размер подтверждённых функций/задач и контейнеров HDL в строках. **Overview** отмечает текущую и, по настройке, все полные функции/задачи; прототипы и неполные определения не рисуются. Расчёт остаётся фоновым, а устаревшие результаты после правки или закрытия документа отбрасываются.

Маска исключает комментарии и строки; числовые литералы HDL и экранированные идентификаторы не считаются текстовыми кавычками или ключевыми словами. Завершающие метки сверяются с именем. `extern`, `pure virtual`, DPI import/export и `typedef class` не принимаются за тела. `disable fork` и `wait fork` не открывают новый блок. Обычные обращения к макросам считаются непрозрачными токенами и не раскрываются. Определение, пересекающее строку директивы препроцессора (например, define/ifdef), консервативно отклоняется: препроцессор не выполняется и ветви `ifdef` не выбираются. Полные локальные определения внутри ветви могут распознаваться отдельно.

Это лексические диапазоны с ограничениями 2 МиБ исходника, 1 МиБ редактируемого определения, 16 КиБ заголовка и 256 вложенных HDL-блоков. Поддержка зависит от текущего типа файла и тегов парсера: `.inc` участвует, когда ему назначен Verilog/SystemVerilog. Семантический анализ, компиляция HDL и разрешение вызовов этой функцией не добавляются.
