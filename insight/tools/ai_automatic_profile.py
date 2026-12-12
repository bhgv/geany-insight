# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Capture CPU samples and peak allocation sites from approved local workloads.
# RU: Снимает выборки CPU и места выделения памяти для заданной локальной нагрузки.
import runpy
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


# EN: Return a source path relative to root when site resolves inside the checkout.
# RU: Возвращает относительный путь к site, если он находится внутри рабочей копии root.
def locate(root, site):
    match = re.match(r'^(.+?):(\d+)(?:\s.*)?$', site.strip())
    if not match:
        return '', 0
    file, line = match.groups()
    path = Path(file)
    candidates = [path] if path.is_absolute() else [Path.cwd() / path, root / path]
    for candidate in candidates:
        try:
            candidate = candidate.resolve(strict=True)
            relative = candidate.relative_to(root)
            if candidate.is_file():
                return relative.as_posix(), int(line)
        except (OSError, ValueError):
            continue
    return '', 0


# EN: Print one bounded, tab-delimited hotspot with optional source navigation.
# RU: Печатает одну ограниченную запись профиля с переходом к исходнику по возможности.
def hotspot(root, kind, value, function, site):
    source, line = locate(root, site)
    label = ''.join(char if ord(char) >= 32 else ' ' for char in function).strip()[:220]
    print(f'HOT\t{kind}\t{value}\t{label}\t{source}\t{line}', flush=True)


# EN: Capture perf CPU samples for command in folder and print up to twenty locations in root; return whether any were recorded.
# RU: Снимает выборки perf для command в folder и печатает до двадцати позиций в root; сообщает об их наличии.
def cpu(root, command, folder):
    perf = shutil.which('perf')
    if not perf:
        print('CPU profile unavailable: perf was not found.')
        return False
    data = folder / 'perf.data'
    executed = subprocess.run([perf, 'record', '-q', '-o', str(data), '--', *command], stdout=subprocess.DEVNULL)
    if executed.returncode:
        print('CPU profile unavailable: perf record failed.')
        return False
    report = subprocess.run([perf, 'report', '--stdio', '-i', str(data), '--no-children', '-g', 'none',
                             '--sort', 'symbol,srcline', '-t', '\t', '--percent-limit', '0.5'],
                            capture_output=True, text=True, errors='replace', env=dict(os.environ, LC_ALL='C'))
    hits = 0
    for row in report.stdout.splitlines():
        cells = row.split('\t')
        if len(cells) >= 3 and re.fullmatch(r'\d+(?:\.\d+)?', cells[0].strip().rstrip('%')):
            value, function, site = cells[0].strip().rstrip('%') + '%', cells[-2].strip(), cells[-1]
            hotspot(root, 'CPU', value, function.removeprefix('[.] '), site)
            hits += 1
            if hits == 20:
                break
    if not hits:
        print('perf did not produce CPU samples.')
    return hits > 0


# EN: Read exclusive instruction costs by source line and function from a plain Callgrind file.
# RU: Читает затраты инструкций без вызванных функций по строкам и функциям в файле Callgrind.
def instruction_sites(path):
    if path.stat().st_size > 32 * 1024 * 1024:
        return {}
    counts = {}
    file = source = function = ''
    call_cost = False
    with path.open(encoding='utf-8', errors='replace') as stream:
        for record in stream:
            value = record.strip()
            if value.startswith('fl='):
                file = source = value[3:]
            elif value.startswith(('fi=', 'fe=')):
                source = value[3:] or file
            elif value.startswith('fn='):
                function = value[3:]
            elif value.startswith('calls='):
                call_cost = True
            elif re.match(r'^\d+\s+\d+(?:\s|$)', value):
                line, cost, *_ = value.split()
                if not call_cost and function:
                    key = function, source, int(line)
                    counts[key] = counts.get(key, 0) + int(cost)
                call_cost = False
    return counts


