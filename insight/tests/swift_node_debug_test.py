# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Verify real Node observations and the Swift compiler/LLDB DAP adapter contract.
# RU: Проверяет реальные наблюдения Node и обмен с компилятором и LLDB для Swift.
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / 'tools' / 'ai_automatic_debug.py'
SWIFT_FIXTURE = Path(__file__).with_name('swift_dap_fixture.py')


# EN: Run the packaged debugger with the typed observations at entry inside work.
# RU: Запускает поставляемый отладчик с observations для входа entry из work.
def replay(backend, work, entry, observations, arguments=(), env=None):
    command = [sys.executable, '-I', str(SCRIPT), backend, str(work), str(entry), '10', str(len(observations))]
    for file, line, step in observations:
        command.extend((str(file), str(line), step, '0', '0', ''))
    return subprocess.run(command + list(arguments), cwd=work, env=env, capture_output=True, text=True, timeout=16)


class SwiftAndNode(unittest.TestCase):
    # EN: Require Node 22+ for native CDP and TypeScript tests.
    # RU: Требует Node 22+ для проверок CDP и TypeScript.
    def check_node(self):
        node = shutil.which(os.environ.get('GEANY_INSIGHT_NODE', 'node'))
        if not node:
            self.skipTest('Node.js unavailable')
        version = subprocess.check_output([node, '--version'], text=True).strip().removeprefix('v')
        major, minor = (int(value) for value in version.split('.')[:2])
        if major < 22 or (major == 22 and minor < 6):
            self.skipTest('Node.js 22.6+ is required for these fixtures')

    # EN: Observe a line, local value, and following statement in real JS and direct TS.
    # RU: Проверяет строку, переменную и следующий шаг в реальных JS и TS.
    def test_node_and_typescript(self):
        self.check_node()
        for backend, suffix, annotation in (('javascript', 'js', ''), ('typescript', 'ts', ': number')):
            with self.subTest(backend=backend), tempfile.TemporaryDirectory() as name:
                work = Path(name).resolve()
                entry = work / ('source.' + suffix)
                entry.write_text('function compute() {\n let score' + annotation + ' = 1;\n score += 2;\n'
                                 ' console.log(score, process.argv[2]);\n}\ncompute();\n')
                output = replay(backend, work, entry, [(entry, 3, 'inspect'), ('', 0, 'next')], ['with spaces'])
                self.assertEqual(output.returncode, 0, output.stdout + output.stderr)
                self.assertIn(f'{entry}:3', output.stdout)
                self.assertIn('score = 1', output.stdout)
                self.assertIn(f'{entry}:4', output.stdout)
                self.assertIn('score = 3', output.stdout)
                continued = replay(backend, work, entry, [(entry, 3, 'continue')], ['with spaces'])
                self.assertEqual(continued.returncode, 0, continued.stdout + continued.stderr)
                self.assertIn('3 with spaces', continued.stdout)

    # EN: Stop in a successful TypeScript script whose inspector name can be a raw path.
    # RU: Останавливается в успешном сценарии TypeScript, который инспектор может назвать сырым путём.
    def test_typescript_successful_branch(self):
        self.check_node()
        with tempfile.TemporaryDirectory(prefix='node [fixture] ') as name:
            work = Path(name).resolve()
            source = work / 'score.ts'
            source.write_text(
                'function compute() {\n'
                '    const score: number = 2;\n'
                '    if (score !== 2) throw new Error("before repair");\n'
                '    console.log(score);\n'
                '}\ncompute();\n', encoding='utf-8')
            output = replay('typescript', work, source, [(source, 3, 'inspect')])
            self.assertEqual(output.returncode, 0, output.stdout + output.stderr)
            self.assertIn('SOURCE\tscore.ts\t3', output.stdout)
            self.assertIn('score = 2', output.stdout)

    # EN: Set a breakpoint in original TypeScript while running emitted JavaScript with a map.
    # RU: Ставит точку в исходном TypeScript при запуске JavaScript с картой.
    def test_emitted_typescript(self):
        self.check_node()
        with tempfile.TemporaryDirectory() as name:
            work = Path(name).resolve()
            original = work / 'source.ts'
            original.write_text('function run():void {\n\n let score:number = 1;\n score += 2;\n console.log(score);\n}\nrun();\n')
            emitted = work / 'source.js'
            emitted.write_text('function run() {\n let score = 1;\n score += 2;\n console.log(score);\n}\nrun();\n'
                               '//# sourceMappingURL=source.js.map\n')
            (work / 'source.js.map').write_text(json.dumps({'version': 3, 'sources': ['source.ts'],
                'mappings': 'AAAA;AAEA;AACA;AACA;AACA;AACA', 'names': []}))
            main = work / 'main.js'
            main.write_text('require("./source.js");\n')
            output = replay('typescript', work, main, [(original, 4, 'inspect')])
            self.assertEqual(output.returncode, 0, output.stdout + output.stderr)
            self.assertIn(f'{original}:4', output.stdout)
            self.assertIn('score = 1', output.stdout)

    # EN: Exercise Swift source compilation, launch arguments and two framed debugger observations.
    # RU: Проверяет компиляцию Swift, аргументы запуска и два пакетных обмена с отладчиком.
    @unittest.skipUnless(os.name == 'posix', 'Fixture uses POSIX tool launchers')
    def test_swift_dap(self):
        with tempfile.TemporaryDirectory() as name:
            work = Path(name).resolve()
            source = work / 'App.swift'
            source.write_text('var score = 5\nscore += 1\nprint(score)\n')
            environment = dict(os.environ)
            for variable, name in (('GEANY_INSIGHT_SWIFTC', 'swiftc-fixture'), ('GEANY_INSIGHT_LLDB_DAP', 'lldb-dap-fixture')):
                target = work / name
                shutil.copyfile(SWIFT_FIXTURE, target)
                target.chmod(0o700)
                environment[variable] = str(target)
            observed = replay('swift', work, source, [(source, 2, 'inspect'), ('', 0, 'next')],
                              ['argument with spaces'], environment)
            self.assertEqual(observed.returncode, 0, observed.stdout + observed.stderr)
            self.assertIn(f'{source}:2', observed.stdout)
            self.assertIn(f'{source}:3', observed.stdout)
            self.assertIn('score = 7', observed.stdout)
            ran = replay('swift', work, source, [], ['argument with spaces'], environment)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn('Swift fixture ran', ran.stdout)

    # EN: Verify an installed Swift toolchain can run a real program when requested explicitly.
    # RU: Проверяет запуск настоящей программы установленным Swift при явном включении.
    def test_real_swift(self):
        if not os.environ.get('GEANY_RUN_REAL_SWIFT_DEBUG'):
            self.skipTest('Real Swift compiler/LLDB and local process debugging are optional')
        with tempfile.TemporaryDirectory() as name:
            work = Path(name).resolve()
            source = work / 'App.swift'
            source.write_text('var score = 5\nscore += 1\nprint(score)\n')
            observed = replay('swift', work, source, [(source, 2, 'inspect')])
            self.assertEqual(observed.returncode, 0, observed.stdout + observed.stderr)
            self.assertIn(f'{source}:2', observed.stdout)


if __name__ == '__main__':
    unittest.main(verbosity=2)
