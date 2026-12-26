#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Shares one selected AI profile through a token-protected, prompt-only HTTP API.
# RU: Публикует выбранный профиль ИИ через HTTP API с ключом, только для текстовых запросов.
import base64
import hmac
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import ipaddress
import json
from pathlib import Path
import runpy
import secrets
import socket
import sys
import threading
import time
import uuid

TOOLS = Path(__file__).resolve().parent
PROVIDER = runpy.run_path(str(TOOLS / 'ai_provider.py'))
MODEL = 'geany-home'
REQUEST_LIMIT = 1024 * 1024


# EN: Read pipe and validate the private listener and credentials of the selected upstream profile.
# RU: Читает pipe и проверяет частный адрес прослушивания и ключ выбранного профиля.
def configuration(pipe):
    line = pipe.readline(20000)
    if not line.endswith(b'\n'):
        raise ValueError('Invalid share configuration.')
    provider, listen, port, endpoint, model, key = line[:-1].decode('ascii').split('\t')
    if provider not in (*PROVIDER['LOCAL'], 'openai', 'xai', 'deepseek', 'qwen', 'compatible'):
        raise ValueError('Select an AI model profile before sharing.')
    address = ipaddress.ip_address(listen)
    if not PROVIDER['home_address'](str(address)):
        raise ValueError('Use a loopback or private IP address for sharing.')
    port = int(port)
    if not 0 <= port <= 65535:
        raise ValueError('Invalid share port.')
    endpoint, model, key = [base64.b64decode(value, validate=True).decode('utf-8')
                            for value in (endpoint, model, key)]
    if not model or len(model.encode('utf-8')) > 256 or any(ord(c) < 32 or ord(c) > 126 for c in key):
        raise ValueError('Invalid upstream model or API key.')
    if provider == 'geany-share' and not key.strip():
        raise ValueError('Enter the access key issued for this Geany share.')
    routes = PROVIDER['routes'](endpoint, provider)
    upstream = (provider, model, key, *routes)
    return address, port, upstream


# EN: Validate a client request value and return messages plus its bounded output token budget.
# RU: Проверяет запрос value и возвращает сообщения и ограничение длины ответа в токенах.
def chat_input(value):
    if not isinstance(value, dict) or value.get('model') != MODEL:
        raise ValueError('Select the geany-home model.')
    if value.get('stream', False) is not False or value.get('tools') or value.get('functions'):
        raise ValueError('The share accepts non-streaming text chat without tools.')
    messages = value.get('messages')
    if not isinstance(messages, list) or not 1 <= len(messages) <= 64:
        raise ValueError('Send between one and 64 text messages.')
    checked = []
    for item in messages:
        if not isinstance(item, dict) or item.get('role') not in ('system', 'user', 'assistant'):
            raise ValueError('Send only system, user or assistant text messages.')
        content = item.get('content')
        if isinstance(content, list) and all(isinstance(part, dict) and part.get('type') == 'text'
                                              and isinstance(part.get('text'), str) for part in content):
            content = '\n'.join(part['text'] for part in content)
        if not isinstance(content, str) or '\x00' in content:
            raise ValueError('The share accepts text messages only.')
        content.encode('utf-8')
        checked.append({'role': item['role'], 'content': content})
    maximum = value.get('max_completion_tokens', value.get('max_tokens'))
    if maximum is not None and (type(maximum) is not int or not 1 <= maximum <= 8192):
        raise ValueError('Choose a maximum of 1 to 8192 output tokens.')
    return checked, maximum


class ShareServer(ThreadingHTTPServer):
    request_queue_size = 8

    # EN: Bind address/port and hold upstream configuration and a fresh session token in memory.
    # RU: Слушает address/port и держит upstream и новый ключ сеанса в памяти.
    def __init__(self, address, port, upstream):
        self.address_family = socket.AF_INET6 if address.version == 6 else socket.AF_INET
        self.upstream = upstream
        self.token = secrets.token_urlsafe(32)
        self.workers = threading.BoundedSemaphore(4)
        self.assets = {
            '/': ('text/html; charset=utf-8', (TOOLS / 'ai_share_prompt.html').read_bytes()),
            '/prompt.js': ('text/javascript; charset=utf-8', (TOOLS / 'ai_share_prompt.js').read_bytes()),
        }
        super().__init__((str(address), port), ShareRequest)

    # EN: Set an idle timeout on each accepted connection and return it with the peer address.
    # RU: Задаёт тайм-аут ожидания на входящем сокете и возвращает его вместе с адресом клиента.
    def get_request(self):
        client, peer = super().get_request()
        client.settimeout(8)
        return client, peer

    # EN: Serve request from client_address in a bounded worker or close it when all workers are busy.
    # RU: Передаёт request от client_address в ограниченный пул или закрывает сокет, если пул занят.
    def process_request(self, request, client_address):
        if not self.workers.acquire(blocking=False):
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, client_address)
        except Exception:
            self.workers.release()
            raise

    # EN: Release the worker slot after request from client_address completes.
    # RU: Освобождает место в пуле после обработки request от client_address.
    def process_request_thread(self, request, client_address):
        try:
            super().process_request_thread(request, client_address)
        finally:
            self.workers.release()

    # EN: Suppress socket errors for request from client_address without printing user content.
    # RU: Не пишет ошибки сокета request от client_address и данные пользователя в журнал.
    def handle_error(self, request, client_address):
        pass