# EN: Fall back to Callgrind for instruction counts when perf cannot sample command.
# RU: Считает инструкции command через Callgrind, если perf не может снять выборки.
def instructions(root, command, folder):
    valgrind = shutil.which('valgrind')
    if not valgrind:
        return
    pattern = folder / 'callgrind.%p'
    result = subprocess.run([valgrind, '--quiet', '--tool=callgrind', '--trace-children=yes',
                             '--compress-strings=no', '--compress-pos=no', '--dump-instr=no',
                             '--callgrind-out-file=' + str(pattern), '--', *command], stdout=subprocess.DEVNULL)
    if result.returncode:
        print('Instruction profile unavailable: Callgrind failed.')
        return
    totals = {}
    for path in sorted(folder.glob('callgrind.*'))[:32]:
        for key, value in instruction_sites(path).items():
            totals[key] = totals.get(key, 0) + value
    buckets = {}
    for (function, source, line), count in totals.items():
        total, high, location = buckets.get((function, source), (0, 0, 0))
        buckets[(function, source)] = (total + count, max(high, count), line if count > high else location)
    if not buckets:
        print('Instruction profile has no recorded instruction costs.')
    for (function, source), (count, _, line) in sorted(buckets.items(), key=lambda pair: pair[1], reverse=True)[:20]:
        hotspot(root, 'Instructions', str(count) + ' Ir', function, source + ':' + str(line))


# EN: Parse allocation stacks from the peak useful-heap snapshot in a Massif file.
# RU: Читает стеки выделения из снимка максимума полезной кучи в файле Massif.
def peak_sites(path):
    if path.stat().st_size > 32 * 1024 * 1024:
        return []
    snapshots = re.split(r'^snapshot=\d+\s*$', path.read_text(errors='replace'), flags=re.M)
    peak, sites = -1, []
    for snapshot in snapshots:
        match = re.search(r'^mem_heap_B=(\d+)\s*$', snapshot, re.M)
        if not match or 'heap_tree=empty' in snapshot:
            continue
        size = int(match.group(1))
        if size < peak:
            continue
        current = []
        for line in snapshot.splitlines():
            location = re.match(r'^\s*n\d+:\s+(\d+)\s+(?:0x[\da-fA-F]+:\s*)?(.+?)\s+\(([^()]*)\)\s*$', line)
            if location:
                value, function, site = location.groups()
                if re.search(r':\d+$', site):
                    current.append((int(value), function, site))
        if current:
            peak, sites = size, current
    return sites


# EN: Collect peak live allocation sites for command and link them to files in root.
# RU: Собирает места выделения памяти на пике для command и связывает их с файлами root.
def memory(root, command, folder):
    valgrind = shutil.which('valgrind')
    if not valgrind:
        print('Memory profile unavailable: valgrind was not found.')
        return
    pattern = folder / 'massif.%p'
    result = subprocess.run([valgrind, '--quiet', '--tool=massif', '--trace-children=yes',
                             '--massif-out-file=' + str(pattern), '--', *command], stdout=subprocess.DEVNULL)
    if result.returncode:
        print('Memory profile unavailable: Massif failed.')
        return
    sites = {}
    peak = 0
    for path in sorted(folder.glob('massif.*'))[:32]:
        with path.open(encoding='utf-8', errors='replace') as profile:
            for row in profile:
                if row.startswith('mem_heap_B=') and row[11:].strip().isdigit():
                    peak = max(peak, int(row[11:]))

        for size, name, site in peak_sites(path):
            sites[(name, site)] = max(sites.get((name, site), 0), size)
    if peak:
        print(f'PEAK-HEAP\t{peak}')
    if not sites:
        print('Memory profile has no allocation sites with source lines.')
    for (name, site), size in sorted(sites.items(), key=lambda pair: pair[1], reverse=True)[:20]:
        hotspot(root, 'Memory', str(size) + ' B', name, site)


# EN: Profile a configured command from the current checkout, using the Node profiler for a matching backend.
# RU: Профилирует настроенную команду из текущей копии, используя профилировщик Node для соответствующего backend.
def main(root, command, backend=""):
    shell = ['cmd.exe', '/D', '/S', '/C'] if os.name == 'nt' else ['/bin/sh', '-c']
    with tempfile.TemporaryDirectory(prefix='geany-ai-profile-') as name:
        checkout, argv, folder = Path(root).resolve(), [*shell, command], Path(name)
        try:
            captured = False
            if backend in ('javascript', 'typescript'):
                profiler = runpy.run_path(str(Path(__file__).with_name('ai_node_profile.py')))
                captured = profiler['profile'](checkout, argv, folder)
                if captured:
                    print('Node CPU weights are shares of project JavaScript samples.')
            if not captured and not cpu(checkout, argv, folder):
                instructions(checkout, argv, folder)
        except (OSError, subprocess.SubprocessError) as error:
            print(error, file=sys.stderr)
        try:
            memory(checkout, argv, folder)
        except (OSError, subprocess.SubprocessError) as error:
            print(error, file=sys.stderr)


if __name__ == '__main__':
    main(*sys.argv[1:])
