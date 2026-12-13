#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Read portable experiment records and compare traces, coverage or historical verification outcomes.
# RU: Читает переносимые отчёты, сопоставляет трассы, покрытие и исторические результаты проверок.

import argparse
from base64 import b64decode
from collections import defaultdict
from datetime import datetime
import html
import json
from pathlib import Path
import sys


# EN: Yield sanitized event columns from path; reject incomplete or incompatible reports.
# RU: Возвращает колонки событий из path. Отклоняет незавершённые и несовместимые отчёты.
def trace(path):
    if path.stat().st_size > 2 * 1024 * 1024:
        raise ValueError('Trace exceeds 2 MiB.')
    lines = path.read_text(encoding='utf-8-sig').splitlines()
    if not any(row.startswith('E2E-REPORT\t1\t') for row in lines) or not any(
            row.startswith('E2E-END\t') for row in lines):
        raise ValueError('Expected a complete end-to-end report.')
    for line in lines:
        cells = line.split('\t', 9)
        if cells[0] == 'E2E' and len(cells) >= 9:
            yield cells[1:]


# EN: Return the first differing ordered event for each case/repetition, keeping source locations.
# RU: Возвращает первое различие событий каждого сценария и повтора, сохраняя ссылки на строки.
def compare(left, right):
    reports = []
    for path in (left, right):
        groups = defaultdict(list)
        for event in trace(path):
            kind, case, run, _request, result, source, line, details, *_elapsed = event
            if kind in {'BROWSER', 'SERVER', 'WORKER', 'RECEIVER', 'TRANSPORT', 'DATABASE', 'API', 'INVARIANT', 'CASE'}:
                # The event content and outcome identify divergence; location may move independently.
                groups[(case, run)].append((kind, result, details, source, line))
        reports.append(groups)
    rows = []
    for case, run in sorted(set(reports[0]) | set(reports[1])):
        a, b = [report[(case, run)] for report in reports]
        for offset in range(max(len(a), len(b))):
            old = a[offset] if offset < len(a) else ()
            new = b[offset] if offset < len(b) else ()
            if old[:3] != new[:3]:
                rows.append((case, run, str(offset + 1), ' · '.join(old), ' · '.join(new)))
                break
    return rows


# EN: Merge observed successful/failed outcomes by revision, recipe and test for the requested period.
# RU: Группирует успешные и сбойные исходы за период по ревизии, рецепту и тесту.
def history(folder, start, end):
    grouped = defaultdict(list)
    for path in sorted(folder.glob('*.json'))[-2000:]:
        if path.stat().st_size > 8 * 1024 * 1024:
            continue
        try:
            record = json.loads(path.read_text(encoding='utf-8'))
            date = datetime.fromisoformat(record['recorded']).date().isoformat()
            if not start <= date <= end or record['kind'] == 'mutation':
                continue
            for row in record['rows']:
                revision = record['revisions'].get(row['side'])
                if revision:
                    grouped[(revision, record.get('recipeSha', 'unknown'), row['name'])].append((date, row))
        except (ValueError, KeyError, TypeError):
            continue
    output = []
    for (revision, recipe, name), entries in sorted(grouped.items()):
        runs = [run['status'] for _date, row in entries for run in row['runs']]
        passed = runs.count(0)
        failed = runs.count(1)
        unavailable = len(runs) - passed - failed + sum(
            not row['runs'] for _date, row in entries)
        first_fail = next((date for date, row in sorted(entries, key=lambda entry: entry[0])
                           if any(run['status'] == 1 for run in row['runs'])), '—')
        signature = next((run['output'].strip().splitlines()[-1][:160] for _date, row in reversed(entries)
                          for run in reversed(row['runs']) if run['status'] == 1 and run['output'].strip()), '—')
        output.append((revision[:12], recipe[:12], name, str(passed), str(failed), str(unavailable),
                       f'{100 * failed / (passed + failed):.1f}%' if passed + failed else '—',
                       first_fail, signature))
    return output


