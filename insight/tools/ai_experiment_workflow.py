#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Run versioned experiment recipes against detached Git snapshots and retain portable evidence.
# RU: Выполняет рецепты экспериментов на отдельных снимках Git и сохраняет переносимые результаты.

import argparse
from contextlib import ExitStack, contextmanager
from datetime import datetime, timezone
from fnmatch import fnmatchcase
from hashlib import sha256
import importlib.util
import json
import math
import os
from pathlib import Path, PurePosixPath
import statistics
import subprocess
import sys
import tempfile
import time
from uuid import uuid4

sys.dont_write_bytecode = True
SPEC = importlib.util.spec_from_file_location('geany_case_matrix', Path(__file__).with_name('ai_case_matrix.py'))
MATRIX = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MATRIX)


# EN: Run Git with literal argv in root, raising on failed commands and returning stdout bytes.
# RU: Запускает Git с буквальными аргументами в root. При ошибке выбрасывает исключение.
def git(root, *args):
    env = {key: value for key, value in os.environ.items() if not key.startswith('GIT_')}
    env['GIT_TERMINAL_PROMPT'] = '0'
    return subprocess.check_output(['git', '--literal-pathspecs', '-c', 'core.fsmonitor=false',
                                    '-c', 'core.hooksPath=' + os.devnull, '-C', str(root), *args], timeout=30, env=env)


# EN: Resolve ref in root into a commit SHA, rejecting ambiguous or missing revisions.
# RU: Разрешает ref в root в идентификатор коммита, отклоняя неоднозначные и отсутствующие ревизии.
def revision(root, ref):
    return git(root, 'rev-parse', '--verify', '--end-of-options', ref + '^{commit}').decode().strip()


# EN: Validate a portable relative path used for selection or a checkout subdirectory.
# RU: Проверяет переносимый относительный путь для отбора файлов или подпапки копии.
def relative(value):
    path = PurePosixPath(value)
    if path.is_absolute() or any(part in ('', '..', '.') for part in value.split('/')) or '\\' in value or ':' in value:
        raise ValueError(f'Invalid project-relative path: {value}')
    return path


# EN: Materialize commit in a detached Git worktree. Remove only the worktree this call owns.
# RU: Открывает commit в отдельной копии Git. Удаляет только созданную этим вызовом копию.
@contextmanager
def checkout(root, commit):
    with tempfile.TemporaryDirectory(prefix='geany-insight-workflow-') as name:
        work = Path(name) / 'checkout'
        git(root, 'worktree', 'add', '--quiet', '--detach', str(work), commit)
        try:
            yield work
        finally:
            git(root, 'worktree', 'remove', '--force', str(work))


# EN: Load the frozen versioned case matrix from path and validate its optional selection fields. Return validated cases and the fingerprint of the original bytes.
# RU: Загружает матрицу path и проверяет дополнительные поля отбора и замеров. Возвращает сценарии и отпечаток прочитанных байтов.
def recipe(path):
    with path.open('rb') as stream:
        raw = stream.read(65537)
    if len(raw) > 65536:
        raise ValueError('Choose a workflow recipe of up to 64 KiB.')
    cases = MATRIX.case_matrix(path, raw.decode('utf-8-sig'))
    for case in cases:
        for key in ('paths', 'coverage'):
            patterns = case.get(key, [])
            if (not isinstance(patterns, list) or len(patterns) > 48 or
                    any(not isinstance(value, str) or not value or len(value) > 300 for value in patterns)):
                raise ValueError(f'Invalid {key} in {case["name"]}.')
        for key, limit in (('warmup', 3), ('samples', 25)):
            value = case.get(key, 0 if key == 'warmup' else case.get('repeat', 1))
            if type(value) is not int or not int(key == 'samples') <= value <= limit:
                raise ValueError(f'Invalid {key} in {case["name"]}.')
    return cases, sha256(raw).hexdigest()


# EN: Summarize successful samples in milliseconds using nearest-rank percentiles and population spread.
# RU: Считает по успешным замерам перцентили ближайшего ранга и стандартное отклонение.
def metrics(values):
    if not values:
        return None
    values = sorted(values)
    return {'samples': len(values), 'minMs': values[0], 'maxMs': values[-1],
            'medianMs': statistics.median(values), 'p95Ms': values[math.ceil(0.95 * len(values)) - 1],
            'p99Ms': values[math.ceil(0.99 * len(values)) - 1], 'stdevMs': round(statistics.pstdev(values), 2)}


# EN: Return which changed paths select case, using declared dependencies and observed coverage lists.
# RU: Возвращает изменённые пути, по которым выбран case, из зависимостей и записанного покрытия.
def selected_paths(case, changed):
    patterns = case.get('paths', []) + case.get('coverage', [])
    return sorted(path for path in changed if any(fnmatchcase(path, pattern) for pattern in patterns))


