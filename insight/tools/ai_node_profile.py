# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Attribute sampled Node CPU time to project functions across npm and its subprocesses.
# RU: Сопоставляет замеры CPU Node с функциями проекта в npm и дочерних процессах.
from collections import Counter
import json
import os
from pathlib import Path
import subprocess
from urllib.parse import urlparse
from urllib.request import url2pathname


# EN: Return a local function and line from frame under root, ignoring runtime and dependency samples.
# RU: Возвращает функцию и строку frame внутри root без замеров рантайма и внешних зависимостей.
def local_frame(root, frame):
    url = urlparse(frame.get('url', ''))
    if url.scheme != 'file' or url.netloc:
        return None
    source = Path(url2pathname(url.path)).resolve()
    if not source.is_relative_to(root):
        return None
    relative = source.relative_to(root)
    if 'node_modules' in relative.parts:
        return None
    return frame.get('functionName') or '<module>', relative.as_posix(), int(frame['lineNumber']) + 1


# EN: Aggregate leaf samples from bounded files in folder for root. Return CPU weights in microseconds.
# RU: Суммирует конечные семплы для root из файлов folder. Возвращает длительности в микросекундах.
def samples(root, folder):
    totals = Counter()
    for profile in sorted(folder.glob('*.cpuprofile'))[:64]:
        if profile.stat().st_size > 16 * 1024 * 1024:
            continue
        try:
            data = json.loads(profile.read_text(encoding='utf-8'))
            locations = {node['id']: local_frame(root, node['callFrame']) for node in data['nodes']}
            for identifier, elapsed in zip(data.get('samples', []), data.get('timeDeltas', [])):
                if locations.get(identifier) and elapsed > 0:
                    totals[locations[identifier]] += elapsed
        except (OSError, ValueError, KeyError, TypeError):
            continue
    return totals


# EN: Execute argv with Node profiling in folder and print normalized hotspots. Return True if captured.
# RU: Выполняет argv с профилированием Node в folder и печатает горячие места. Возвращает True при успехе.
def profile(root, argv, folder):
    env = os.environ.copy()
    options = env.get('NODE_OPTIONS', '')
    flag_path = str(folder).replace('\\', '\\\\').replace('"', '\\"')
    env['NODE_OPTIONS'] = f'{options} --cpu-prof --cpu-prof-dir="{flag_path}"'.strip()
    run = subprocess.run(argv, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if run.returncode:
        return False
    totals = samples(root, folder)
    if not totals:
        return False
    total = sum(totals.values())
    for (name, relative, line), duration in totals.most_common(24):
        name = name.replace('\t', ' ').replace('\r', ' ').replace('\n', ' ')
        if any(character in relative for character in '\t\r\n'):
            continue
        print(f'HOT\tNode CPU\t{duration * 100 / total:.1f}%\t{name}\t{relative}\t{line}')
    return True
