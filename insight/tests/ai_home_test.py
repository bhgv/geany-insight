#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Tests home AI provider routing, model discovery and privacy against fixture servers.
# RU: Проверяет маршрутизацию, выбор моделей и приватность домашних подключений на тестовых серверах.
import os
from pathlib import Path
import runpy
import subprocess
import sys
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from unittest.mock import patch

REQUEST = runpy.run_path(str(Path(__file__).parents[1] / 'tools' / 'ai_client.py'))['request']
ROUTES = REQUEST.__globals__['PROVIDER']['routes']


class ProxySpy(BaseHTTPRequestHandler):
    # EN: Record a proxy hit on self and decline the POST.
    # RU: Записывает обращение к прокси self и отклоняет POST.
    def do_POST(self):
        self.server.hits += 1
        self.send_error(500)

    do_GET = do_POST

    # EN: Discard access logs for format and args. self is the proxy handler.
    # RU: Не записывает журнал format и args для обработчика прокси self.
    def log_message(self, format, *args):
        pass


class HomeProviders(unittest.TestCase):
    # EN: Start the compatible fixture and separate proxy spy for cls.
    # RU: Запускает совместимый сервер и отдельный контрольный прокси для cls.
    @classmethod
    def setUpClass(cls):
        server = Path(__file__).with_name('ai_mock_server.py')
        cls.fixture = subprocess.Popen([sys.executable, '-I', str(server)], stdout=subprocess.PIPE, text=True)
        cls.addClassCleanup(cls.fixture.stdout.close)
        cls.addClassCleanup(cls.fixture.wait)
        cls.addClassCleanup(cls.fixture.terminate)
        cls.base = f'http://127.0.0.1:{int(cls.fixture.stdout.readline())}'
        cls.spy = ThreadingHTTPServer(('127.0.0.1', 0), ProxySpy)
        cls.spy.hits = 0
        cls.thread = threading.Thread(target=cls.spy.serve_forever, daemon=True)
        cls.thread.start()
        cls.addClassCleanup(cls.thread.join)
        cls.addClassCleanup(cls.spy.server_close)
        cls.addClassCleanup(cls.spy.shutdown)

    # EN: Build a home API request for provider and optional overrides in values.
    # RU: Формирует запрос для домашнего provider с изменениями из values.
    def data(self, provider, **values):
        return dict({'endpoint': self.base, 'provider': provider, 'model': 'home-model', 'key': '',
                     'question': 'Correct the compiler error.', 'location': 'source.c',
                     'code': 'int value = 1', 'context': 'error: expected semicolon'}, **values)

    # EN: Verify discovery, redirects off, proxy bypass and test prompts on all three providers.
    # RU: Проверяет список моделей, запрет перенаправлений, обход прокси и пробный запрос у трёх провайдеров.
    def test_connections(self):
        proxy = f'http://127.0.0.1:{self.spy.server_port}'
        environment = {'http_proxy': proxy, 'https_proxy': proxy, 'all_proxy': proxy, 'no_proxy': ''}
        with patch.dict(os.environ, environment):
            for provider in ('lm-studio', 'strata', 'ollama'):
                with self.subTest(provider=provider):
                    listed = REQUEST(self.data(provider, model='', connection_operation='models'))
                    self.assertIn('home-model', listed['explanation'].splitlines())
                    if provider == 'ollama':
                        self.assertNotIn('think:cloud', listed['explanation'])
                        self.assertNotIn('proxy-alias', listed['explanation'])
                    test = REQUEST(self.data(provider, connection_operation='test'))
                    self.assertIn('project JSON passed', test['explanation'])
                    self.assertIn('Regression test format passed', test['explanation'])
                    self.assertIn('Debugger request format passed', test['explanation'])
                    self.assertTrue(REQUEST(self.data(provider))['has_replacement'])
                    with self.assertRaisesRegex(ValueError, 'redirect'):
                        REQUEST(self.data(provider, endpoint=self.base + '/redirect/v1',
                                          connection_operation='models'))
                    if provider == 'lm-studio':
                        with self.assertRaisesRegex(ValueError, 'redirect'):
                            REQUEST(self.data(provider, endpoint=self.base + '/redirect'))
        self.assertEqual(self.spy.hits, 0)

    # EN: Check rejection of missing models, remote Ollama aliases and unsupported capabilities.
    # RU: Проверяет отказ для отсутствующих моделей, облачных псевдонимов Ollama и несовместимых возможностей.
    def test_missing_and_capabilities(self):
        for provider in ('lm-studio', 'strata', 'ollama'):
            with self.subTest(provider=provider):
                with self.assertRaisesRegex(ValueError, 'not found|does not serve|model is unavailable'):
                    REQUEST(self.data(provider, model='missing'))
                chat = REQUEST(self.data(provider, model='chat-only', connection_operation='test'))
                self.assertIn('did not return valid edit JSON', chat['explanation'])
                edit = REQUEST(self.data(provider, model='edit-only', connection_operation='test'))
                self.assertIn('Project JSON failed', edit['explanation'])
                workspace = REQUEST(self.data(provider, model='workspace', connection_operation='test'))
                self.assertIn('Debugger request format failed', workspace['explanation'])
        for model, error in (('think:cloud', 'cloud models'), ('proxy-alias', 'cloud models'),
                             ('embedding', 'does not support chat')):
            with self.assertRaisesRegex(ValueError, error):
                REQUEST(self.data('ollama', model=model))

    # EN: Check bearer auth on discovery and chat, and distinct transport failures.
    # RU: Проверяет авторизацию Bearer для списка и чата и отдельные ошибки транспорта.
    def test_auth_and_unreachable(self):
        endpoint = self.base + '/protected/v1/chat/completions'
        for operation in ('models', 'test'):
            with self.assertRaisesRegex(ValueError, 'Authentication'):
                REQUEST(self.data('strata', endpoint=endpoint, key='bad', connection_operation=operation))
            self.assertTrue(REQUEST(self.data('strata', endpoint=endpoint, key='home-key',
                                             connection_operation=operation))['explanation'])
        with self.assertRaisesRegex(ValueError, 'connection failed'):
            REQUEST(self.data('lm-studio', endpoint='http://127.0.0.1:1'))
        with self.assertRaisesRegex(ValueError, 'Invalid API address'):
            REQUEST(self.data('lm-studio', endpoint='http://127.0.0.1:bad'))

    # EN: Resolve IPv4 and IPv6 LAN routes without leaking to public addresses.
    # RU: Проверяет пути IPv4 и IPv6 в локальной сети и отклоняет публичные адреса.
    def test_lan_routes(self):
        for base in ('http://192.168.1.15:1234', 'http://[fd00::3]:1234', 'http://localhost:1234'):
            for suffix in ('', '/v1/', '/v1/chat/completions'):
                self.assertEqual(ROUTES(base + '/proxy' + suffix, 'lm-studio'), (
                    base + '/proxy/v1/chat/completions', base + '/proxy/v1/models', base + '/proxy/api/show'
                ))
        for url in ('https://ollama.com/v1', 'http://0.0.0.0:1234', 'http://8.8.8.8:1234'):
            with self.assertRaisesRegex(ValueError, 'private IP'):
                ROUTES(url, 'ollama')


if __name__ == '__main__':
    unittest.main()
