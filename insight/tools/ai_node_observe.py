# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Launch local Node scripts with optional debugger observations and TypeScript support.
# RU: Запускает локальные сценарии Node с отладочными наблюдениями и поддержкой TypeScript.
import json
import os
from pathlib import Path
import shutil
import subprocess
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


# EN: Open argv's local HTML in Chromium and replay observations within timeout.
# RU: Открывает локальный HTML из argv в Chromium и повторяет observations за timeout.
def observe_browser(root, argv, observations, timeout):
    entry = Path(argv[0]).resolve(strict=True)
    if not entry.is_relative_to(Path(root).resolve()) or entry.suffix.lower() not in ('.html', '.htm'):
        raise ValueError('Select an HTML entry in the saved project for Chromium.')
    if len(argv) > 2:
        raise ValueError('The browser takes at most one argument: milliseconds to wait after page load.')
    settle = int(argv[1]) if len(argv) == 2 else 750
    if not 100 <= settle <= 15000:
        raise ValueError('Choose a browser wait between 100 and 15000 milliseconds.')
    node = shutil.which(os.environ.get('GEANY_INSIGHT_NODE', 'node'))
    candidates = ('chromium', 'chromium-browser', 'google-chrome', 'chrome', 'msedge',
                  '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome')
    configured = os.environ.get('GEANY_INSIGHT_CHROMIUM')
    browser = next((found for name in ((configured,) if configured else candidates)
                    if (found := shutil.which(name))), None)
    if not node or not browser:
        raise FileNotFoundError('Install Node.js and Chromium, or set GEANY_INSIGHT_CHROMIUM.')
    helper = Path(__file__).with_name('ai_browser_observe.cjs').resolve()
    with tempfile.TemporaryDirectory(prefix='geany-browser-debug-') as name:
        config = Path(name) / 'observations.json'
        config.write_text(json.dumps({'entry': str(entry), 'root': root, 'browser': browser, 'settle': settle,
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
