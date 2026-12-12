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
