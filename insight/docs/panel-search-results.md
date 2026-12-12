# Search results

Matches in the project, a folder or open files.

## Controls

Open search through Search/Replace commands, toolbar buttons or shortcuts. Scope, file masks, case, word and regular-expression options define the search. Results include file, line, column and text. Close hides the panel.

Choose **Search with AI…** from the search field’s context menu to draft a request using panel data. Depending on the panel, the context includes open document paths or rows from commands, files, symbols, relationships, the class inspector or the project journal. Large lists are sampled up to 160 rows. The context field shows what will be included when you send the request.

In project AI search, verified source locations appear under **Source matches**. Double-click a match to open its file at the reported line. After an edit, the editor looks for the original line and checks adjacent lines. The status shows the new line number when the match moves. If the matching text changed or its location is ambiguous, run the search again.

## Short tutorial

Open project search, enter a name and run it. Select a match to preview it and double-click to open it. Close the panel when done.

The ? button at the upper right opens this page. Help follows the interface language selected in Options.

More: [tutorials.md](tutorials.md).


Полная справка: [Режимы поиска/замены и языки запросов](search-replace.md).

[Source Links](source-links.md)

Background search refreshes (Follow, source edits and index updates) keep the selected message tab and leave closed Results closed. An explicit search or navigation to results still shows the tab.


[Search and copy the list](list-tools.md): context menu and F4/Shift+F4 within already collected results.

Project text search and Find File include every language in the selected scope, regardless of the active editor language. File masks still apply. Lexical symbol usages retain their language compatibility rules.

Текстовый поиск по проекту и поиск имени файла включают все языки выбранной области, независимо от активного редактора. Маски файлов учитываются. Поиск использований символа сохраняет правила совместимости языков.

Verilog/SystemVerilog: all-text, skip-comments, comments-only and code-only searches cover `.v`, `.sv`, `.vh`, `.svh` and `.inc`. Generated HDL profiles share these extensions for symbol queries. Literal include chains determine whether `.inc` uses C, C++ or SystemVerilog for indexing. A header shared by HDL and C/C++, an unresolved macro include or an orphan `.inc` retains its existing language; assign a language profile explicitly when needed. Custom profiles take priority. The slang index treats `.inc` as an include header, avoiding a second standalone compilation of included fragments. HDL semantic references require the slang backend and a valid include/project configuration.

Verilog/SystemVerilog: поиск всего текста, без комментариев, только комментариев и только кода поддерживает `.v`, `.sv`, `.vh`, `.svh`, `.inc`. Созданные HDL-профили совместимы при поиске символов. Язык `.inc` определяется по цепочке буквальных include: C, C++ либо SystemVerilog. Общий для HDL и C/C++ заголовок, макросное подключение или `.inc` без владельца сохраняет прежний язык; при необходимости назначьте профиль явно. Пользовательский профиль имеет приоритет. Для slang это подключаемый заголовок, а не повторно компилируемая единица. Семантические ссылки требуют slang и корректной настройки подключений проекта.

Include ownership is rebuilt in a worker before project indexing, using literal `#include` / backtick-include edges, relative paths, project-root paths and unique project basenames. Macro includes and ambiguous shared headers require an explicit language profile. The pass reads at most 64 MiB and accepts up to 65,536 include edges; it declines automatic classification when incomplete. Normal filename and all-text search still include all project `.inc` files.

Перед индексацией фоновая задача определяет владельцев `.inc` по буквальным `#include` / подключениям с обратной кавычкой: относительным путям, путям от корня и уникальным именам проекта. Для макросов и общих неоднозначных заголовков нужен явный профиль. При превышении 64 МиБ входных данных или 65 536 связей автоматическое определение отменяется целиком. Поиск имён и всего текста охватывает все `.inc` выбранного состава проекта.

![Include refresh / Обновление include](media/include-refresh.svg)

Edits to include directives trigger a debounced background rescan using unsaved buffers. Moving an `.inc` between C/C++ and HDL owners updates its automatically assigned language without saving either source. Ordinary edits without include markers do not trigger this pass. C/C++ line splices (including a split `include` keyword), CR/CRLF endings and Unicode include paths are recognized; C++ raw strings inside `.inc` cannot create fake dependencies. The Language Profiles dialog displays effective compatibility, so Apply preserves `.inc` and the shared Verilog/SystemVerilog family. Separately named custom profiles keep explicit compatibility rules.

Правки директив include запускают отложенный фоновый обход по несохранённым буферам. При переносе `.inc` между владельцами C/C++ и HDL его автоматически выбранный язык обновляется без записи исходников. Обычные правки без маркеров include этот проход не запускают. Поддерживаются продолжения строк C/C++ (в том числе разорванное слово `include`), CR/CRLF и Unicode-пути. Сырые строки C++ внутри `.inc` не создают ложные связи. Диалог языковых профилей показывает действующую совместимость: Apply сохраняет `.inc` и общее семейство Verilog/SystemVerilog. Отдельно названные пользовательские профили сохраняют явные правила.

![SystemVerilog compatibility in the production dialog / Совместимость SystemVerilog в настоящем диалоге](media/include-profile.jpg)

The compatible-extension field keeps `v;vh;sv;svh;inc` when applying the built-in SystemVerilog profile. Inferred include-language snapshots preserve host path comparisons: Unicode case-insensitive lookup on Windows and case-sensitive lookup on Linux.

Поле совместимых расширений сохраняет `v;vh;sv;svh;inc` при применении встроенного профиля SystemVerilog. Снимок языков подключений сохраняет правила путей платформы: Unicode-сравнение без учёта регистра в Windows и с учётом регистра в Linux.
