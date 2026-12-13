# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Run a frozen matrix of explicitly selected commands and report per-case outcomes and times.
# RU: Выполняет закреплённый набор явно выбранных команд и выводит результаты и замеры.
import json
import os
import re
from pathlib import Path
import subprocess
import sys
import tempfile
import time


# EN: Check a nonempty literal argument array or report invalid input from a saved plan.
# RU: Проверяет непустой массив буквальных аргументов argv из плана.
def valid_argv(argv):
    return (isinstance(argv, list) and 1 <= len(argv) <= 24 and
            all(isinstance(value, str) and len(value) <= 2000 and '\0' not in value for value in argv) and bool(argv[0]))


# EN: Copy environment overrides from case on top of the inherited process environment.
# RU: Накладывает переменные case на унаследованное окружение процесса.
def case_env(case):
    env = os.environ.copy()
    for name, value in case.get('env', {}).items():
        if value is None:
            env.pop(name, None)
        else:
            env[name] = value
    return env


# EN: Load the matrix at path or from frozen text and validate unique scenario names, literal argv and repeat counts.
# RU: Загружает матрицу path или закреплённый text и проверяет уникальность имён, аргументы argv и число повторов.
def case_matrix(path, text=None):
    data = json.loads(Path(path).read_text(encoding='utf-8-sig') if text is None else text)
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
                not valid_argv(argv) or type(repeat) is not int or not 1 <= repeat <= 5):
            raise ValueError('Each case needs a unique name, literal argv and one to five repeats.')
        env = case.get('env', {})
        if (not isinstance(env, dict) or len(env) > 24 or any(
                not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*', key) or
                (value is not None and (not isinstance(value, str) or len(value) > 4096 or '\0' in value))
                for key, value in env.items())):
            raise ValueError('Invalid environment overrides in ' + name)
        for option in ('prepare', 'version'):
            if option in case and not valid_argv(case[option]):
                raise ValueError('Invalid ' + option + ' argv in ' + name)
        names.add(name)
    return cases


# EN: Execute argv with env in cwd before deadline, returning status, duration and a bounded output tail.
# RU: Выполняет argv с env в cwd до deadline, возвращает код, длительность и ограниченный вывод.
def command(argv, deadline, env, cwd=None):
    start = time.monotonic()
    status = 124
    with tempfile.TemporaryFile() as output:
        try:
            if deadline > start:
                status = subprocess.run(argv, stdin=subprocess.DEVNULL, stdout=output,
                                        stderr=subprocess.STDOUT, timeout=deadline - start, env=env, cwd=cwd).returncode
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
        env = case_env(case)
        if 'version' in case:
            status, _, version = command(case['version'], deadline, env)
            label = version.strip().splitlines()[0][:300] if version.strip() else 'unavailable'
            print(f'CASE-ENV\t{case["name"]}\t{label}', flush=True)
        if status == 0 and 'prepare' in case:
            status, _, evidence = command(case['prepare'], deadline, env)
            if evidence and remaining > 0:
                evidence = evidence[-min(remaining, 3500):]
                remaining -= len(evidence)
                print(evidence, end='\n', flush=True)
        if status == 0:
            for _ in range(case.get('repeat', 1)):
                status, millis, evidence = command(case['argv'], deadline, env)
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
