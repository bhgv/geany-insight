# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Exercise portable experiment selection, mutation, branch assembly and evidence on real Git worktrees.
# RU: Проверяет отбор тестов, мутацию, сборку ветки и отчёты на реальных рабочих копиях Git.

import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1] / 'tools'


class Workflow(unittest.TestCase):
    # EN: Run project Git commands in self.root or an explicitly passed directory.
    # RU: Выполняет команды Git в self.root либо в указанной папке.
    def git(self, *args, cwd=None):
        return subprocess.check_output(['git', *args], cwd=cwd or self.root, stderr=subprocess.PIPE, text=True).strip()

    # EN: Create a private source repo and a two-case versioned workflow recipe.
    # RU: Создаёт отдельный Git-репозиторий и версионируемый рецепт с двумя проверками.
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.root = self.folder / 'source'
        self.root.mkdir()
        self.git('init', '-q')
        self.git('config', 'user.email', 'test@example.invalid')
        self.git('config', 'user.name', 'Geany workflow test')
        (self.root / 'one.txt').write_text('working\n')
        (self.root / 'two.txt').write_text('other\n')
        cases = []
        for prefix, valid in (('one', 'working'), ('two', 'other')):
            artifact = self.root / (prefix + '.txt')
            check = 'from pathlib import Path; import sys; sys.exit(int(not Path(sys.argv[1]).read_text().startswith(sys.argv[2])))'
            cases.append({'name': prefix, 'argv': [sys.executable, '-c', check, artifact.name, valid],
                          'paths': [artifact.name], 'samples': 2, 'warmup': 1})
        self.recipe = self.root / 'checks.json'
        self.recipe.write_text(json.dumps({'version': 1, 'cases': cases}))
        self.git('add', '.')
        self.git('commit', '-qm', 'Baseline')
        self.base = self.git('rev-parse', 'HEAD')

    # EN: Execute verb with args and verify the exit code and its portable report.
    # RU: Выполняет verb с args, проверяет код возврата и переносимый отчёт.
    def workflow(self, verb, stem, *args, expected=0, root=None):
        output = self.folder / (stem + '.json')
        result = subprocess.run([sys.executable, '-I', str(TOOLS / 'ai_experiment_workflow.py'), '--root',
                                 str(root or self.root), verb, '--base', self.base, '--recipe', str(self.recipe),
                                 '--out', str(output), '--history', str(self.folder / 'history'), *args],
                                text=True, capture_output=True, timeout=30)
        details = output.read_text() if output.exists() and result.returncode != expected else result.stderr
        self.assertEqual(result.returncode, expected, details)
        return json.loads(output.read_text())

    # EN: Prove selected checks agree across revisions and that an injected regression is caught in a fresh checkout.
    # RU: Подтверждает выбор проверок на двух ревизиях и обнаружение мутации в чистой рабочей копии.
    def test_select_and_mutate(self):
        (self.root / 'one.txt').write_text('working candidate\n')
        self.git('commit', '-qam', 'Candidate')
        report = self.workflow('run', 'compare', '--candidate', 'HEAD')
        self.assertEqual({row['name'] for row in report['rows']}, {'one'})
        self.assertEqual({row['why'] for row in report['rows']}, {'one.txt'})
        for row in report['rows']:
            self.assertEqual(row['metrics']['samples'], 2)
        patch = self.folder / 'mutation.patch'
        patch.write_text('diff --git a/one.txt b/one.txt\n--- a/one.txt\n+++ b/one.txt\n@@ -1 +1 @@\n-working\n+broken\n')
        detection = self.workflow('run', 'mutation', '--mutation', str(patch))
        self.assertEqual(detection['caughtBy'], ['one'])
        result = subprocess.run([sys.executable, '-I', str(TOOLS / 'ai_experiment_evidence.py'), '--format', 'html',
                                 'history', str(self.folder / 'history')], capture_output=True, text=True, check=True)
        self.assertIn('<td>one</td>', result.stdout)
        self.assertEqual((self.root / 'one.txt').read_text(), 'working candidate\n')

    # EN: Assemble files in a bare repo, verify them, and retain the untouched previous head.
    # RU: Собирает файлы в bare-репозитории, проверяет и сохраняет прежний HEAD.
    def test_combine_in_bare_repo(self):
        (self.root / 'one.txt').write_text('working variant\n')
        self.git('commit', '-qam', 'Whole-file variant')
        chosen = self.git('rev-parse', 'HEAD')
        bare = self.folder / 'history.git'
        self.git('clone', '-q', '--bare', str(self.root), str(bare))
        report = self.workflow('combine', 'combine', '--take', chosen + ':one.txt',
                               '--branch', 'combined', root=bare)
        tip = self.git('--git-dir=' + str(bare), 'rev-parse', 'combined')
        self.assertEqual(tip, report['revisions']['combined'])
        self.assertEqual(self.git('--git-dir=' + str(bare), 'show', 'combined:one.txt'), 'working variant')
        self.assertEqual(self.git('--git-dir=' + str(bare), 'rev-parse', 'HEAD'), chosen)
        registered = self.workflow('combine', 'registered', '--take', chosen + ':one.txt',
                                   '--register', 'Reviewed files', root=bare)
        identity = registered['branch'].rsplit('/', 1)[1]
        record = self.folder / 'experiment-records' / (identity + '.ini')
        self.assertIn('name=Reviewed files', record.read_text())
        self.assertEqual((self.folder / 'experiments' / identity / 'one.txt').read_text(), 'working variant\n')