# EN: Execute cases in snapshot paths, alternating side order. Keep failed samples and their output.
# RU: Выполняет cases в снимках, чередуя порядок версий. Сохраняет сбойные замеры и их вывод.
def evaluate(cases, snapshots, changed, all_checks, seconds, warmup=True):
    rows = []
    deadline = time.monotonic() + seconds
    for case in cases:
        reasons = selected_paths(case, changed)
        if not (all_checks or reasons or not (case.get('paths') or case.get('coverage'))):
            continue
        description = ', '.join(reasons) or ('all checks' if all_checks else 'unscoped check')
        env = MATRIX.case_env(case)
        samples = []
        for label, working in snapshots.items():
            row = {'side': label, 'name': case['name'], 'why': description, 'runs': [], 'setup': []}
            rows.append(row)
            samples.append(row)
            phases = [(phase, case[phase]) for phase in ('version', 'prepare') if phase in case]
            if warmup:
                phases.extend(('warmup', case['argv']) for _ in range(case.get('warmup', 0)))
            for phase, argv in phases:
                status, elapsed, evidence = MATRIX.command(argv, deadline, env, working)
                row['setup'].append({'phase': phase, 'status': status, 'ms': elapsed, 'output': evidence})
                if status:
                    break
        sides = list(snapshots)
        for sample in range(case.get('samples', case.get('repeat', 1))):
            for side in range(len(sides)):
                position = (sample + side) % len(sides)
                row = samples[position]
                if any(step['status'] for step in row['setup']):
                    continue
                status, elapsed, evidence = MATRIX.command(case['argv'], deadline, env, snapshots[sides[position]])
                row['runs'].append({'status': status, 'ms': elapsed, 'output': evidence})
        for row in samples:
            statuses = [run['status'] for run in row['runs']]
            row['passed'] = bool(statuses) and not any(statuses)
            row['metrics'] = metrics([run['ms'] for run in row['runs'] if run['status'] == 0])
    return rows


# EN: Save evidence to a new file, optionally adding the same record to a run history directory.
# RU: Сохраняет данные в новом файле и при необходимости добавляет запись в каталог истории.
def save(options, record):
    record['recorded'] = datetime.now(timezone.utc).isoformat()
    data = json.dumps(record, ensure_ascii=False, indent=2) + '\n'
    with options.out.open('x', encoding='utf-8') as stream:
        stream.write(data)
    if options.history:
        options.history.mkdir(exist_ok=True, parents=True)
        name = f'{time.time_ns()}-{sha256(data.encode()).hexdigest()[:10]}.json'
        with (options.history / name).open('x', encoding='utf-8') as stream:
            stream.write(data)
    print(options.out)
    return 0 if record['passed'] else 1


# EN: Compare up to four revisions using the project's recipe and optionally a temporary mutation patch.
# RU: Сравнивает до четырёх ревизий по рецепту проекта и при необходимости проверяет временную мутацию.
def run(options):
    refs = [options.base, *options.candidate]
    if len(refs) > 4 or options.mutation and options.candidate:
        raise ValueError('Use up to three candidate revisions, or one mutation of the baseline.')
    commits = {label: revision(options.root, ref) for label, ref in
               zip(['base', *(f'candidate-{n}' for n in range(1, 4))], refs)}
    cases, recipe_sha = recipe(options.recipe)
    prefix = relative(options.subdir).as_posix() + '/' if options.subdir else ''
    changed = set()
    for commit in list(commits.values())[1:]:
        data = git(options.root, 'diff', '--name-only', '--no-renames', '-z', commits['base'], commit)
        changed.update(path[len(prefix):] for path in data.decode().split('\0') if path.startswith(prefix) and path)
    with ExitStack() as stack:
        snapshots = {label: stack.enter_context(checkout(options.root, commit)) / prefix
                     for label, commit in commits.items()}
        if options.mutation:
            work = stack.enter_context(checkout(options.root, commits['base']))
            git(work, 'apply', '--check', '--', str(options.mutation.resolve(strict=True)))
            git(work, 'apply', '--', str(options.mutation.resolve(strict=True)))
            snapshots['mutation'] = work / prefix
            commits['mutation'] = commits['base']
        if any(not working.is_dir() for working in snapshots.values()):
            raise ValueError('The selected working directory does not exist in every revision.')
        rows = evaluate(cases, snapshots, changed, options.all or not options.candidate, options.seconds, not options.mutation)
    detected = sorted(row['name'] for row in rows if row['side'] == 'mutation' and
                      any(run['status'] == 1 for run in row['runs']) and
                      any(base['side'] == 'base' and base['passed'] and base['name'] == row['name'] for base in rows))
    passed = bool(rows) and (bool(detected) if options.mutation else all(row['passed'] for row in rows))
    return save(options, {'kind': 'mutation' if options.mutation else 'checks', 'revisions': commits,
                          'recipeSha': recipe_sha, 'rows': rows,
                          'caughtBy': detected, 'passed': passed})


