#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Checks the local AI share, both credentials, text-only routing and the process lifetime.
# RU: Проверяет общий доступ к ИИ, оба ключа, маршрутизацию текста и завершение процесса.
import base64
import json
from pathlib import Path
import runpy
import subprocess
import sys
import unittest
import urllib.error
import urllib.request

TESTS = Path(__file__).parent
TOOLS = TESTS.parent / 'tools'
REQUEST = runpy.run_path(str(TOOLS / 'ai_client.py'))['request']


class ShareTest(unittest.TestCase):
    # EN: Start a mock upstream with an independent bearer key for self's share.
    # RU: Запускает для self тестовый сервер с собственным ключом Bearer.
    def setUp(self):
        self.upstream = subprocess.Popen([sys.executable, '-I', str(TESTS / 'ai_mock_server.py')],
                                         stdout=subprocess.PIPE)
        self.addCleanup(self.upstream.stdout.close)
        self.addCleanup(self.upstream.wait, 5)
        self.addCleanup(self.upstream.terminate)
        port = int(self.upstream.stdout.readline())
        self.endpoint = f'http://127.0.0.1:{port}/protected'
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    # EN: Start provider on address using upstream or self's fixture. Return process and handshake.
    # RU: Запускает provider на address с upstream или тестовым сервером self. Возвращает процесс и ответ.
    def start_share(self, address='127.0.0.1', provider='lm-studio', upstream=None):
        share = subprocess.Popen([sys.executable, '-I', str(TOOLS / 'ai_share.py')],
                                 stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.addCleanup(share.stdout.close)
        self.addCleanup(share.stdin.close)
        self.addCleanup(share.wait, 5)
        self.addCleanup(share.terminate)
        encoded = [base64.b64encode(text.encode()).decode() for text in
                   (upstream or (self.endpoint, 'home-model', 'home-key'))]
        share.stdin.write(('\t'.join((provider, address, '0', *encoded)) + '\n').encode())
        share.stdin.flush()
        return share, share.stdout.readline().decode().strip().split('\t')

    # EN: Send payload and key to base/path with optional relay hops. Return response bytes.
    # RU: Отправляет payload и key на base/path с необязательным числом hops. Возвращает байты ответа.
    def query(self, base, path, key='', payload=None, hops=None):
        headers = {'Authorization': f'Bearer {key}'} if key else {}
        if hops is not None:
            headers['X-Geany-Share-Hops'] = hops
        data = None
        if payload is not None:
            data = json.dumps(payload).encode('utf-8')
            headers['Content-Type'] = 'application/json'
        request = urllib.request.Request(base + path, data=data, headers=headers)
        with self.opener.open(request, timeout=5) as reply:
            return reply.read()

    # EN: Verify browser assets, authenticated API discovery, chat and reuse by another Geany.
    # RU: Проверяет форму браузера, список моделей с ключом, чат и подключение другого Geany.
    def test_browser_and_geany_clients(self):
        share, (ready, port, key) = self.start_share()
        self.assertEqual(ready, 'READY')
        base = 'http://127.0.0.1:' + port
        self.assertIn(b'id="prompt"', self.query(base, '/'))
        self.assertIn(b'/v1/chat/completions', self.query(base, '/prompt.js'))
        for invalid in ('', 'home-key', 'wrong-key'):
            with self.assertRaises(urllib.error.HTTPError) as error:
                self.query(base, '/v1/models', invalid)
            self.assertEqual(error.exception.code, 401)
        models = json.loads(self.query(base, '/v1/models', key))
        self.assertEqual(models['data'][0]['id'], 'geany-home')
        request = {'model': 'geany-home', 'messages': [{'role': 'user', 'content': 'Sample prompt'}]}
        answer = json.loads(self.query(base, '/v1/chat/completions', key, request))
        self.assertEqual(answer['model'], 'geany-home')
        patch = json.loads(answer['choices'][0]['message']['content'])['replacement']
        self.assertEqual(patch, 'int value = 2;\n')

        data = {'endpoint': base, 'provider': 'geany-share', 'model': 'geany-home', 'key': key}
        self.assertIn('geany-home', REQUEST(dict(data, connection_operation='models'))['explanation'])
        self.assertIn('project JSON passed', REQUEST(dict(data, connection_operation='test'))['explanation'])
        for changes in ({'stream': True}, {'tools': [{'type': 'function'}]}, {'model': 'other'},
                        {'messages': [{'role': 'user', 'content': [{'type': 'image_url',
                                                                     'image_url': {'url': 'https://example.org/a'}}]}]}):
            with self.assertRaises(urllib.error.HTTPError) as error:
                self.query(base, '/v1/chat/completions', key, dict(request, **changes))
            self.assertEqual(error.exception.code, 400)
        self.assertNotIn(b'home-key', json.dumps(answer).encode())
        share.stdin.close()
        self.assertEqual(share.wait(timeout=5), 0)

    # EN: Relay a selected cloud profile and a second Geany connection, enforcing the hop limit.
    # RU: Передаёт запрос в выбранный облачный профиль и другой экземпляр Geany, ограничивая цепочку.
    def test_selected_cloud_and_geany_profiles(self):
        _, (ready, port, key) = self.start_share(provider='openai')
        self.assertEqual(ready, 'READY')
        upstream = ('http://127.0.0.1:' + port, 'geany-home', key)
        _, (ready, port, key) = self.start_share(provider='geany-share', upstream=upstream)
        self.assertEqual(ready, 'READY')
        base = 'http://127.0.0.1:' + port
        request = {'model': 'geany-home', 'messages': [{'role': 'user', 'content': 'Fixture prompt'}]}
        answer = json.loads(self.query(base, '/v1/chat/completions', key, request))
        self.assertEqual(answer['model'], 'geany-home')
        with self.assertRaises(urllib.error.HTTPError) as error:
            self.query(base, '/v1/chat/completions', key, request, hops='3')
        self.assertEqual(error.exception.code, 400)

    # EN: Reject wildcard and public listeners and unknown provider names.
    # RU: Отклоняет публичный и общий адреса и неизвестные имена провайдеров.
    def test_reject_unsafe_configuration(self):
        for address, provider in (('0.0.0.0', 'lm-studio'), ('203.0.113.1', 'lm-studio'),
                                  ('127.0.0.1', 'unknown')):
            with self.subTest(address=address, provider=provider):
                share, line = self.start_share(address, provider)
                self.assertEqual(line, ['INVALID'])
                self.assertEqual(share.wait(timeout=5), 0)


if __name__ == '__main__':
    unittest.main()