# EN: Check all four transport modes with a local HTTP receiver and confirm the generated schedule is acyclic.
# RU: Проверяет четыре сетевых режима на локальном получателе и отсутствие циклов в сгенерированном порядке.
class Controller(unittest.TestCase):
    # EN: Run a native Node fixture for deterministic scheduling and loopback transport.
    # RU: Запускает Node для проверки перебора событий и локального сетевого прокси.
    @unittest.skipUnless(shutil.which('node'), 'Node is unavailable')
    def test_schedule_and_transport(self):
        script = """
const assert = require('node:assert/strict');
const http = require('node:http');
const {setTimeout: wait} = require('node:timers/promises');
const {generatedOrders} = require(process.argv[1] + '/ai_browser_experiment_schedule.cjs');
const {openTransport} = require(process.argv[1] + '/ai_browser_experiment_transport.cjs');
const groups = [
    {id: 'first', steps: [{action: 'resume-worker'}]},
    {id: 'claim', steps: [{action: 'hold-worker'}]},
    {id: 'second', after: ['claim'], steps: [{action: 'resume-worker'}]}
];
assert.equal(generatedOrders({groups}).length, 3);
assert.throws(() => generatedOrders({groups: [{...groups[1], after: ['second']}, groups[2]]}));
(async () => {
    const received = [];
    const receiver = http.createServer(async (request, response) => {
        let data = '';
        for await (const chunk of request) data += chunk;
        received.push(data);
        response.end('ok');
    });
    await new Promise(resolve => receiver.listen(0, '127.0.0.1', resolve));
    try {
        const origin = 'http://127.0.0.1:' + receiver.address().port;
        for (const mode of ['delay', 'drop-response', 'duplicate', 'reorder']) {
            received.length = 0;
            const relay = await openTransport(origin, {mode, milliseconds: mode === 'reorder' ? 1000 : 25}, () => {});
            const send = body => fetch(relay.origin + '/receive', {
                method: 'POST', body, signal: AbortSignal.timeout(2500)
            }).then(response => response.text());
            try {
                if (mode === 'drop-response') await assert.rejects(send('first'));
                else if (mode === 'reorder') {
                    const first = send('first');
                    await wait(120);
                    await Promise.all([first, send('second')]);
                } else await send('first');
                assert.deepEqual(received, {
                    delay: ['first'], 'drop-response': ['first'], duplicate: ['first', 'first'], reorder: ['second', 'first']
                }[mode]);
                assert.equal(relay.applied(), true);
            } finally {
                await relay.close();
            }
        }
    } finally {
        receiver.closeAllConnections();
        await new Promise(resolve => receiver.close(resolve));
    }
})().catch(error => { console.error(error); process.exitCode = 1; });
"""
        result = subprocess.run(['node', '-e', script, str(TOOLS)], capture_output=True, timeout=15, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == '__main__':
    unittest.main(verbosity=2)
