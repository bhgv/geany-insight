# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Run a frozen matrix of explicitly selected commands and report per-case outcomes and times.
# RU: Выполняет закреплённый набор явно выбранных команд и выводит результаты и замеры.
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time


# EN: Load the matrix at path and validate unique scenario names, literal argv and repeat counts.
# RU: Загружает матрицу path и проверяет уникальность имён, аргументы argv и число повторов.
def case_matrix(path):
    data = json.loads(Path(path).read_text(encoding='utf-8-sig'))
    cases = data.get('cases') if isinstance(data, dict) and data.get('version') == 1 else None
    if not isinstance(cases, list) or not 1 <= len(cases) <= 8:
        raise ValueError('Expected one to eight version 1 command cases.')
    names = set()
    for case in cases:
        if not isinstance(case, dict):
            raise ValueError('Each command case must be an object.')
        name, argv, repeat = case.get('name'), case.get('argv'), case.get('repeat', 1)
        if (not isinstance(name, str) or not name.strip() or len(name) > 100 or
                any(ord(character) < 32 for character in name) or name in names or
                not isinstance(argv, list) or not 1 <= len(argv) <= 24 or
                not all(isinstance(value, str) and len(value) <= 2000 and '\0' not in value for value in argv) or
                not argv[0] or type(repeat) is not int or not 1 <= repeat <= 5):
            raise ValueError('Each case needs a unique name, literal argv and one to five repeats.')
        names.add(name)
    return cases


# EN: Execute argv before deadline, returning exit status, duration and a bounded tail of its output.
# RU: Выполняет argv до deadline, возвращает код, длительность и ограниченный конец вывода.
def command(argv, deadline):
    start = time.monotonic()
    status = 124
    with tempfile.TemporaryFile() as output:
        try:
            if deadline > start:
                status = subprocess.run(argv, stdin=subprocess.DEVNULL, stdout=output,
                                        stderr=subprocess.STDOUT, timeout=deadline - start).returncode
        except subprocess.TimeoutExpired:
            pass
        except OSError as error:
            status = 2
            print(str(error), flush=True)
        size = output.tell()
        output.seek(max(0, size - 3500))
        evidence = output.read(3500).decode('utf-8', errors='replace')
    return status, max(1, round((time.monotonic() - start) * 1000)), evidence


# EN: Run every case at path in the current checkout within timeout and emit stable case rows.
# RU: Выполняет все сценарии path в текущей копии за timeout и печатает строки результатов.
def main(path, timeout):
    cases = case_matrix(path)
    deadline = time.monotonic() + int(timeout)
    failed = False
    rows = []
    remaining = 12000
    for case in cases:
        elapsed = []
        status = 0
        for _ in range(case.get('repeat', 1)):
            status, millis, evidence = command(case['argv'], deadline)
            elapsed.append(millis)
            if evidence and remaining > 0:
                evidence = evidence[-min(remaining, 3500):]
                remaining -= len(evidence)
                print(evidence, end='\n', flush=True)
            if status:
                break
        failed |= bool(status)
        rows.append(f'CASE\t{case["name"]}\t{status}\t{",".join(map(str, elapsed))}')
    print('\n'.join(rows), flush=True)
    return int(failed)


if __name__ == '__main__':
    try:
        sys.exit(main(*sys.argv[1:]))
    except (ValueError, OSError) as exc:
        print(exc, file=sys.stderr)
        sys.exit(2)
