#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Seed and inspect private SQLite fixtures, and run a portable Chromium experiment from CI.
# RU: Наполняет и проверяет отдельную SQLite и запускает переносимый эксперимент Chromium из CI.

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import shlex
import sqlite3
import subprocess
import sys

IDENTIFIER = re.compile(r'[A-Za-z_][A-Za-z0-9_]{0,62}\Z')
STORAGE_TYPES = ('INTEGER', 'REAL', 'TEXT')


# EN: Return a safe quoted SQL identifier, rejecting reserved internal SQLite object names.
# RU: Возвращает безопасный идентификатор SQL в кавычках, отвергая служебные имена SQLite.
def identifier(name):
    if not isinstance(name, str) or not IDENTIFIER.fullmatch(name) or name.lower().startswith('sqlite_'):
        raise ValueError(f'Invalid SQLite identifier: {name!r}')
    return '"' + name + '"'


# EN: Validate a bounded list of fixture cells and normalize it for deterministic multiset comparisons.
# RU: Проверяет ограниченный набор ячеек и нормализует его для сравнения мультимножеств строк.
def rows(values, width):
    if not isinstance(values, list) or len(values) > 250:
        raise ValueError('SQLite fixtures support up to 250 rows per table or assertion.')
    for row in values:
        if not isinstance(row, list) or len(row) != width or any(
            value is not None and (type(value) not in (str, int, float) or
                                   isinstance(value, str) and len(value) > 1000 or
                                   type(value) is int and not -(2 ** 63) <= value < 2 ** 63)
            for value in row
        ):
            raise ValueError('Each SQLite row needs one bounded scalar per column.')
        json.dumps(row, allow_nan=False)
    return sorted(values, key=lambda row: json.dumps(row, ensure_ascii=False))


# EN: Create database exclusively and seed it from the typed table fixture in data.
# RU: Создаёт новую database и заполняет её типизированным набором таблиц data.
def seed(database, data):
    if not isinstance(data, dict):
        raise ValueError('Expected a SQLite fixture object.')
    tables = data.get('tables')
    if not isinstance(tables, list) or len(tables) > 12:
        raise ValueError('Use up to twelve SQLite fixture tables.')
    with database.open('xb'):
        pass
    connection = sqlite3.connect(database)
    try:
        with connection:
            for table in tables:
                name = identifier(table['name'])
                columns = table['columns']
                if not isinstance(columns, list) or not 1 <= len(columns) <= 16:
                    raise ValueError('Use one to sixteen columns per table.')
                declarations = []
                for column in columns:
                    sql_type = column['type']
                    if sql_type not in STORAGE_TYPES:
                        raise ValueError('Use INTEGER, REAL or TEXT columns.')
                    declarations.append(identifier(column['name']) + ' ' + sql_type)
                connection.execute(f'CREATE TABLE {name} ({", ".join(declarations)})')
                placeholders = ','.join('?' for _ in columns)
                values = rows(table.get('rows', []), len(columns))
                connection.executemany(f'INSERT INTO {name} VALUES ({placeholders})', values)
    finally:
        connection.close()


# EN: Compare projected SQLite rows read-only against the before/after expectations in checks.
# RU: Сравнивает колонки SQLite в режиме чтения с ожидаемыми строками до или после из checks.
def inspect(database, checks, phase):
    phase_valid = phase in ('before', 'migrated', 'recovered', 'after') or re.fullmatch(r'delivery:[A-Za-z][A-Za-z0-9_-]{0,39}', phase)
    if not phase_valid or not isinstance(checks, list) or len(checks) > 16:
        raise ValueError('Use up to sixteen before/after SQLite assertions.')
    output = []
    connection = sqlite3.connect(database.resolve().as_uri() + '?mode=ro', uri=True, timeout=1)
    try:
        with connection:
            for check in checks:
                if phase not in check:
                    continue
                if not isinstance(check['columns'], list) or not 1 <= len(check['columns']) <= 16:
                    raise ValueError('Choose one to sixteen projected columns.')
                # Explicit quoting alone would let SQLite treat an absent quoted column as a string.
                table = identifier(check['table'])
                columns = [identifier(col) for col in check['columns']]
                known = {entry[1] for entry in connection.execute(f'PRAGMA table_info({table})')}
                if not set(check['columns']).issubset(known):
                    raise ValueError('A SQLite assertion refers to an unknown table or column.')
                result = connection.execute(f'SELECT {", ".join(columns)} FROM {table} LIMIT 251')
                actual = [list(row) for row in result]
                expected = rows(check[phase], len(columns))
                count = len(actual)
                # EN: Normalize integral REAL values so row equality does not depend on SQLite's numeric storage class.
                # RU: Нормализует целые REAL, чтобы сравнение строк не зависело от класса хранения SQLite.
                def normalize(row):
                    return json.dumps([int(cell) if type(cell) is float and cell.is_integer() else cell for cell in row],
                                      ensure_ascii=False, allow_nan=False)
                matched = count <= 250 and sorted(map(normalize, actual)) == sorted(map(normalize, expected))
                output.append({'table': check['table'], 'columns': check['columns'], 'ok': matched,
                               'count': count, 'expected': len(expected), 'rows': actual[:20]})
    finally:
        connection.close()
    return output