class ShareRequest(BaseHTTPRequestHandler):
    server_version = 'GeanyInsightShare'

    # EN: Discard access-log format and args because requests can carry private context.
    # RU: Не пишет format и args журнала доступа, поскольку запросы могут содержать личные данные.
    def log_message(self, format, *args):
        pass

    # EN: Send response body of mime type with status. All responses close the connection.
    # RU: Отправляет body с типом mime и кодом status. После ответа соединение закрывается.
    def send_body(self, status, mime, body):
        self.close_connection = True
        self.send_response(status)
        self.send_header('Content-Type', mime)
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Connection', 'close')
        self.send_header('Cache-Control', 'no-store')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('Referrer-Policy', 'no-referrer')
        self.send_header('Content-Security-Policy',
                         "default-src 'none'; script-src 'self'; style-src 'unsafe-inline'; "
                         "connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'")
        self.end_headers()
        self.wfile.write(body)

    # EN: Send value as JSON with the supplied status code.
    # RU: Отправляет value в формате JSON с указанным кодом status.
    def send_json(self, status, value):
        self.send_body(status, 'application/json; charset=utf-8', json.dumps(value).encode('utf-8'))

    # EN: Verify one Bearer header against the in-memory token. Send 401 when it does not match.
    # RU: Сверяет один заголовок Bearer с ключом в памяти. При несовпадении возвращает 401.
    def authorize(self):
        headers = self.headers.get_all('Authorization', [])
        expected = ('Bearer ' + self.server.token).encode('ascii')
        if len(headers) == 1 and hmac.compare_digest(headers[0].encode('latin-1'), expected):
            return True
        self.send_json(401, {'error': {'message': 'A valid Geany share key is required.'}})
        return False

    # EN: Serve the static prompt page or the authenticated model list.
    # RU: Отдаёт форму промпта или список моделей после проверки ключа.
    def do_GET(self):
        if self.path in self.server.assets:
            self.send_body(200, *self.server.assets[self.path])
        elif self.path == '/v1/models':
            if self.authorize():
                self.send_json(200, {'object': 'list', 'data': [{'id': MODEL, 'object': 'model',
                                                               'owned_by': 'geany-insight'}]})
        else:
            self.send_json(404, {'error': {'message': 'Share route not found.'}})

    # EN: Read a bounded authenticated chat request, forward it to the frozen profile and return text.
    # RU: Читает ограниченный запрос с ключом, передаёт его в выбранный при запуске профиль и возвращает текст.
    def do_POST(self):
        if self.path != '/v1/chat/completions':
            self.send_json(404, {'error': {'message': 'Share route not found.'}})
            return
        if not self.authorize():
            return
        lengths = self.headers.get_all('Content-Length', [])
        if (self.headers.get('Transfer-Encoding') or len(lengths) != 1
                or len(lengths[0]) > 7 or not lengths[0].isascii() or not lengths[0].isdigit()
                or not 1 <= int(lengths[0]) <= REQUEST_LIMIT):
            self.send_json(400, {'error': {'message': 'Send a JSON request of up to 1 MiB.'}})
            return
        if self.headers.get_content_type() != 'application/json':
            self.send_json(415, {'error': {'message': 'Send Content-Type: application/json.'}})
            return
        hops = self.headers.get_all('X-Geany-Share-Hops', ['0'])
        if len(hops) != 1 or hops[0] not in ('0', '1', '2'):
            self.send_json(400, {'error': {'message': 'The share forwarding limit was reached.'}})
            return
        try:
            messages, maximum = chat_input(json.loads(self.rfile.read(int(lengths[0])).decode('utf-8')))
        except (ValueError, RecursionError, OSError):
            self.send_json(400, {'error': {'message': 'Invalid text chat request. Use geany-home, stream=false and no tools.'}})
            return

        provider, model, key, endpoint, models, show = self.server.upstream
        try:
            PROVIDER['check_model'](provider, model, key, models, show)
            payload = {'model': model, 'messages': messages, 'stream': False}
            if maximum is not None:
                payload['max_completion_tokens' if provider == 'openai' else 'max_tokens'] = maximum
            elif provider in PROVIDER['LOCAL'] and provider != 'geany-share':
                payload['max_tokens'] = 8192
            reply = PROVIDER['api_json'](endpoint, key, provider, payload, share_hops=int(hops[0]) + 1)
            choice = reply['choices'][0]
            text = choice['message']['content']
            finish = choice.get('finish_reason') or 'stop'
            if not isinstance(text, str) or finish not in ('stop', 'length'):
                raise ValueError('Invalid upstream chat reply.')
        except (ValueError, KeyError, TypeError, IndexError, AttributeError):
            self.send_json(502, {'error': {'message': 'The active AI provider could not answer. Check its connection on the host.'}})
            return
        self.send_json(200, {'id': 'chatcmpl-' + uuid.uuid4().hex, 'object': 'chat.completion',
                             'created': int(time.time()), 'model': MODEL,
                             'choices': [{'index': 0, 'message': {'role': 'assistant', 'content': text},
                                          'finish_reason': finish}]})


# EN: Stop server when the editor closes its input pipe, including on editor exit.
# RU: Останавливает server при закрытии входного канала редактором, в том числе при выходе.
def stop_on_eof(server):
    while sys.stdin.buffer.read(1):
        pass
    server.shutdown()


# EN: Report readiness on stdout and serve until the editor stops the process or closes stdin.
# RU: Сообщает о запуске через stdout и работает до остановки процесса или закрытия stdin.
def main():
    try:
        address, port, upstream = configuration(sys.stdin.buffer)
        with ShareServer(address, port, upstream) as server:
            print(f'READY\t{server.server_port}\t{server.token}', flush=True)
            threading.Thread(target=stop_on_eof, args=(server,), daemon=True).start()
            server.serve_forever()
    except ValueError:
        print('INVALID', flush=True)
    except OSError:
        print('LISTEN_FAILED', flush=True)


if __name__ == '__main__':
    main()
