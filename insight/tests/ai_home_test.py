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

    # EN: Check documented download/load flows for each home server and Strata's local CLI flags.
    # RU: Проверяет документированные скачивание и загрузку домашнего сервера и параметры CLI Strata.
    def test_model_setup(self):
        for provider in ('lm-studio', 'strata', 'ollama'):
            with self.subTest(provider=provider):
                loaded = REQUEST(self.data(provider, connection_operation='load-model'))
                self.assertIn('Model loaded', loaded['explanation'])
        for provider, model in (('lm-studio', 'hf-owner/catalog-model'), ('ollama', 'qwen2.5-coder:1.5b')):
            with self.subTest(provider=provider):
                downloaded = REQUEST(self.data(provider, model=model, connection_operation='download-model'))
                self.assertIn('Download finished', downloaded['explanation'])
        with self.assertRaisesRegex(ValueError, 'Hugging Face'):
            REQUEST(self.data('lm-studio', model='http://elsewhere.test/weights', connection_operation='download-model'))
        with self.assertRaisesRegex(ValueError, 'local model ID'):
            REQUEST(self.data('ollama', model='reasoner:cloud', connection_operation='download-model'))

        with patch('shutil.which', return_value='/fixture/strata'), patch('subprocess.run') as run:
            run.return_value.returncode = 0
            status = REQUEST(self.data('strata', model='', connection_operation='download-model', key='fixture-key'))
            self.assertIn('Strata Coder is ready', status['explanation'])
            args = run.call_args.args[0]
            self.assertIn('coder', args)
            self.assertEqual(args[args.index('--access') + 1], 'local')
            self.assertNotIn('--restart', args)
            self.assertNotIn('fixture-key', args)
            self.assertEqual(run.call_args.kwargs['env']['GEANY_STRATA_PREPARE_KEY'], 'fixture-key')
        with self.assertRaisesRegex(ValueError, 'computer running Strata'):
            REQUEST(self.data('strata', endpoint='http://192.168.10.15:8080', model='',
                              connection_operation='download-model'))

    # EN: Check that the home budget keeps the task, recent diagnostics and UTF-8 history.
    # RU: Проверяет сохранение задачи, свежих диагностик и истории UTF-8 при ограничении окна.
    def test_context_budget(self):
        console = 'FIRST ERROR\n' + '  deprecated FIXME старый код\n' * 310 + 'LATEST ERROR'
        history = 'FIRST ANSWER\n' + '  deprecated FIXME старая переписка\n' * 360 + 'LATEST ANSWER'
        data = self.data('lm-studio', question='Context budget test', code='KEEP THIS CODE',
                         context=console, history=history)
        compact = REQUEST(data)
        self.assertEqual(compact['explanation'], 'compact')
        self.assertTrue(compact['context_reduced'])
        extended = REQUEST(dict(data, context_tokens=32768))
        self.assertEqual(extended['explanation'], 'extended')
        self.assertFalse(extended['context_reduced'])
        with self.assertRaisesRegex(ValueError, 'exceeds the home model context'):
            REQUEST(dict(data, code='keep all of this\n' * 1100, context_tokens=4096))

    # EN: Check model window metadata for Strata, loaded LM Studio instances, and Ollama.
    # RU: Проверяет метаданные окна Strata, загруженных моделей LM Studio и Ollama.
    def test_context_metadata(self):
        budget = REQUEST.__globals__['CONTEXT']
        self.assertEqual(budget['studio_window']({'models': [{
            'type': 'llm', 'key': 'model-key', 'loaded_instances': [
                {'id': 'instance-alias', 'config': {'context_length': 16384}},
            ],
        }]}, 'instance-alias'), 16384)
        self.assertEqual(budget['ollama_window']({'models': [
            {'name': 'small:latest', 'context_length': 4096},
        ]}, {'parameters': 'num_ctx 2048'}, 'small'), 4096)
        self.assertEqual(budget['ollama_window']({}, {'parameters': 'num_ctx 8192'}, 'small'), 8192)
        provider = REQUEST.__globals__['PROVIDER']
        self.assertEqual(budget['context_window'](provider, 'strata', '', 'local', '',
                                                  {'meta': {'n_ctx': 16384}}, 0), 16384)

    # EN: Allow public HTTPS only for the Geany share preset, with an explicit access key.
    # RU: Разрешает публичный HTTPS для общего ИИ Geany с обязательным ключом доступа.
    def test_share_public_routes(self):
        base = 'https://share.example.org:8443/geany'
        for suffix in ('', '/v1/', '/v1/chat/completions'):
            self.assertEqual(ROUTES(base + suffix, 'geany-share'), (
                base + '/v1/chat/completions', base + '/v1/models', base + '/api/show'
            ))
        with self.assertRaisesRegex(ValueError, 'Use HTTPS'):
            ROUTES('http://share.example.org:8443/geany', 'geany-share')
        for provider in ('strata', 'ollama', 'lm-studio'):
            with self.assertRaisesRegex(ValueError, 'private IP'):
                ROUTES(base, provider)
        with self.assertRaisesRegex(ValueError, 'access key'):
            REQUEST(self.data('geany-share', endpoint=base, connection_operation='models', key=' '))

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