# EN: Apply a bounded plain-SQL file to the private fixture within a migration transaction.
# RU: Выполняет ограниченный SQL-файл миграции в транзакции закрытой тестовой базы.
def migrate(database, filename):
    with filename.open('rb') as stream:
        raw = stream.read(12289)
    if len(raw) > 12288:
        raise ValueError('A fixture migration must be at most 12 KiB.')
    connection = sqlite3.connect(database)
    try:
        connection.executescript('BEGIN;\n' + raw.decode('utf-8-sig') + '\n;\nCOMMIT;')
    finally:
        connection.close()


# EN: Dynamically load the existing Chromium adapter under Python isolated mode.
# RU: Загружает существующий адаптер Chromium в изолированном режиме Python.
def browser_adapter():
    path = Path(__file__).with_name('ai_node_observe.py')
    spec = importlib.util.spec_from_file_location('geany_browser_adapter', path)
    module = importlib.util.module_from_spec(spec)
    sys.dont_write_bytecode = True
    spec.loader.exec_module(module)
    return module


# EN: Resolve an explicit CI revision or read the current external Git HEAD, allowing a source archive.
# RU: Берёт заданную ревизию CI или внешний Git HEAD, допуская запуск из архива.
def revision_of(root, explicit):
    if explicit:
        if not re.fullmatch(r'[0-9a-f]{40,64}', explicit):
            raise ValueError('Use a full hexadecimal revision identifier.')
        return explicit
    try:
        result = subprocess.run(['git', 'rev-parse', '--verify', 'HEAD'], cwd=root, capture_output=True,
                                text=True, timeout=3, check=True).stdout.strip()
        return result if re.fullmatch(r'[0-9a-f]{40,64}', result) else ''
    except (OSError, subprocess.SubprocessError):
        return ''


# EN: Reuse the editor's Chromium runner with the same plan, optional explicit build, and a portable report file.
# RU: Запускает тот же режим Chromium с общей схемой, необязательной сборкой и переносимым отчётом.
def run_cli(arguments):
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument('--root', type=Path, default=Path.cwd())
    parser.add_argument('--entry', required=True, type=Path)
    parser.add_argument('--dev', required=True)
    parser.add_argument('--route', default='/')
    parser.add_argument('--scenario', required=True, type=Path)
    parser.add_argument('--report', required=True, type=Path)
    parser.add_argument('--reduced-scenario', type=Path)
    parser.add_argument('--revision')
    parser.add_argument('--build')
    parser.add_argument('--timeout', type=int, default=60)
    parser.add_argument('--settle', type=int, default=750)
    options = parser.parse_args(arguments)
    root = options.root.resolve(strict=True)
    scenario = options.scenario.resolve(strict=True)
    report = options.report.resolve()
    reduced = options.reduced_scenario.resolve() if options.reduced_scenario else None
    if report == scenario or report.exists() or (reduced and (reduced in (report, scenario) or reduced.exists())):
        raise ValueError('Choose new and distinct filenames for the report and the reduced scenario.')
    if not 5 <= options.timeout <= 1800:
        raise ValueError('Choose a timeout between 5 and 1800 seconds.')
    if scenario.stat().st_size > 32768 or not isinstance(json.loads(scenario.read_text(encoding='utf-8-sig')).get('experiment'), dict):
        raise ValueError('Choose an end-to-end scenario of up to 32 KiB.')
    revision = revision_of(root, options.revision)
    fixture_hash = hashlib.sha256(scenario.read_bytes()).hexdigest()
    if options.build:
        build = shlex.split(options.build)
        if not build:
            raise ValueError('Choose a nonempty build command.')
        try:
            status = subprocess.run(build, cwd=root, timeout=options.timeout).returncode
        except subprocess.TimeoutExpired:
            status = 124
        except OSError:
            status = 127
        if status:
            with report.open('x', encoding='utf-8') as stream:
                stream.write(f'E2E-REPORT\t1\t{revision}\t{fixture_hash}\n'
                             f'E2E\tSETUP\t\t0\t\t{status}\t\t0\tBuild failed\nE2E-END\t2\n')
            return 2
    # The runner reads the same relative application paths as the editor's detached checkouts.
    import os
    os.chdir(root)
    return browser_adapter().observe_browser(str(root), [str(root / options.entry), str(options.settle),
        '--dev', options.dev, '--route', options.route, '--scenario', str(scenario)], [], options.timeout,
        report=str(report), revision=revision, fixture_hash=fixture_hash, reduced_scenario=str(reduced) if reduced else None)


# EN: Dispatch the private SQLite helper commands or the public terminal runner.
# RU: Выполняет внутренние команды SQLite или запуск эксперимента из терминала.
def main(args):
    if args and args[0] in ('seed', 'inspect', 'migrate'):
        verb, database, data, *phase = args
        if verb == 'migrate':
            migrate(Path(database), Path(data))
            return 0
        fixture = json.loads(Path(data).read_text(encoding='utf-8'))
        if verb == 'seed':
            seed(Path(database), fixture)
        else:
            print(json.dumps(inspect(Path(database), fixture, phase[0])))
        return 0
    return run_cli(args)


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv[1:]))
    except (OSError, ValueError, TypeError, AttributeError, KeyError, sqlite3.Error, subprocess.SubprocessError) as error:
        print(str(error), file=sys.stderr)
        sys.exit(2)
