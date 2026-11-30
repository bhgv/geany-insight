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


# EN: Yield the one-based ranges of top-level statements from lines.
# shell is the interpreter argv. Its syntax checker never executes the snapshot.
# RU: Возвращает диапазоны целых верхнеуровневых команд в lines. shell задаёт аргументы
# интерпретатора. Проверка синтаксиса не исполняет снимок.
def ranges(shell, lines):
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
                yield begin, number
                begin = None
                joined.clear()
    if begin is not None:
        yield begin, len(lines)


# EN: Build the startup driver for instrumented, events and control paths.
# breakpoints is the live line list, and value is the last requested variable's data.
# sleeper gives the resolved sleep command for polling even after a script changes PATH.
# RU: Создаёт сценарий запуска для instrumented, events и control.
# breakpoints задаёт текущие точки, а value хранит запрошенное значение переменной.
# sleeper задаёт путь команды sleep для опроса даже после смены PATH скриптом.
def driver(instrumented, events, control, breakpoints, value, sleeper):
    return f"""#!/bin/sh
__geany_shell_mode=step
__geany_shell_target=0
__geany_shell_serial=0

# EN: Report whether a marked source line falls within the boundaries $1 and $2.
# RU: Сообщает, есть ли точка останова между строками $1 и $2.
__geany_shell_has_breakpoint() {{
    while IFS= read -r __geany_shell_breakpoint; do
        if [ "$__geany_shell_breakpoint" -gt "$2" ]; then
            break
        elif [ "$__geany_shell_breakpoint" -ge "$1" ]; then
            return 0
        fi
    done < {shlex.quote(breakpoints)}
    return 1
}}

# EN: Record the state and up to 4097 bytes of the variable named by $1.
# RU: Записывает состояние и до 4097 байт переменной с именем $1.
__geany_shell_inspect() {{
    case "$1" in
        ''|[!a-zA-Z_]*|*[!a-zA-Z0-9_]*|__geany_shell_*) return 1 ;;
    esac
    eval '__geany_shell_present=${{'"$1"'+yes}}; __geany_shell_value=${{'"$1"'-}}'
    if [ "$__geany_shell_present" = yes ]; then
        command printf 's\\n%.4097s' "$__geany_shell_value" >| {shlex.quote(value)}
    else
        command printf 'u\\n' >| {shlex.quote(value)}
    fi
}}

# EN: Preserve exit status $1 while optionally pausing before statement $2 to $3.
# RU: При необходимости ждёт перед командой на строках $2–$3, возвращая статус $1.
__geany_shell_gate() {{
    case "$-" in
        *x*) __geany_shell_trace=1; set +x ;;
        *) __geany_shell_trace=0 ;;
    esac
    if [ "$__geany_shell_mode" = step ] || [ "$__geany_shell_target" = "$2" ] ||
        __geany_shell_has_breakpoint "$2" "$3"; then
        command printf 'step\\t%s\\n' "$2" >> {shlex.quote(events)}
        while :; do
            if IFS=' ' read -r __geany_shell_line __geany_shell_request __geany_shell_action \\
                __geany_shell_argument < {shlex.quote(control)} &&
                [ "$__geany_shell_line" = "$2" ] &&
                [ "$__geany_shell_request" != "$__geany_shell_serial" ]; then
                __geany_shell_serial=$__geany_shell_request
                case "$__geany_shell_action" in
                    inspect)
                        if __geany_shell_inspect "$__geany_shell_argument"; then
                            command printf 'inspected\\n' >> {shlex.quote(events)}
                        else
                            command printf 'inspect-error\\n' >> {shlex.quote(events)}
                        fi
                        ;;
                    step|continue|until)
                        __geany_shell_mode=$__geany_shell_action
                        __geany_shell_target=$__geany_shell_argument
                        break
                        ;;
                esac
            fi
            {shlex.quote(sleeper)} 0.05
        done
    fi
    if [ "$__geany_shell_trace" = 1 ]; then
        set -x
    fi
    return "$1"
}}
. {shlex.quote(str(instrumented))}
"""


# EN: Write the first located syntax error from stderr for snapshot to events.
# RU: Записывает в events первую ошибку синтаксиса с позицией в snapshot из stderr.
def publish_syntax_error(snapshot, events, stderr):
    prefix = os.fsencode(snapshot) + b": "
    for line in stderr.splitlines():
        if line.startswith(prefix):
            located = line[len(prefix):]
            if located.startswith(b"line "):
                located = located[len(b"line "):]
            number, _, message = located.partition(b":")
            if number.isdigit() and message and not message.lstrip().startswith(b"warning:"):
                with open(events, "ab") as stream:
                    stream.write(b"error\t" + number + b"\n")
                break


# EN: Prepare source and replace this process with the interpreter from arguments.
# Return an exit status if validation fails before execution.
# RU: Готовит исходник и заменяет процесс интерпретатором из arguments.
# Возвращает код завершения, если проверка не прошла.
def main(arguments):
    snapshot, events, control, program, applet, *script_args = arguments
    shell = [program, applet] if applet else [program]
    sleeper = shutil.which("sleep") or shutil.which("sleep", path=os.defpath)
    if not sleeper:
        print("Step mode needs the POSIX sleep command.", file=sys.stderr)
        return 2
    data = Path(snapshot).read_bytes()
    lines = re.findall(rb"[^\n]*\n|[^\n]+$", data)
    if len(lines) > LINE_LIMIT:
        print(f"Step mode accepts at most {LINE_LIMIT} lines.", file=sys.stderr)
        return 2
    check = subprocess.run([*shell, "-n", snapshot], env=dict(os.environ, LC_ALL="C"),
                           stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=5)
    if check.returncode:
        publish_syntax_error(snapshot, events, check.stderr)
        sys.stderr.buffer.write(check.stderr)
        return check.returncode
    offsets = dict(ranges(shell, lines))
    parent = Path(snapshot).parent
    instrumented = parent / "steps"
    instrumented.write_bytes(b"".join(
        (f'__geany_shell_gate "$?" {number} {offsets[number]} && :; '.encode()
         if number in offsets else b"") + line
        for number, line in enumerate(lines, 1)
    ))
    startup = parent / "driver"
    with open(events, "a", encoding="ascii") as stream:
        for start, end in offsets.items():
            stream.write(f"range\t{start}\t{end}\n")
    startup.write_text(driver(instrumented, events, control, str(parent / "breakpoints"),
                              str(parent / "variable"), sleeper), encoding="utf-8")
    os.execv(program, [*shell, str(startup), *script_args])


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        sys.exit(2)
