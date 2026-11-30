# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Finds complete shell statements with the selected parser and inserts step gates.
# RU: Находит целые команды парсером выбранной оболочки и добавляет остановки.

import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys


LINE_LIMIT = 2048


# EN: Invoke the shell parser using argv on source, returning its result.
# RU: Запускает парсер оболочки argv для source и возвращает результат.
def parse(argv, source):
    environment = dict(os.environ, LC_ALL="C")
    return subprocess.run([*argv, "-n", "-s"], input=source, env=environment,
                          stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=5)


# EN: Find one-based starts in lines where a complete top-level command begins.
# shell is the interpreter argv. Its syntax checker never executes the snapshot.
# RU: Находит начала целых верхнеуровневых команд в lines. shell задаёт аргументы
# интерпретатора. Проверка синтаксиса не исполняет снимок.
def starts(shell, lines):
    begin = None
    joined = bytearray()
    for number, line in enumerate(lines, 1):
        if begin is None and (not line.strip() or line.lstrip().startswith(b"#")):
            continue
        if begin is None:
            begin = number
        joined.extend(line)
        physical = line.rstrip(b"\n")
        backslashes = len(physical) - len(physical.rstrip(b"\\"))
        if backslashes % 2 and line.endswith(b"\n"):
            continue
        check = parse(shell, joined)
        if check.returncode == 0 and not check.stderr:
            # A probe must remain a syntax error. Some shells accept a missing
            # heredoc terminator at EOF and would otherwise split its body.
            # Проверочная скобка должна остаться ошибкой синтаксиса. Некоторые
            # оболочки принимают EOF в heredoc, иначе его тело было бы разделено.
            probe = parse(shell, joined + b"\n)\n")
            if probe.returncode != 0:
                yield begin
                begin = None
                joined.clear()
    if begin is not None:
        yield begin


# EN: Build the startup driver for instrumented, events and control paths.
# sleeper gives the resolved sleep command for polling even after a script changes PATH.
# RU: Создаёт сценарий запуска для instrumented, events и control.
# sleeper задаёт путь команды sleep для опроса даже после смены PATH скриптом.
def driver(instrumented, events, control, sleeper):
    return f"""#!/bin/sh
__geany_shell_continue=0
__geany_shell_gate() {{
    if [ "$__geany_shell_continue" = 1 ]; then
        return "$1"
    fi
    case "$-" in
        *x*) __geany_shell_trace=1; set +x ;;
        *) __geany_shell_trace=0 ;;
    esac
    command printf 'step\\t%s\\n' "$2" >> {shlex.quote(events)}
    while :; do
        if IFS=' ' read -r __geany_line __geany_mode < {shlex.quote(control)} &&
            [ "$__geany_line" = "$2" ]; then
            if [ "$__geany_mode" = continue ]; then
                __geany_shell_continue=1
            fi
            break
        fi
        {shlex.quote(sleeper)} 0.05
    done
    if [ "$__geany_shell_trace" = 1 ]; then
        set -x
    fi
    return "$1"
}}
. {shlex.quote(str(instrumented))}
"""


# EN: Prepare source and replace this process with the interpreter from arguments.
# Return an exit status if validation fails before execution.
# RU: Готовит исходник и заменяет процесс интерпретатором из arguments.
# Возвращает код завершения, если проверка не прошла.
def main(arguments):
    snapshot, events, control, *shell = arguments
    sleeper = shutil.which("sleep") or shutil.which("sleep", path=os.defpath)
    if not sleeper:
        print("Step mode needs the POSIX sleep command.", file=sys.stderr)
        return 2
    data = Path(snapshot).read_bytes()
    lines = re.findall(rb"[^\n]*\n|[^\n]+$", data)
    if len(lines) > LINE_LIMIT:
        print(f"Step mode accepts at most {LINE_LIMIT} lines.", file=sys.stderr)
        return 2
    check = parse(shell, data)
    if check.returncode:
        sys.stderr.buffer.write(check.stderr)
        return check.returncode
    offsets = set(starts(shell, lines))
    parent = Path(snapshot).parent
    instrumented = parent / "steps"
    instrumented.write_bytes(b"".join(
        (f'__geany_shell_gate "$?" {number} && :; '.encode() if number in offsets else b"") + line
        for number, line in enumerate(lines, 1)
    ))
    startup = parent / "driver"
    startup.write_text(driver(instrumented, events, control, sleeper), encoding="utf-8")
    os.execv(shell[0], [*shell, str(startup)])


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        sys.exit(2)