# EN: Encode one evidence table as Markdown or self-contained HTML with escaped cell contents.
# RU: Формирует таблицу результатов как Markdown или HTML с экранированным содержимым.
def table(head, rows, markup):
    if markup == 'html':
        header = '<tr>' + ''.join('<th>' + html.escape(value) + '</th>' for value in head) + '</tr>'
        body = ['<tr>' + ''.join('<td>' + html.escape(value) + '</td>' for value in row) + '</tr>' for row in rows]
        return '<!doctype html><meta charset="utf-8"><title>Experiment evidence</title><table>\n' + \
            '<thead>' + header + '</thead><tbody>\n' + '\n'.join(body) + '</tbody></table>\n'

    # EN: Join one Markdown row with escaped literal values.
    # RU: Собирает строку Markdown с экранированными значениями.
    def line(values):
        return '| ' + ' | '.join(html.escape(value).replace('|', '&#124;').replace('\n', ' ') for value in values) + ' |'

    return '\n'.join([line(head), line(['---'] * len(head)), *(line(row) for row in rows)]) + '\n'


# EN: Export the exact failed case embedded in path, while verifying report completeness.
# RU: Извлекает вложенный сбойный сценарий из path после проверки целостности отчёта.
def extract(path):
    list(trace(path))
    for line in path.read_text(encoding='utf-8').splitlines():
        if line.startswith(('E2E-RACE-PLAN\t1\t', 'E2E-FAIL-PLAN\t1\t')):
            encoded = line.split('\t', 2)[2]
            if len(encoded) > 43700:
                raise ValueError('Replay exceeds its size limit.')
            result = json.loads(b64decode(encoded, validate=True))
            if result.get('version') == 1 and isinstance(result.get('cases'), list):
                return json.dumps(result, indent=2, ensure_ascii=False) + '\n'
    raise ValueError('The report contains no saved failing scenario.')


# EN: Add source paths observed in trace report to same-named external test cases in recipe.
# RU: Добавляет увиденные в report пути исходников к одноимённым сценариям recipe.
def coverage(recipe, report):
    if recipe.stat().st_size > 65536:
        raise ValueError('Recipe exceeds 64 KiB.')
    data = json.loads(recipe.read_text(encoding='utf-8-sig'))
    observed = defaultdict(set)
    for event in trace(report):
        kind, case, _run, _request, _result, source, line, *_detail = event
        if kind in {'SERVER', 'WORKER', 'RECEIVER', 'COVERAGE'} and source and line.isdecimal():
            observed[case].add(source)
    for row in report.read_text(encoding='utf-8-sig').splitlines():
        cells = row.split('\t')
        if len(cells) >= 5 and cells[0] == 'BROWSER-COVERAGE' and cells[3].isdecimal():
            observed[cells[1]].add(cells[2])
    for case in data['cases']:
        case['coverage'] = sorted(set(case.get('coverage', [])) | observed[case['name']])[:48]
    return json.dumps(data, ensure_ascii=False, indent=2) + '\n'


# EN: Dispatch evidence commands and write to stdout or a new file.
# RU: Выполняет выбранную команду и пишет результат в stdout или в новый файл.
def main(argv):
    parser = argparse.ArgumentParser(description='Inspect recorded experiment evidence')
    parser.add_argument('--out', type=Path)
    parser.add_argument('--format', choices=['markdown', 'html'], default='markdown')
    sub = parser.add_subparsers(dest='operation', required=True)
    pair = sub.add_parser('compare')
    pair.add_argument('left', type=Path)
    pair.add_argument('right', type=Path)
    stats = sub.add_parser('history')
    stats.add_argument('folder', type=Path)
    stats.add_argument('--from', dest='start', default='0001-01-01')
    stats.add_argument('--to', dest='end', default='9999-12-31')
    replay = sub.add_parser('extract')
    replay.add_argument('report', type=Path)
    links = sub.add_parser('coverage')
    links.add_argument('recipe', type=Path)
    links.add_argument('report', type=Path)
    options = parser.parse_args(argv)
    if options.operation == 'compare':
        content = table(('Case', 'Run', 'First difference', 'Before', 'After'), compare(options.left, options.right), options.format)
    elif options.operation == 'history':
        for day in (options.start, options.end):
            datetime.fromisoformat(day)
        head = ('Revision', 'Recipe', 'Check', 'Pass', 'Fail', 'Unavailable', 'Failure rate', 'First fail', 'Last signature')
        content = table(head, history(options.folder, options.start, options.end), options.format)
    elif options.operation == 'coverage':
        content = coverage(options.recipe, options.report)
    else:
        content = extract(options.report)
    if options.out:
        with options.out.open('x', encoding='utf-8') as stream:
            stream.write(content)
    else:
        print(content, end='')


if __name__ == '__main__':
    try:
        main(sys.argv[1:])
    except (ValueError, KeyError, OSError) as error:
        print(error, file=sys.stderr)
        sys.exit(2)
