# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Launch local Node scripts with optional debugger observations and TypeScript support.
# RU: Запускает локальные сценарии Node с отладочными наблюдениями и поддержкой TypeScript.
import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile


# EN: Find Node and choose flags for the entry in argv. Compiled TypeScript uses ordinary JavaScript.
# RU: Находит Node и подбирает флаги для входа argv. Скомпилированный TypeScript запускается как JavaScript.
def node_command(backend, argv):
    node = shutil.which(os.environ.get('GEANY_INSIGHT_NODE', 'node'))
    if not node:
        raise FileNotFoundError('Install Node.js or set GEANY_INSIGHT_NODE to its executable.')
    suffix = Path(argv[0]).suffix.lower()
    flags = ['--enable-source-maps']
    if backend == 'typescript' and suffix in ('.ts', '.mts', '.cts', '.tsx'):
        if suffix == '.tsx':
            raise ValueError('Build TSX to JavaScript with source maps and select the emitted entry.')
        version = subprocess.check_output([node, '--version'], text=True, timeout=5).strip()
        major, minor = (int(value) for value in version.removeprefix('v').split('.')[:2])
        if major < 22 or (major == 22 and minor < 6):
            raise ValueError('Use Node.js 22.6 or newer for .ts, or select JavaScript emitted with source maps.')
        if (major == 22 and minor < 18) or (major == 23 and minor < 6):
            flags.append('--experimental-strip-types')
    return [node, *flags]


# EN: Parse only typed Chromium options in args. Preserve the earlier positional settle time.
# RU: Разбирает типизированные параметры Chromium из args, включая прежнее время ожидания.
def browser_options(args):
    parser = argparse.ArgumentParser(prog='Chromium project debugger', allow_abbrev=False)
    parser.add_argument('settle', type=int, nargs='?', default=750)
    parser.add_argument('--dev')
    parser.add_argument('--coverage', action='store_true')
    parser.add_argument('--route', default='/')
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--scenario', type=Path)
    modes.add_argument('--record', type=Path)
    options = parser.parse_args(args)
    if not 100 <= options.settle <= 15000:
        raise ValueError('Choose a browser wait between 100 and 15000 milliseconds.')
    if not options.route.startswith('/') or options.route.startswith('//') or '\\' in options.route or '#' in options.route:
        raise ValueError('Choose a relative development route starting with a single slash.')
    if options.dev:
        options.dev = shlex.split(options.dev)
        if not options.dev:
            raise ValueError('Choose a nonempty development server command.')
    return options


# EN: Replay argv within timeout and root; use optional report, revision and fixture_hash for portable output.
# RU: Повторяет observations для argv внутри root; report, revision и fixture_hash задают переносимый вывод.
def observe_browser(root, argv, observations, timeout, *, report=None, revision="", fixture_hash="", reduced_scenario=None):
    options = browser_options(argv[1:])
    entry = Path(argv[0]).resolve(strict=True)
    suffix_ok = entry.suffix.lower() in ('.html', '.htm') or options.dev and entry.name == 'package.json'
    if not entry.is_relative_to(Path(root).resolve()) or not suffix_ok:
        raise ValueError('Select a local HTML entry or package.json with a development server.')
    if options.record and (observations or not options.record.is_absolute()):
        raise ValueError('Recording requires an absolute output path and a fresh browser run.')
    plan = None
    if options.scenario:
        if not options.scenario.is_file() or options.scenario.stat().st_size > 32768:
            raise ValueError('Choose an existing scenario file up to 32 KiB.')
        with options.scenario.open('rb') as stream:
            raw_plan = stream.read(32769)
        if len(raw_plan) > 32768:
            raise ValueError('Choose an existing scenario file up to 32 KiB.')
        plan = json.loads(raw_plan.decode('utf-8-sig'))
        fixture_hash = fixture_hash or hashlib.sha256(raw_plan).hexdigest()
        if not isinstance(plan, dict):
            raise ValueError('Expected an object for the browser suite.')
    node = shutil.which(os.environ.get('GEANY_INSIGHT_NODE', 'node'))
    candidates = ('chromium', 'chromium-browser', 'google-chrome', 'chrome', 'msedge',
                  '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome')
    configured = os.environ.get('GEANY_INSIGHT_CHROMIUM')
    browser = next((found for name in ((configured,) if configured else candidates)
                    if (found := shutil.which(name))), None)
    if not node or not browser:
        raise FileNotFoundError('Install Node.js and Chromium, or set GEANY_INSIGHT_CHROMIUM.')
    for name, tool in (('Node', node), ('Chromium', browser)):
        try:
            version = subprocess.run([tool, '--version'], stdin=subprocess.DEVNULL, capture_output=True,
                                     text=True, timeout=2, check=True).stdout.splitlines()[0][:300]
        except (OSError, subprocess.SubprocessError, IndexError, UnicodeError):
            version = '(unavailable)'
        print(f'BROWSER-TOOL\t{name}\t{version}', flush=True)
    helper = Path(__file__).with_name('ai_browser_observe.cjs').resolve()
    with tempfile.TemporaryDirectory(prefix='geany-browser-debug-') as name:
        config = Path(name) / 'observations.json'
        config.write_text(json.dumps({'entry': str(entry), 'root': root, 'browser': browser, 'settle': options.settle,
                                      'record': str(options.record) if options.record else None, 'plan': plan,
                                      'dev': options.dev, 'route': options.route,
                                      'coverage': options.coverage and not observations and not options.record,
                                      'experimentWorkspace': name, 'python': sys.executable,
                                      'report': report, 'revision': revision, 'fixtureHash': fixture_hash, 'reducedScenario': reduced_scenario,
                                      'observations': observations, 'timeout': timeout}), encoding='utf-8')
        return subprocess.call([node, str(helper), str(config)], stdin=subprocess.DEVNULL,
                               timeout=timeout + 4)


# EN: Run argv in Node. When observing, supervise a loopback-only inspector for this child.
# RU: Выполняет argv в Node. Для наблюдений открывает инспектор этого процесса только на loopback.
def observe_node(backend, root, argv, observations, timeout):
    command = node_command(backend, argv)
    if not observations:
        return subprocess.call([*command, *argv], timeout=timeout)
    helper = Path(__file__).with_name('ai_node_observe.cjs').resolve()
    with tempfile.TemporaryDirectory(prefix='geany-node-debug-') as name:
        config = Path(name) / 'observations.json'
        config.write_text(json.dumps({'backend': backend, 'root': root, 'observations': observations,
                                      'argv': argv, 'flags': command[1:], 'timeout': timeout}),
                          encoding='utf-8')
        return subprocess.call([command[0], str(helper), str(config)], stdin=subprocess.DEVNULL,
                               timeout=timeout + 3)