# EN: Register a verified commit in Geany's private experiment catalogue and own its attached worktree.
# RU: Регистрирует проверенный commit в списке экспериментов Geany и создаёт привязанную рабочую копию.
def register(root, commit, base, label):
    if root.name not in {'versions', 'history.git'} or git(root, 'rev-parse', '--is-bare-repository') != b'true\n':
        raise ValueError('Registration requires the Geany project version store.')
    if not label.strip() or len(label) > 96 or any(character in label for character in '\r\n\0'):
        raise ValueError('Use a single-line experiment label of up to 96 characters.')
    identity = str(uuid4())
    directory = root.parent
    experiments = directory / 'experiments'
    records = directory / 'experiment-records'
    for folder in (experiments, records):
        folder.mkdir(exist_ok=True, mode=0o700)
    work, record = experiments / identity, records / (identity + '.ini')
    git(root, 'worktree', 'add', '--quiet', '-b', 'experiments/' + identity, str(work), commit)
    try:
        # GKeyFile escapes backslashes and strips literal leading whitespace.
        escaped = label.strip().replace('\\', '\\\\')
        temporary = record.with_suffix('.partial')
        try:
            with temporary.open('x', encoding='utf-8') as stream:
                stream.write(f'[experiment]\nname={escaped}\nbase={base}\n')
            temporary.replace(record)
        finally:
            temporary.unlink(missing_ok=True)
    except OSError:
        git(root, 'worktree', 'remove', '--force', str(work))
        git(root, 'update-ref', '-d', 'refs/heads/experiments/' + identity, commit)
        raise
    return 'refs/heads/experiments/' + identity


# EN: Combine selected whole paths and review patches on base, verify all checks and create a fresh branch on success.
# RU: Собирает выбранные файлы и патчи на base, выполняет все проверки и создаёт новую ветку при успехе.
def combine(options):
    base = revision(options.root, options.base)
    branch = 'refs/heads/' + options.branch if options.branch else None
    if branch:
        git(options.root, 'check-ref-format', branch)
    if not options.take and not options.patch:
        raise ValueError('Choose at least one path from a branch or one saved patch.')
    cases, recipe_sha = recipe(options.recipe)
    with checkout(options.root, base) as work:
        for value in options.take:
            ref, sep, name = value.partition(':')
            if not sep or not relative(name):
                raise ValueError('Select whole files using REVISION:PATH.')
            git(work, 'restore', '--source=' + revision(options.root, ref), '--staged', '--worktree', '--', name)
        for filename in options.patch:
            git(work, 'apply', '--index', '--3way', '--', str(filename.resolve(strict=True)))
        tree = git(work, 'write-tree').decode().strip()
        working = work / (relative(options.subdir).as_posix() if options.subdir else '')
        rows = evaluate(cases, {'combined': working}, set(), True, options.seconds)
        passed = bool(rows) and all(row['passed'] for row in rows)
        commit = None
        if passed:
            commit = git(work, '-c', 'user.name=Geany Insight', '-c', 'user.email=insight@geany.invalid',
                         'commit-tree', tree, '-p', base, '-m', 'Verified experiment combination').decode().strip()
            if branch:
                git(options.root, 'update-ref', branch, commit, '0' * len(base))
            else:
                branch = register(options.root, commit, base, options.register)
    return save(options, {'kind': 'combine', 'revisions': {'base': base, 'combined': commit},
                          'recipeSha': recipe_sha,
                          'rows': rows, 'branch': branch if passed else None, 'passed': passed})


# EN: Register common workflow controls and dispatch the selected verb on the project repository.
# RU: Регистрирует общие настройки и запускает выбранную команду для репозитория проекта.
def main(argv):
    parser = argparse.ArgumentParser(description='Verify saved experiment revisions and combine checked changes.')
    parser.add_argument('--root', type=Path, default=Path.cwd(), help='Working tree or bare Git directory')
    sub = parser.add_subparsers(dest='operation', required=True)
    for name in ('run', 'combine'):
        command = sub.add_parser(name)
        command.add_argument('--base', default='HEAD')
        command.add_argument('--recipe', type=Path, required=True)
        command.add_argument('--out', type=Path, required=True)
        command.add_argument('--history', type=Path)
        command.add_argument('--subdir', help='Use files for Geany private snapshots')
        command.add_argument('--seconds', type=int, default=120)
    run_parser = sub.choices['run']
    run_parser.add_argument('--candidate', action='append', default=[])
    run_parser.add_argument('--all', action='store_true')
    run_parser.add_argument('--mutation', type=Path)
    combine_parser = sub.choices['combine']
    combine_parser.add_argument('--take', action='append', default=[])
    combine_parser.add_argument('--patch', type=Path, action='append', default=[])
    target = combine_parser.add_mutually_exclusive_group(required=True)
    target.add_argument('--branch')
    target.add_argument('--register', help='Register a named Geany experiment in the project version store')
    options = parser.parse_args(argv)
    options.root = options.root.resolve(strict=True)
    if options.out.exists() or not options.out.parent.is_dir():
        raise ValueError('Choose a new report file in an existing directory.')
    if not 5 <= options.seconds <= 1800:
        raise ValueError('Choose a workflow timeout of 5 to 1800 seconds.')
    return run(options) if options.operation == 'run' else combine(options)


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv[1:]))
    except (ValueError, KeyError, OSError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        sys.exit(2)
