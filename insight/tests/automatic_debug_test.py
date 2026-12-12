# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Exercise local automatic debugger backends and capture a controlled GDB hang.
# RU: Проверяет локальные отладчики автоматики и сбор стека при контролируемом зависании GDB.
import os
import runpy
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


TOOLS = Path(__file__).resolve().parents[1] / 'tools'
MOCK = Path(__file__).with_name('automatic_tools_fixture.py').resolve()


class AutomaticDebug(unittest.TestCase):
    # EN: Run backend on source with steps in a fresh checkout-shaped folder.
    # RU: Запускает backend для source с steps в папке, имитирующей копию проекта.
    def run_backend(self, backend, name, source, steps, *arguments, limit=8):
        with tempfile.TemporaryDirectory() as work:
            checkout = Path(work).resolve()
            path = checkout / name
            path.write_text(source)
            observations = []
            for line, step, variable in steps:
                observations.extend((str(path) if line else '', str(line), step, '0', '0', variable))
            result = subprocess.run(
                [sys.executable, '-I', str(TOOLS / 'ai_automatic_debug.py'), backend, str(checkout),
                 str(path), str(limit), str(len(steps)), *observations, *arguments],
                cwd=checkout, timeout=limit + 6, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            return result.stdout

    # EN: Verify Python observation, local variables and the next line.
    # RU: Проверяет наблюдение, локальные переменные и следующий шаг Python.
    def test_python(self):
        output = self.run_backend('python', 'test.py', 'value = 1\nvalue += 2\nprint(value)\n',
                                  [(2, 'inspect', ''), (0, 'next', '')])
        self.assertIn('test.py:2', output)
        self.assertIn('value = 1', output)
        self.assertIn('value = 3', output)

    # EN: Verify Lua source lines and locals when a supported runtime is installed.
    # RU: Проверяет строки Lua и локальные значения при наличии интерпретатора.
    def test_lua(self):
        if not any(shutil.which(name) for name in ('lua', 'lua5.4', 'lua5.3', 'luajit')):
            self.skipTest('Lua runtime is unavailable')
        output = self.run_backend('lua', 'test.lua', 'local value = 1\nvalue = value + 2\nprint(value)\n',
                                  [(2, 'inspect', ''), (0, 'next', '')])
        self.assertIn('test.lua:2', output)
        self.assertIn('value = 1', output)
        self.assertIn('value = 3', output)

    # EN: Verify Bash and ash using the same Geany statement-control protocol.
    # RU: Проверяет Bash и ash через общий протокол управления командами Geany.
    def test_shells(self):
        for backend in ('bash', 'ash'):
            if not (shutil.which(backend) or backend == 'ash' and shutil.which('busybox')):
                continue
            with self.subTest(backend=backend):
                output = self.run_backend(backend, 'test.sh', 'value=old\nvalue=new\nprintf "%s\\n" "$value"\n',
                                          [(2, 'inspect', 'value'), (0, 'next', 'value')])
                self.assertIn('test.sh:2', output)
                self.assertIn('test.sh:3', output)
                self.assertIn('old', output)
                self.assertIn('new', output)

    # EN: Exercise JDI stepping and argument forwarding on a JDK with a local debugger connector.
    # RU: Проверяет шаги JDI и передачу аргументов в JDK с локальным соединением.
    def test_java(self):
        java = shutil.which('java')
        if not java:
            self.skipTest('JDK is unavailable')
        modules = subprocess.run([java, '--list-modules'], timeout=5, capture_output=True, text=True)
        if 'jdk.jdi' not in modules.stdout or 'jdk.compiler' not in modules.stdout:
            self.skipTest('JDK debugger and compiler are unavailable')
        source = ('class Main {\n  public static void main(String[] args) {\n'
                  '    String value = args[0];\n    System.out.println(value);\n  }\n}\n')
        output = self.run_backend('java', 'Main.java', source, [(4, 'inspect', '')], 'fixture argument', limit=15)
        self.assertIn('Main.java:4', output)
        self.assertIn('fixture argument', output)

    # EN: Keep Callgrind exclusive work and skip the aggregate cost of a callee.
    # RU: Берёт только собственную стоимость Callgrind без агрегированных затрат вызова.
    def test_instruction_profile(self):
        parse = runpy.run_path(str(TOOLS / 'ai_automatic_profile.py'))['instruction_sites']
        with tempfile.TemporaryDirectory() as work:
            data = Path(work) / 'callgrind.1'
            data.write_text('fl=calc.c\nfn=score\n5 700\ncfn=helper\ncalls=2 8\n5 900\n6 300\n')
            self.assertEqual(parse(data), {('score', 'calc.c', 5): 700, ('score', 'calc.c', 6): 300})

    # EN: Verify MI interruption and stack collection after a controlled unresponsive run.
    # RU: Проверяет прерывание MI и сбор стека при зависании тестового запуска.
    @unittest.skipUnless(os.name == "posix", "Fixture uses a POSIX tool launcher")
    def test_gdb_timeout(self):
        with tempfile.TemporaryDirectory() as work:
            checkout = Path(work).resolve()
            gdb = checkout / 'gdb'
            shutil.copyfile(MOCK, gdb)
            gdb.chmod(0o700)
            environment = dict(os.environ, GEANY_FIXTURE_GDB_HANG='1', PATH=work+os.pathsep+os.environ['PATH'])
            output = subprocess.run([sys.executable, '-I', str(TOOLS / 'ai_automatic_debug.py'),
                                     'gdb', work, sys.executable, '1', '0'],
                                    cwd=work, env=environment, timeout=8, capture_output=True, text=True)
            self.assertEqual(output.returncode, 124, output.stdout + output.stderr)
            self.assertIn('Stack thread 1:', output.stdout)
            self.assertIn('signal-name="SIGINT"', output.stdout)


if __name__ == '__main__':
    unittest.main(verbosity=2)
