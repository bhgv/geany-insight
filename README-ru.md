# Geany Insight

Параметр `--no-html-docs` у `build.sh` отключает генерацию HTML-справки. Независимый параметр `--no-translations` отключает сборку каталогов gettext. Оба работают с Meson и Autotools.

[Инспектор классов](insight/docs/ru/class-inspector.md) показывает предков C++, подтверждённые компилятором цепочки override и выдачу friend, а также статический C3/MRO Python и происхождение привязок методов.

В проектах SwiftPM доступны дополнение, диагностика, навигация, предпросмотр переименования и иерархия вызовов через SourceKit-LSP. Playground запускает весь буфер или код по строку курсора и показывает значения рядом с исходником. [Справка по Swift](insight/docs/ru/swift-playground.md)

У Lua и Python есть общий [Playground](insight/docs/ru/script-playground.md) с запуском ячеек, выделения и кода до курсора, интерактивным вводом, переходом к ошибкам и значениями рядом с кодом.

Для [Java](insight/docs/ru/java-debugger.md) доступны компиляция, запуск и отладка текущего буфера на JDK с точками останова, шагами, стеком и локальными переменными.

[Bash и ash](insight/docs/ru/shell-scripting.md) имеют отдельные типы файлов, проверку синтаксиса и отладчик с пошаговым выполнением, точками останова, выполнением до курсора и просмотром переменных.

[English](README.md)

Geany Insight — редактор исходного кода на GTK на базе Geany. В нём есть навигация по символам и ссылкам проекта, панель контекста, история Git, сравнение и слияние файлов, локальный, SSH и последовательный терминалы. Для анализа C/C++ используется Clang C++, для Verilog/SystemVerilog — slang.

Навигация HDL поддерживает **Вызовы** функций/задач, **Места вызова** по проекту (включая задачи без скобок) и слежение за текущей функцией. Закрытые файлы используют актуальный индекс вызовов, открытые — текущий текст. Подробнее в [справке по вызовам](insight/docs/ru/relations-calls.md).

Для HDL также доступны раскрываемые деревья **«Кто вызывает» / «Что вызывает»**: индекс владельцев и живые буферы, остановка рекурсии, переходы к исходнику и явно лексические связи в графе.

Для C/C++ доступно [переименование по привязкам компилятора](insight/docs/ru/semantic-rename.md): полный предпросмотр проекта/открытых файлов, затенение и перегрузки, повторный разбор результата и защищённое применение к буферам с Undo.

![Этапы сборки](insight/docs/media/build-bootstrap.svg)

## Сборка в Linux

Нужны компиляторы C и C++17, Git, Python 3, CMake, Ninja, pkg-config и пакеты разработки GTK **3.22+** и GLib **2.56+**. В Debian/Ubuntu для сборки через Autotools:

```sh
sudo apt update
sudo apt install build-essential git python3 python3-docutils cmake ninja-build \
  pkg-config libgtk-3-dev meson autoconf automake libtool gettext autopoint \
  curl bison flex gperf rsync
git clone https://github.com/bhgv/geany-insight.git
cd geany-insight
./build.sh
./out/bin/geany
```

При первом запуске собираются встроенный Clang и адаптированный slang. Это может занять много времени и места; повторная сборка использует уже подготовленные файлы. `./build.sh --help` показывает справку, а `--plan` выводит план без запуска сборки. Для Meson установите пакет `meson` (0.56+) и добавьте `--backend meson`. Ключ `--clang-provider system` выбирает совместимый системный LLVM/Clang, `--clang-provider disabled` отключает семантический анализ C/C++, а `--slang-provider disabled` отдельно отключает анализ HDL. Требования к компиляторам и совместимость описаны в справках по [Clang](insight/docs/ru/clang.md) и [slang](insight/docs/ru/slang.md).

## Сборка в Windows x64

Откройте PowerShell в корне репозитория:

```powershell
.\build.cmd
.\build.cmd -BuildEditor
```

Первая команда открывает меню: собрать и установить, посмотреть план, показать справку или выйти. Вторая открывает выбор диска и базовой папки, путей к инструментам MSYS2, исходникам и установленному редактору. По умолчанию используются исходники рядом с `build.cmd`. Скрипт готовит MSYS2 UCRT64 и запускает тот же сборщик, что и в Linux. Путь к MSYS2 должен быть без пробелов и состоять из ASCII-символов. Перед обновлением инструментов закройте другие окна MSYS2.

Для запуска без диалога сначала можно проверить пути:

```powershell
.\build.cmd -BuildEditor -NonInteractive -RootDir D:\Development\Insight -Plan
.\build.cmd -BuildEditor -NonInteractive -RootDir D:\Development\Insight
```

Ключи `-MsysRoot`, `-SourceDir`, `-InstallDir` и `-CacheDir` задают пути по отдельности. Как запустить редактор из оболочки UCRT64, какие пакеты нужны и как подготовить переносимую сборку с DLL, описано в [инструкции для Windows](insight/docs/ru/windows-build.md).

Сборщики для macOS и планшетов Android запланированы. Команды выше предназначены для Linux и Windows x64.

[Документация проекта](insight/README.md) · [Лицензии](LICENSES.md)


На Linux `./build.sh` без аргументов собирает и устанавливает редактор через
Meson в `out`. При явном `--install` оба лаунчера используют общий драйвер,
который собирает закреплённый Icarus Verilog из того же архива. Для сборки
симулятора на Linux нужны Bash, curl, tar, make, autoconf, bison, flex, gperf,
rsync и sha256sum или shasum. Журналы Linux находятся в `_editor-build/logs`.
`--plan` и `--help` работают без записи журнала.
