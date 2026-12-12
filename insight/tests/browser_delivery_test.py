# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Prove actual delivery attempts, persisted receiver effects, logical backoff and v1/v2 overlap.
# RU: Проверяет реальные попытки, эффекты получателя, виртуальные задержки и совместную работу v1/v2.

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

INSIGHT = Path(__file__).resolve().parents[1]
CASE = 'Worker loses its acknowledgement'


# EN: Run the real CLI against root and return its result plus parsed records from the portable report.
# RU: Запускает штатный CLI для root и возвращает результат и разобранные записи переносимого отчёта.
def exercise(root, report):
    command = [sys.executable, '-I', str(INSIGHT / 'tools' / 'ai_browser_experiment.py'), '--root', str(root),
               '--entry', 'index.html', '--dev', 'node server-v1.cjs', '--scenario', str(root / 'delivery.json'),
               '--timeout', '40', '--settle', '120', '--report', str(report)]
    result = subprocess.run(command, cwd=root, timeout=55, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, encoding='utf-8', errors='replace')
    records = [line.split('\t') for line in report.read_text(encoding='utf-8').splitlines()
               if line.startswith('E2E\t')] if report.is_file() else []
    return result, records


# EN: Select records having the named case and event kind in the portable report.
# RU: Выбирает записи сценария и вида события из переносимого отчёта.
def events(records, case, kind):
    return [record for record in records if record[1] == kind and record[2] == case]


class DeliveryFixture(unittest.TestCase):
    # EN: Verify the shipped broken receiver and repeat with a transactionally deduplicating receiver.
    # RU: Воспроизводит дубль получателя из примера и повторяет проверку с транзакционным устранением дублей.
    def test_delivery_recovers_once(self):
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM') or not shutil.which('node') or subprocess.run(
                ['node', '-e', 'require("node:sqlite")'], capture_output=True).returncode:
            self.skipTest('Set Chromium and use Node with node:sqlite')
        with tempfile.TemporaryDirectory() as work:
            root = Path(work) / 'checkout'
            shutil.copytree(INSIGHT / 'examples' / 'browser-delivery', root)
            status, records = exercise(root, Path(work) / 'before.tsv')
            self.assertEqual(status.returncode, 1, status.stdout)
            self.assertEqual([row[8].split(' · ')[-1] for row in events(records, CASE, 'RECEIVER')], ['effects +1', 'effects +1'])
            receiver = root / 'receiver.cjs'
            receiver.write_text(receiver.read_text(encoding='utf-8')
                .replace('effects (id TEXT,', 'effects (id TEXT PRIMARY KEY,')
                .replace('INSERT INTO effects VALUES (?, ?)', 'INSERT INTO effects VALUES (?, ?) ON CONFLICT(id) DO NOTHING'),
                encoding='utf-8')
            status, records = exercise(root, Path(work) / 'after.tsv')
            self.assertEqual(status.returncode, 0, status.stdout)
            delivered = events(records, CASE, 'RECEIVER')
            self.assertEqual([row[8].split(' · ')[-1] for row in delivered], ['effects +1', 'effects +0'])
            fault, = events(records, CASE, 'FAULT')
            self.assertEqual(fault[6], 'worker-v2.cjs')
            self.assertEqual(fault[4], delivered[0][4])
            self.assertEqual(fault[4], delivered[1][4])
            self.assertLessEqual(int(delivered[0][-1]), int(fault[-1]))
            lifecycle = [row for row in events(records, CASE, 'SERVICE') if row[4] == fault[4]]
            self.assertEqual([row[5] for row in lifecycle], ['stopped', 'restarted'])
            self.assertIn('delivery:lease-not-expired GET /state · HTTP 200 · expected 200 · JSON matches', status.stdout)
            backoff = events(records, 'Retry delays and attempt limit', 'RECEIVER')
            self.assertEqual(len(backoff), 3)
            self.assertIn('delivery:limit-still-holds jobs (id, state, attempt) · rows 1/1 · [["order-42-notice","failed",3]]', status.stdout)
            mixed = 'Old server and new worker overlap'
            migration = next(row for row in events(records, mixed, 'MIGRATION') if row[6] == 'queue-v2.sql')
            old = events(records, mixed, 'SERVER')
            self.assertEqual(len(old), 2)
            self.assertLess(int(old[0][-1]), int(migration[-1]))
            self.assertLess(int(migration[-1]), int(old[1][-1]))
            self.assertEqual(len(events(records, mixed, 'RECEIVER')), 2)
            self.assertFalse(any(root.glob('*.sqlite*')))


if __name__ == '__main__':
    unittest.main(verbosity=2)
