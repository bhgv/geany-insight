# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Prove actual delivery attempts, persisted receiver effects, logical backoff and v1/v2 overlap.
# RU: Проверяет реальные попытки, эффекты получателя, виртуальные задержки и совместную работу v1/v2.

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

INSIGHT = Path(__file__).resolve().parents[1]
CASE = 'Worker loses its acknowledgement'


# EN: Run scenario under root, optionally save reduced, and return the process result and report rows.
# RU: Запускает scenario в root, при необходимости сохраняет reduced, возвращает результат и строки report.
def exercise(root, report, scenario="delivery.json", reduced=None):
    command = [sys.executable, '-I', str(INSIGHT / 'tools' / 'ai_browser_experiment.py'), '--root', str(root),
               '--entry', 'index.html', '--dev', 'node server-v1.cjs', '--scenario', str(root / scenario),
               '--timeout', '65', '--settle', '120', '--report', str(report)]
    if reduced:
        command.extend(('--reduced-scenario', str(reduced)))
    result = subprocess.run(command, cwd=root, timeout=80, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, encoding='utf-8', errors='replace')
    records = [line.split('\t') for line in report.read_text(encoding='utf-8').splitlines()
               if line.startswith('E2E\t')] if report.is_file() else []
    return result, records


# EN: Select records having the named case and event kind in the portable report.
# RU: Выбирает записи сценария и вида события из переносимого отчёта.
def events(records, case, kind):
    return [record for record in records if record[1] == kind and record[2] == case]


# EN: Guard the deliberately broken training worker's result update and write it into path.
# RU: Защищает запись результата учебного воркера и сохраняет правку в path.
def fence(path):
    before = ("db.prepare('UPDATE jobs SET state=?, next_due=?, lease_until=0 WHERE id=?')\n"
              "            .run(state, due, job.id)")
    after = ('db.prepare("UPDATE jobs SET state=?, next_due=?, lease_until=0 WHERE id=? " +\n'
             '                "AND attempt=? AND state=\'sending\' AND lease_until>?")\n'
             '            .run(state, due, job.id, job.attempt, now())')
    source = path.read_text(encoding='utf-8')
    assert before in source
    source = source.replace(before, after, 1)
    path.write_text(source, encoding='utf-8')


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

    # EN: Check matrix outcomes, reproduce a smaller race, then guard writes with the current lease and token.
    # RU: Проверяет матрицу, воспроизводит сокращённую гонку и защищает запись текущей арендой и номером попытки.
    def test_expired_worker_cannot_write_after_fencing(self):
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM') or not shutil.which('node') or subprocess.run(
                ['node', '-e', 'require("node:sqlite")'], capture_output=True).returncode:
            self.skipTest('Set Chromium and use Node with node:sqlite')
        with tempfile.TemporaryDirectory() as work:
            work = Path(work)
            root = work / 'checkout'
            shutil.copytree(INSIGHT / 'examples' / 'browser-delivery', root)
            reduced = work / 'minimal.json'
            status, records = exercise(root, work / 'bad.tsv', 'races.json', reduced)
            self.assertEqual(status.returncode, 1, status.stdout[-6000:])
            plan = json.loads(reduced.read_text(encoding='utf-8'))
            self.assertEqual(len(plan['cases']), 1)
            self.assertNotIn('raceOrders', plan['cases'][0])
            original = json.loads((root / 'races.json').read_text(encoding='utf-8'))['cases'][0]
            selected = next(order for order in original['raceOrders'] if plan['cases'][0]['name'].endswith(order['name']))
            self.assertLess(len(plan['cases'][0]['steps']), len(original['steps']) + len(selected['steps']) - 1)
            self.assertIn('E2E-RACE-PLAN\t1\t', (work / 'bad.tsv').read_text(encoding='utf-8'))
            replay, _ = exercise(root, work / 'replay.tsv', reduced)
            self.assertEqual(replay.returncode, 1, replay.stdout[-6000:])
            self.assertIn('after decisions (actor, attempt, state, outcome)', replay.stdout)
            fence(root / 'race-worker.cjs')
            fixed, events_after = exercise(root, work / 'fixed.tsv', 'races.json')
            self.assertEqual(fixed.returncode, 0, fixed.stdout[-8000:])
            self.assertEqual(len([row for row in events_after if row[1] == 'CASE' and row[5] == '0']), 3)
            self.assertEqual(len([row for row in events_after if row[1] == 'WORKER' and 'first token 1 pending rejected' in row[8]]), 3)
            self.assertEqual(len([row for row in events_after if row[1] == 'WORKER' and 'second token 2 sent accepted' in row[8]]), 3)
            replay, _ = exercise(root, work / 'fixed-replay.tsv', reduced)
            self.assertEqual(replay.returncode, 0, replay.stdout[-8000:])


    # EN: Check generated lease orders, renewal expiry, lost replies, rollback and dead-letter recovery.
    # RU: Проверяет порядки аренды, истечение продления, потерю ответа, откат и восстановление очереди.
    def test_controlled_schedule_transport_and_recovery(self):
        if not os.environ.get('GEANY_INSIGHT_CHROMIUM') or not shutil.which('node') or subprocess.run(
                ['node', '-e', 'require("node:sqlite")'], capture_output=True).returncode:
            self.skipTest('Set Chromium and use Node with node:sqlite')
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            root = folder / 'checkout'
            shutil.copytree(INSIGHT / 'examples' / 'browser-delivery', root)
            broken, rows = exercise(root, folder / 'broken.tsv', 'transport.json')
            self.assertEqual(broken.returncode, 1, broken.stdout[-4000:])
            fault = events(rows, 'Receiver persists before connection loss', 'TRANSPORT')
            self.assertEqual([row[5] for row in fault], ['drop-response'])
            self.assertIn('delivery:unique-effect', broken.stdout)
            self.assertIn('Recover a dead-letter job after three failed sends\t1\t\t0', broken.stdout)
            receiver = root / 'receiver.cjs'
            receiver.write_text(receiver.read_text(encoding='utf-8')
                .replace('effects (id TEXT,', 'effects (id TEXT PRIMARY KEY,')
                .replace('INSERT INTO effects VALUES (?, ?)', 'INSERT INTO effects VALUES (?, ?) ON CONFLICT(id) DO NOTHING'),
                encoding='utf-8')
            fixed, rows = exercise(root, folder / 'fixed.tsv', 'transport.json')
            self.assertEqual(fixed.returncode, 0, fixed.stdout[-4000:])
            switched = [row for row in events(rows, 'Rollback the producer while retaining jobs', 'SERVICE')
                        if row[5] == 'switched']
            self.assertEqual([row[8] for row in switched], ['Server version v2', 'Server version v1'])
            fence(root / 'race-worker.cjs')
            matrix, rows = exercise(root, folder / 'matrix.tsv', 'race-matrix.json')
            self.assertEqual(matrix.returncode, 0, matrix.stdout[-4000:])
            self.assertEqual(len([row for row in rows if row[1] == 'SCHEDULE']), 3)
            lease = events(rows, 'Renew, expire and reject a late renewal', 'INVARIANT')
            self.assertEqual([row[8] for row in lease if 'lease renewal' in row[8]],
                             ['first lease renewal · accepted', 'first lease renewal · rejected'])


if __name__ == '__main__':
    unittest.main(verbosity=2)
