# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Exercise SwiftPM branches, npm worker stacks and Chromium source maps through the shipped tools.
# RU: Проверяет ветки SwiftPM, стеки процессов npm и карты Chromium через поставляемые инструменты.
from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile
import unittest


TOOLS = Path(__file__).resolve().parents[1] / 'tools'


# EN: Run a literal command in cwd and return its combined UTF-8 output and status.
# RU: Запускает command в cwd и возвращает общий вывод UTF-8 и статус.
def invoke(cwd, *command):
    return subprocess.run(command, cwd=cwd, timeout=100, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')


# EN: Replay debugger backend on target from root with optional typed observations.
# RU: Повторяет отладку backend для target из root с необязательными observations.
def replay(backend, root, target, observations=()):
    arguments = [sys.executable, '-I', str(TOOLS / 'ai_automatic_debug.py'), backend, str(root),
                 str(target), '20', str(len(observations))]
    for source, line, action in observations:
        arguments.extend((str(source), str(line), action, '0', '0', ''))
    return invoke(root, *arguments)


class Projects(unittest.TestCase):
    # EN: Verify a nested npm package and a mapped stack from a real test worker subprocess.
    # RU: Проверяет вложенный пакет npm и стек настоящего дочернего процесса с картой.
    def test_npm(self):
        if not (shutil.which('npm') and shutil.which('node')):
            self.skipTest('Node and npm are required for a real npm project')
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            package = root / 'packages' / 'app'
            package.mkdir(parents=True)
            (package / 'package.json').write_text(json.dumps({'scripts': {
                'build': 'node -e "console.log(42)"', 'test': 'node run.cjs'}}), encoding='utf-8')
            (package / 'run.cjs').write_text(
                "const { spawnSync } = require('node:child_process');\n"
                "const test = spawnSync(process.execPath, ['worker.cjs'], {stdio: 'inherit'});\n"
                "process.exitCode = test.status;\n", encoding='utf-8')
            (package / 'worker.cjs').write_text(
                "throw new Error('npm worker fixture');\n//# sourceMappingURL=worker.cjs.map\n", encoding='utf-8')
            source = package / 'original.ts'
            source.write_text("\n\nthrow new Error('npm worker fixture');\n", encoding='utf-8')
            (package / 'worker.cjs.map').write_text(json.dumps({
                'version': 3, 'sources': ['original.ts'], 'names': [], 'mappings': 'AAEA'}), encoding='utf-8')
            result = invoke(root, sys.executable, '-I', str(TOOLS / 'ai_project_recipe.py'), str(root),
                            str(source.relative_to(root)))
            self.assertEqual(result.returncode, 0, result.stdout)
            self.assertIn('cwd=packages/app', result.stdout)
            self.assertIn('build=npm run build', result.stdout)
            result = invoke(package, *result.stdout.split('test=', 1)[1].strip().split())
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertIn('original.ts:3:1', result.stdout)

    # EN: Verify Node sampling identifies a project function and reports a navigable source path.
    # RU: Проверяет, что семплы Node находят функцию проекта и путь к исходнику.
    def test_node_cpu(self):
        if not shutil.which('node'):
            self.skipTest('Node is required for profiling')
        available = invoke(Path.cwd(), 'node', '-p',
                           "process.allowedNodeEnvironmentFlags.has('--cpu-prof-dir')")
        if available.stdout.strip() != 'true':
            self.skipTest('Node does not support CPU profiling via NODE_OPTIONS')
        with tempfile.TemporaryDirectory(prefix='node cpu ') as work:
            root = Path(work).resolve()
            (root / 'work.cjs').write_text(
                'function batchScore() {\n'
                '    const start = Date.now();\n'
                '    while (Date.now() - start < 120) {}\n'
                '}\nbatchScore();\n', encoding='utf-8')
            folder = root / 'profiles'
            folder.mkdir()
            profiler = runpy.run_path(str(TOOLS / 'ai_node_profile.py'))['profile']
            previous = Path.cwd()
            output = io.StringIO()
            try:
                os.chdir(root)
                with redirect_stdout(output):
                    captured = profiler(root, ['node', 'work.cjs'], folder)
            finally:
                os.chdir(previous)
            self.assertTrue(captured, output.getvalue())
            self.assertIn('batchScore\twork.cjs\t1', output.getvalue())

    # EN: Verify a real Chromium page reports uncaught errors and stops on mapped TypeScript.
    # RU: Проверяет, что реальная страница Chromium возвращает исключения и точки в TypeScript.
    def test_chromium(self):
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM'):
            self.skipTest('Set GEANY_INSIGHT_CHROMIUM to exercise a real browser')
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            dist = root / 'dist'
            dist.mkdir()
            entry = dist / 'index.html'
            entry.write_text('<!doctype html><script type=module src="site.js"></script>', encoding='utf-8')
            (dist / 'site.js').write_text(
                'function compute() {\n let score = 1;\n score += 2;\n console.log(score);\n'
                ' throw new Error("browser repair fixture");\n}\ncompute();\n'
                '//# sourceMappingURL=site.js.map\n', encoding='utf-8')
            (dist / 'site.js.map').write_text(json.dumps({
                'version': 3, 'sources': ['../site.ts'], 'names': [],
                'mappings': 'AAAA;AAEA;AACA;AACA;AACA;AACA;AACA'}), encoding='utf-8')
            source = root / 'site.ts'
            source.write_text(
                'function compute(): void {\n\n let score: number = 1;\n score += 2;\n console.log(score);\n'
                ' throw new Error("browser repair fixture");\n}\ncompute();\n', encoding='utf-8')
            failed = replay('chromium', root, entry)
            self.assertEqual(failed.returncode, 1, failed.stdout)
            self.assertIn('browser repair fixture', failed.stdout)
            self.assertIn('SOURCE\tsite.ts\t6', failed.stdout)
            probe = replay('chromium', root, entry, [(source, 4, 'inspect'), ('', 0, 'next')])
            self.assertEqual(probe.returncode, 0, probe.stdout)
            self.assertIn('SOURCE\tsite.ts\t4', probe.stdout)
            self.assertIn('score = 1', probe.stdout)
            self.assertIn('score = 3', probe.stdout)
            (dist / 'site.js').write_text('console.log("repaired browser fixture");\n', encoding='utf-8')
            repaired = replay('chromium', root, entry)
            self.assertEqual(repaired.returncode, 0, repaired.stdout)
            self.assertIn('repaired browser fixture', repaired.stdout)

    # EN: Verify the recorder with trusted Chromium input while keeping password values out of the recording.
    # RU: Проверяет запись доверенного ввода Chromium и отсутствие пароля в сценарии.
    def test_browser_record(self):
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM'):
            self.skipTest('Set GEANY_INSIGHT_CHROMIUM to exercise a real browser')
        result = invoke(TOOLS.parent, 'node', str(Path(__file__).with_name('browser_record_fixture.cjs').resolve()))
        self.assertEqual(result.returncode, 0, result.stdout)

    # EN: Run a development server and compare a failed and an independent passing case before and after repair.
    # RU: Запускает dev-сервер и сравнивает сбой и независимый успешный сценарий до и после исправления.
    def test_browser_form_suite(self):
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM'):
            self.skipTest('Set GEANY_INSIGHT_CHROMIUM to exercise a real browser')
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            entry = root / 'package.json'
            entry.write_text('{"name":"web-fixture"}', encoding='utf-8')
            (root / 'index.html').write_text(
                '<!doctype html><h1 id="title">Web form</h1><form><input id="name">'
                '<button id="submit">Submit</button></form><p id="result"></p>'
                '<script src="/form.js"></script>', encoding='utf-8')
            server = root / 'server.cjs'
            server.write_text(
                "const fs = require('node:fs');\n"
                "require('node:http').createServer((req, res) => {\n"
                " const script = req.url === '/form.js';\n"
                " res.setHeader('content-type', script ? 'text/javascript' : 'text/html');\n"
                " res.end(fs.readFileSync(script ? 'form.js' : 'index.html'));\n"
                "}).listen(Number(process.env.PORT), '127.0.0.1');\n", encoding='utf-8')
            source = root / 'form.js'
            broken = ("document.querySelector('form').addEventListener('submit', event => {\n"
                      " event.preventDefault();\n throw new Error('test form failure');\n});\n")
            source.write_text(broken, encoding='utf-8')
            suite = root / 'scenario.json'
            suite.write_text(json.dumps({'version': 1, 'cases': [
                {'name': 'Submit', 'steps': [
                    {'action': 'fill', 'selector': '#name', 'value': 'Ada'},
                    {'action': 'click', 'selector': '#submit'},
                    {'action': 'text', 'selector': '#result', 'value': 'Ada'}]},
                {'name': 'Title', 'repeat': 2,
                 'steps': [{'action': 'text', 'selector': '#title', 'value': 'Web form'}]}]}), encoding='utf-8')
            args = [sys.executable, '-I', str(TOOLS / 'ai_automatic_debug.py'), 'chromium', str(root),
                    str(entry), '20', '0', '120', '--dev', 'node server.cjs', '--route', '/', '--scenario', str(suite)]
            failed = invoke(root, *args)
            self.assertEqual(failed.returncode, 1, failed.stdout)
            self.assertIn('Browser step 2: Error: test form failure', failed.stdout)
            self.assertIn('SOURCE\tform.js\t3', failed.stdout)
            self.assertIn('BROWSER-CASE\tTitle\t0\t', failed.stdout)
            source.write_text(broken.replace("throw new Error('test form failure');",
                "document.querySelector('#result').textContent = document.querySelector('#name').value;"), encoding='utf-8')
            passed = invoke(root, *args)
            self.assertEqual(passed.returncode, 0, passed.stdout)
            self.assertIn('BROWSER-CASE\tSubmit\t0\t', passed.stdout)
            self.assertRegex(passed.stdout, r'BROWSER-CASE\tTitle\t0\t\d+,\d+')

    # EN: Discover duplicate requests, verify final DOM/field contracts, and collect executed function evidence.
    # RU: Выявляет лишние запросы, проверяет DOM и поле и собирает сведения о выполненной функции.
    def test_browser_side_effects_and_mutations(self):
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM'):
            self.skipTest('Set GEANY_INSIGHT_CHROMIUM to exercise a real browser')
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            entry = root / 'package.json'
            entry.write_text('{}', encoding='utf-8')
            (root / 'index.html').write_text('<!doctype html><form><input id="name"><button id="send">Go</button>'
                '</form><p id="status"></p><div id="rows"></div><script src="/form.js"></script>', encoding='utf-8')
            (root / 'server.cjs').write_text(
                "const fs = require('node:fs');\nlet retry = 0;\n"
                "require('node:http').createServer((req, res) => {\n"
                " if (req.method === 'POST' && ['/save', '/retry'].includes(req.url)) {\n"
                "   res.statusCode = req.url === '/save' || retry++ === 0 ? 503 : 200;\n"
                "   setTimeout(() => res.end('reply'), 100); return;\n"
                " }\n"
                " const script = req.url === '/form.js';\n"
                " res.setHeader('content-type', script ? 'text/javascript' : 'text/html');\n"
                " res.end(fs.readFileSync(script ? 'form.js' : 'index.html'));\n"
                "}).listen(Number(process.env.PORT), '127.0.0.1');\n", encoding='utf-8')
            source = root / 'form.js'
            broken = ("let busy = false;\n"
                      "async function submit(event) {\n"
                      " event.preventDefault();\n"
                      " const endpoint = document.querySelector('#name').value === 'Retry' ? '/retry' : '/save';\n"
                      " const response = await fetch(endpoint, {method:'POST'});\n"
                      " document.querySelector('#status').textContent = response.ok ? 'Saved' : 'Retry';\n"
                      " if (response.ok) document.querySelector('#rows').append(document.createElement('span'));\n"
                      " busy = false;\n}\n"
                      "document.querySelector('form').addEventListener('submit', submit);\n")
            source.write_text(broken, encoding='utf-8')
            scenario = root / 'scenario.json'
            scenario.write_text(json.dumps({'version': 1, 'cases': [{
                'name': 'Save', 'steps': [{'action': 'fill', 'selector': '#name', 'value': 'Ada'},
                                          {'action': 'click', 'selector': '#send'}],
                'allowHttp': [{'path': '/save', 'status': 503}],
                'checks': [{'kind': 'request-count', 'method': 'POST', 'path': '/save', 'count': 1},
                           {'kind': 'element-count', 'selector': '#rows span', 'count': 0},
                           {'kind': 'field-value', 'selector': '#name', 'value': 'Ada'}]}]}), encoding='utf-8')
            suite = root / 'variants.json'
            generate = invoke(root, sys.executable, '-I', str(TOOLS / 'ai_reduce_browser_scenario.py'),
                              str(scenario), 'Save', '--variants', str(suite))
            self.assertEqual(generate.returncode, 0, generate.stdout)
            self.assertEqual(len(json.loads(suite.read_text(encoding='utf-8'))['cases']), 6)
            args = [sys.executable, '-I', str(TOOLS / 'ai_automatic_debug.py'), 'chromium', str(root), str(entry),
                    '30', '0', '300', '--dev', 'node server.cjs', '--scenario', str(suite), '--coverage']
            failed = invoke(root, *args)
            self.assertEqual(failed.returncode, 1, failed.stdout)
            self.assertIn('request-count · POST /save · expected 1, observed 2', failed.stdout)
            self.assertIn('BROWSER-COVERAGE\t5. Double submission\tform.js\t2\tsubmit', failed.stdout)
            source.write_text(broken.replace(" const response", " if (busy) return; busy = true;\n const response"), encoding='utf-8')
            plan = json.loads(suite.read_text(encoding='utf-8'))
            plan['cases'].append({'name': 'Retry after error', 'steps': [
                {'action': 'fill', 'selector': '#name', 'value': 'Retry'},
                {'action': 'click', 'selector': '#send'},
                {'action': 'text', 'selector': '#status', 'value': 'Retry'},
                {'action': 'click', 'selector': '#send'},
                {'action': 'text', 'selector': '#status', 'value': 'Saved'}],
                'allowHttp': [{'path': '/retry', 'status': 503}],
                'checks': [{'kind': 'request-count', 'method': 'POST', 'path': '/retry', 'count': 2},
                           {'kind': 'element-count', 'selector': '#rows span', 'count': 1},
                           {'kind': 'field-value', 'selector': '#name', 'value': 'Retry'}]})
            suite.write_text(json.dumps(plan), encoding='utf-8')
            passed = invoke(root, *args)
            self.assertEqual(passed.returncode, 0, passed.stdout)
            self.assertIn('BROWSER-CASE\tRetry after error\t0\t', passed.stdout)
            self.assertIn('BROWSER-CASE\t5. Double submission\t0\t', passed.stdout)
            self.assertIn('BROWSER-CASE\t6. Slow responses\t0\t', passed.stdout)

    # EN: Replay one shipped database fixture before/after repair; assert isolation, trace IDs and CLI parity.
    # RU: Повторяет поставляемую схему БД до и после исправления, проверяет изоляцию, ID и общий запуск.
    def test_isolated_browser_experiment(self):
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM'):
            self.skipTest('Set GEANY_INSIGHT_CHROMIUM to exercise a real browser')
        if not shutil.which('node') or subprocess.run(['node', '-e', 'require("node:sqlite")'],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
            self.skipTest('Use the tutorial Node runtime with node:sqlite')
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve() / 'checkout'
            shutil.copytree(TOOLS.parent / 'examples' / 'browser-e2e', root)
            scenario = root / 'experiment.json'
            cli = [sys.executable, '-I', str(TOOLS / 'ai_browser_experiment.py'), '--root', str(root),
                   '--entry', 'index.html', '--dev', 'node server.cjs', '--scenario', str(scenario),
                   '--revision', 'a' * 40, '--timeout', '35', '--settle', '120']
            broken_report = Path(work) / 'broken.tsv'
            broken = invoke(root, *cli, '--report', str(broken_report))
            self.assertEqual(broken.returncode, 1, broken.stdout)
            self.assertIn('rows 3/2', broken.stdout)
            self.assertIn('before GET /entries · HTTP 200 · expected 200 · JSON matches', broken.stdout)
            report = broken_report.read_text(encoding='utf-8')
            self.assertEqual(report.count('before entries (key) · rows 1/1'), 4, report)
            self.assertIn('E2E\tCASE\tRejected key preserves data\t1\t\t0\t', report)
            self.assertTrue(report.startswith('E2E-REPORT\t1\t' + 'a' * 40 + '\t'))
            events = [row.split('\t', 8) for row in report.splitlines() if row.startswith('E2E\t')]
            tabs = [row for row in events if row[1] == 'BROWSER' and row[3] == '1' and row[2].startswith('Two tabs')]
            self.assertEqual(len(tabs), 2)
            self.assertEqual({row[-1].split(' · ')[0] for row in tabs}, {'left', 'right'})
            for row in tabs:
                self.assertTrue(row[4])
                self.assertEqual({entry[5] for entry in events if entry[1] == 'SERVER' and entry[4] == row[4]},
                                 {'handler', 'database'})
            aborted = next(row for row in events if row[1] == 'BROWSER' and row[2] == 'Reload and retry' and '1 click' in row[-1])
            self.assertTrue(aborted[4])
            self.assertTrue(any(row[1] == 'SERVER' and row[4] == aborted[4] for row in events), report)
            source = root / 'server.cjs'
            source.write_text(source.read_text(encoding='utf-8').replace(
                "const insert = database.prepare('INSERT INTO entries (key) VALUES (?)');",
                "database.exec('CREATE UNIQUE INDEX one_entry ON entries (key)');\n"
                "const insert = database.prepare('INSERT INTO entries (key) VALUES (?) ON CONFLICT(key) DO NOTHING');"),
                encoding='utf-8')
            fixed_report = Path(work) / 'fixed.tsv'
            fixed = invoke(root, *cli, '--report', str(fixed_report))
            self.assertEqual(fixed.returncode, 0, fixed.stdout)
            self.assertEqual(fixed_report.read_text(encoding='utf-8').count('after entries (key) · rows 2/2'), 3)
            editor = invoke(root, sys.executable, '-I', str(TOOLS / 'ai_automatic_debug.py'), 'chromium', str(root),
                            str(root / 'index.html'), '35', '0', '120', '--dev', 'node server.cjs', '--scenario', str(scenario))
            self.assertEqual(editor.returncode, 0, editor.stdout)
            self.assertIn('E2E-END\t0', editor.stdout)
            self.assertFalse(any(root.glob('*.sqlite*')))

    # EN: Verify exact fault ordering, stable recovered order ID and one queued notification after the repair.
    # RU: Проверяет порядок сбоя, сохранённый ID и одну запись очереди после исправления.
    def test_browser_sqlite_recovery(self):
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM') or not shutil.which('node') or subprocess.run(
                ['node', '-e', 'require("node:sqlite")'], capture_output=True).returncode:
            self.skipTest('Set Chromium and use Node with node:sqlite')
        with tempfile.TemporaryDirectory() as work:
            root = Path(work) / 'checkout'
            shutil.copytree(TOOLS.parent / 'examples' / 'browser-recovery', root)
            args = [sys.executable, '-I', str(TOOLS / 'ai_browser_experiment.py'), '--root', str(root),
                    '--entry', 'index.html', '--dev', 'node server.cjs', '--scenario', str(root / 'sqlite-recovery.json'),
                    '--settle', '120', '--timeout', '35', '--report']
            broken = invoke(root, *args, str(Path(work) / 'before.tsv'))
            self.assertEqual(broken.returncode, 1, broken.stdout)
            self.assertIn('after outbox (id, key) · rows 2/1', broken.stdout)
            self.assertIn('BROWSER-CASE\tbefore-write\t0\t', broken.stdout)
            source = root / 'server.cjs'
            code = source.read_text(encoding='utf-8').replace("    db.exec('BEGIN IMMEDIATE');\n    try {",
                "    db.exec('BEGIN IMMEDIATE');\n    try {\n"
                "        const saved = db.prepare('SELECT id FROM entries WHERE key = ?').get(key);\n"
                "        if (saved) { db.exec('COMMIT'); return saved; }", 1)
            source.write_text(code, encoding='utf-8')
            report = Path(work) / 'after.tsv'
            fixed = invoke(root, *args, str(report))
            self.assertEqual(fixed.returncode, 0, fixed.stdout)
            self.assertEqual(fixed.stdout.count('after outbox (id, key) · rows 1/1'), 3)
            timeline = [line.split('\t') for line in report.read_text(encoding='utf-8').splitlines()
                        if line.startswith('E2E\t') and line.split('\t')[2] == 'after-commit']
            self.assertEqual([int(row[-1]) for row in timeline], sorted(int(row[-1]) for row in timeline))
            fault = next(row for row in timeline if row[1] == 'FAULT')
            self.assertTrue(fault[4])
            self.assertEqual(fault[6], 'server.cjs')
            events = [row[5] for row in timeline if row[4] == fault[4]]
            self.assertLess(events.index('database'), events.index('reached'))
            self.assertLess(events.index('stopped'), events.index('restarted'))

    # EN: Migrate a real private PostgreSQL database and retain its old row through the same restart contract.
    # RU: Мигрирует настоящую временную PostgreSQL и проверяет старую запись после перезапуска.
    def test_browser_postgres_recovery(self):
        folder = os.environ.get('GEANY_INSIGHT_POSTGRES_BIN')
        initdb = Path(folder) / ('initdb.exe' if os.name == 'nt' else 'initdb') if folder else shutil.which('initdb')
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM') or not initdb or not Path(initdb).is_file():
            self.skipTest('Set Chromium and GEANY_INSIGHT_POSTGRES_BIN for a private PostgreSQL cluster')
        with tempfile.TemporaryDirectory() as work:
            root = Path(work) / 'checkout'
            shutil.copytree(TOOLS.parent / 'examples' / 'browser-recovery', root)
            args = [sys.executable, '-I', str(TOOLS / 'ai_browser_experiment.py'), '--root', str(root),
                    '--entry', 'index.html', '--dev', 'node server.cjs', '--scenario', str(root / 'postgres-recovery.json'),
                    '--settle', '120', '--timeout', '35', '--report']
            clean = invoke(root, *args, str(Path(work) / 'success.tsv'))
            self.assertEqual(clean.returncode, 0, clean.stdout)
            self.assertIn('migrated entries (id, key, label) · rows 1/1 · [[1,"seed","legacy"]]', clean.stdout)
            self.assertIn('MIGRATION\tafter-commit\t1\t\tpass\tpostgres-upgrade.sql', clean.stdout)
            self.assertIn('after outbox (id, key) · rows 1/1', clean.stdout)
            migration = root / 'postgres-upgrade.sql'
            migration.write_text(migration.read_text(encoding='utf-8') + '\nSELECT invalid_fixture_column;\n', encoding='utf-8')
            failed = invoke(root, *args, str(Path(work) / 'failed.tsv'))
            self.assertEqual(failed.returncode, 1, failed.stdout)
            self.assertIn('MIGRATION\tafter-commit\t1\t\tfail\tpostgres-upgrade.sql', failed.stdout)
            self.assertNotIn('Test server ready', failed.stdout)

    # EN: Preserve literal arguments and report both successful and failing commands in a test matrix.
    # RU: Сохраняет буквальные аргументы и показывает успешные и неуспешные команды матрицы тестов.
    def test_command_matrix(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            suite = root / 'matrix.json'
            suite.write_text(json.dumps({'version': 1, 'cases': [
                {'name': 'One failure', 'argv': [sys.executable, '-c', 'raise SystemExit(4)']},
                {'name': 'Two repeats', 'repeat': 2, 'env': {'FIXTURE_PROFILE': 'release'},
                 'prepare': [sys.executable, '-c', 'from pathlib import Path; Path("ready").touch()'],
                 'version': [sys.executable, '-c', 'import os; print(os.environ["FIXTURE_PROFILE"])'],
                 'argv': [sys.executable, '-c',
                          'import os, sys; from pathlib import Path; assert Path("ready").exists(); '
                          'assert os.environ["FIXTURE_PROFILE"] == "release" and sys.argv[1] == "one argument"',
                          'one argument']}
            ]}), encoding='utf-8')
            result = invoke(root, sys.executable, '-I', str(TOOLS / 'ai_case_matrix.py'), str(suite), '10')
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertRegex(result.stdout, r'CASE\tOne failure\t4\t\d+')
            self.assertRegex(result.stdout, r'CASE\tTwo repeats\t0\t\d+,\d+')
            self.assertIn('CASE-ENV\tTwo repeats\trelease', result.stdout)

    # EN: Build and verify two Git revisions of a real SwiftPM package under a matching LLDB.
    # RU: Собирает и проверяет две Git-версии настоящего SwiftPM пакета в подходящем LLDB.
    def test_swiftpm(self):
        if not os.environ.get('GEANY_RUN_REAL_SWIFT_DEBUG'):
            self.skipTest('Set GEANY_RUN_REAL_SWIFT_DEBUG for the real Swift toolchain')
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            source = self.write_swift_demo(root)
            for args in (('init', '-q'), ('add', '.'), ('commit', '-qm', 'Baseline')):
                git = invoke(root, 'git', '-c', 'user.email=fixture@example.invalid',
                             '-c', 'user.name=Local fixture', *args)
                self.assertEqual(git.returncode, 0, git.stdout)
            baseline = invoke(root, 'git', 'rev-parse', 'HEAD').stdout.strip()
            self.swift_build(root)
            failed = replay('swift', root, root / '.build' / 'debug' / 'Demo')
            self.assertNotEqual(failed.returncode, 0, failed.stdout)
            self.assertIn('Score.swift', failed.stdout)
            self.assertIn('fixture SwiftPM crash', failed.stdout)
            original = source.read_text(encoding='utf-8')
            git = invoke(root, 'git', 'switch', '-qc', 'repair')
            self.assertEqual(git.returncode, 0, git.stdout)
            source.write_text(original.replace('seed: Int = 1', 'seed: Int = 2'), encoding='utf-8')
            git = invoke(root, 'git', '-c', 'user.email=fixture@example.invalid',
                         '-c', 'user.name=Local fixture', 'commit', '-qam', 'Repair')
            self.assertEqual(git.returncode, 0, git.stdout)
            self.swift_build(root)
            passed = replay('swift', root, root / '.build' / 'debug' / 'Demo')
            self.assertEqual(passed.returncode, 0, passed.stdout)
            self.assertIn('SwiftPM result 2', passed.stdout)
            observed = replay('swift', root, root / '.build' / 'debug' / 'Demo', [(source, 3, 'inspect')])
            self.assertEqual(observed.returncode, 0, observed.stdout)
            self.assertIn(f'{source}:3', observed.stdout)
            self.assertIn('value', observed.stdout)
            self.assertEqual(invoke(root, 'git', 'show', f'{baseline}:Sources/Demo/Score.swift').stdout, original)

    # EN: Write the dependency-free Swift package in root and return its original failing source.
    # RU: Записывает в root пакет Swift без зависимостей и возвращает файл с исходным падением.
    def write_swift_demo(self, root):
        (root / 'Package.swift').write_text(
            '// swift-tools-version: 5.9\nimport PackageDescription\n'
            'let package = Package(name: "Demo", targets: [.executableTarget(name: "Demo")])\n', encoding='utf-8')
        folder = root / 'Sources' / 'Demo'
        folder.mkdir(parents=True)
        (folder / 'main.swift').write_text('print("SwiftPM result \\(score())")\n', encoding='utf-8')
        source = folder / 'Score.swift'
        source.write_text('func score(seed: Int = 1) -> Int {\n'
                          '    let value = seed\n    precondition(value == 2, "fixture SwiftPM crash")\n'
                          '    return value\n}\n', encoding='utf-8')
        return source

    # EN: Build the Swift package in root and preserve compiler diagnostics on failure.
    # RU: Собирает пакет Swift из root и сохраняет диагностику при сбое.
    def swift_build(self, root):
        result = invoke(root, 'swift', 'build', '-c', 'debug')
        self.assertEqual(result.returncode, 0, result.stdout)


if __name__ == '__main__':
    unittest.main(verbosity=2)
