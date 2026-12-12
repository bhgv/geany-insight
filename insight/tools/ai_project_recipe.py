# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Suggest project commands from a nearby package.json without executing its scripts.
# RU: Предлагает команды из ближайшего package.json без выполнения его сценариев.
import json
from pathlib import Path
import sys


# EN: Find the closest manifest to entry within root and print a keyfile with safe command defaults.
# RU: Ищет ближайший к entry манифест внутри root и печатает безопасные настройки команд.
def suggest(root, entry):
    root = Path(root).resolve()
    directory = (root / entry).parent.resolve() if entry else root
    while directory.is_relative_to(root):
        try:
            manifest = (directory / 'package.json').resolve(strict=True)
            if manifest.parent != directory or not manifest.is_file() or manifest.stat().st_size > 512 * 1024:
                return
            scripts = json.loads(manifest.read_text(encoding='utf-8-sig')).get('scripts', {})
            if not isinstance(scripts, dict):
                return
            relative = directory.relative_to(root).as_posix()
            relative = '' if relative == '.' else relative.replace('\\', '\\\\').replace('\n', '\\n').replace('\r', '\\r')
            print('[recipe]')
            print('cwd=' + relative)
            if isinstance(scripts.get('build'), str) and scripts['build'].strip():
                print('build=npm run build')
            test = scripts.get('test')
            if isinstance(test, str) and test.strip() and 'Error: no test specified' not in test:
                print('test=npm --node-options=--enable-source-maps test')
            return
        except FileNotFoundError:
            if directory == root:
                return
            directory = directory.parent
        except (OSError, ValueError, UnicodeError, AttributeError):
            return


if __name__ == '__main__':
    suggest(*sys.argv[1:])
