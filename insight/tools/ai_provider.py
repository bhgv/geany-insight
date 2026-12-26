# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Resolve provider API routes and keep home-model requests on the configured server.
# RU: Определяет адреса API и направляет запросы домашней модели только на выбранный сервер.
import ipaddress
import json
import re
import ssl
import urllib.error
import urllib.parse
import urllib.request

LIMIT = 2 * 1024 * 1024
LOCAL = ('lm-studio', 'ollama', 'strata', 'geany-share')
LAN_NETWORKS = tuple(map(ipaddress.ip_network, (
    '10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16', '169.254.0.0/16',
    'fc00::/7', 'fe80::/10',
)))


class NoRedirect(urllib.request.HTTPRedirectHandler):
    # EN: Decline redirect of req, regardless of response fp, code, msg, headers or newurl.
    # RU: Отклоняет перенаправление req независимо от fp, code, msg, headers и newurl.
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


# EN: Return whether host is localhost or an allowed numeric loopback/LAN address.
# RU: Проверяет, является ли host именем localhost или числовым адресом ПК либо домашней сети.
def home_address(host):
    if host == 'localhost':
        return True
    try:
        address = ipaddress.ip_address(host.replace('%25', '%', 1))
    except ValueError:
        return False
    if isinstance(address, ipaddress.IPv6Address) and address.ipv4_mapped:
        address = address.ipv4_mapped
    return address.is_loopback or any(address in network for network in LAN_NETWORKS)


# EN: Resolve url into provider routes. A public Geany share requires HTTPS.
# RU: Преобразует url в пути provider. Для публичного общего ИИ Geany нужен HTTPS.
def routes(url, provider):
    try:
        parsed = urllib.parse.urlsplit(url)
        port = parsed.port
        valid = (parsed.scheme in ('http', 'https') and parsed.hostname and port != 0
                 and not parsed.username and not parsed.password and '@' not in parsed.netloc
                 and '?' not in url and '#' not in url
                 and not re.search(r'[\s\x00-\x1f\x7f\\]', url))
    except ValueError:
        valid = False
    if not valid:
        raise ValueError('Invalid API address. Enter an HTTP(S) URL without credentials, query or fragment.')
    if provider in LOCAL:
        if not home_address(parsed.hostname):
            if provider != 'geany-share':
                raise ValueError('Use localhost or a private IP address for a home AI server.')
            if parsed.scheme != 'https':
                raise ValueError('Use HTTPS for a Geany share outside your home network.')
        path = parsed.path.rstrip('/')
        for suffix in ('/v1/chat/completions', '/v1'):
            if path.endswith(suffix):
                path = path[:-len(suffix)]
                break
        base = urllib.parse.urlunsplit((parsed.scheme, parsed.netloc, path, '', ''))
        listing = '/api/tags' if provider == 'ollama' else '/v1/models'
        return base + '/v1/chat/completions', base + listing, base + '/api/show'
    if parsed.scheme != 'https':
        try:
            loopback = parsed.hostname == 'localhost' or ipaddress.ip_address(parsed.hostname).is_loopback
        except ValueError:
            loopback = False
        if not loopback:
            raise ValueError('HTTPS is required except for loopback model servers.')
    return url, None, None


# EN: Send optional payload with key to url and read bounded JSON for provider. purpose selects error messages.
# timeout bounds socket waits; share_hops is an optional loop guard for a forwarded share.
# RU: Отправляет payload с ключом key на url и читает ограниченный JSON для provider. purpose выбирает ошибки.
# timeout ограничивает ожидание сокета; share_hops защищает пересылку между профилями от циклов.
def api_json(url, key, provider, payload=None, purpose='chat', timeout=60, share_hops=None):
    headers = {'Accept': 'application/json', 'Accept-Encoding': 'identity'}
    if share_hops is not None:
        headers['X-Geany-Share-Hops'] = str(share_hops)
    if key.strip():
        headers['Authorization'] = 'Bearer ' + key.strip()
    body = None
    if payload is not None:
        headers['Content-Type'] = 'application/json'
        body = json.dumps(payload, ensure_ascii=False).encode('utf-8')
    handlers = [NoRedirect(), urllib.request.HTTPSHandler(context=ssl.create_default_context())]
    if provider in LOCAL:
        handlers.append(urllib.request.ProxyHandler({}))
    opener = urllib.request.build_opener(*handlers)
    try:
        with opener.open(urllib.request.Request(url, body, headers), timeout=timeout) as response:
            raw = response.read(LIMIT + 1)
    except urllib.error.HTTPError as error:
        if provider in LOCAL:
            if error.code in (401, 403):
                raise ValueError('Authentication or access denied. Check the API key and server permissions.') from None
            if 300 <= error.code < 400:
                raise ValueError('The home server returned a redirect. Enter its final API address.') from None
            if purpose == 'chat' and error.code in (400, 404):
                try:
                    value = json.loads(error.read(4096))
                    detail = value.get('error', {})
                    code = detail.get('code') if isinstance(detail, dict) else None
                except (ValueError, AttributeError, OSError):
                    code = None
                if code in ('context_length_exceeded', 'context_window_exceeded', 'exceed_context_size_error'):
                    raise ValueError('The server rejected the context length. Check the context window or select less code.') from None
                if code in ('model_not_found', 'model_not_loaded'):
                    raise ValueError('The selected model is unavailable on the server. Check its ID and load it.') from None
            if error.code == 404:
                if purpose == 'management':
                    raise ValueError('The server did not find the model or does not offer this management API.') from None
                if purpose == 'show':
                    raise ValueError('Ollama model not found or blocked. Pull a local model and check its ID.') from None
                if purpose == 'chat':
                    raise ValueError('Chat API or model not found. Check the server address and model ID.') from None
                raise ValueError('Model list API not found. Check the server address and provider.') from None
        raise ValueError(
            'Provider HTTP status %d. Check endpoint, model, API key, quota and service availability.' % error.code
        ) from None
    except (urllib.error.URLError, TimeoutError, OSError):
        raise ValueError('Provider connection failed or timed out. Check endpoint, network and TLS certificates.') from None
    if len(raw) > LIMIT:
        raise ValueError('Provider response exceeds 2 MiB.')
    try:
        return json.loads(raw.decode('utf-8'))
    except (UnicodeError, ValueError, RecursionError):
        raise ValueError('Provider returned an invalid JSON API response. Check the server address.') from None


# EN: Check whether Ollama model names designate a remotely served variant.
# RU: Проверяет, обозначает ли имя model вариант с удалённым запуском в Ollama.
def cloud_model(model):
    name = model.casefold()
    return name.endswith((':cloud', '-cloud'))


# EN: Return IDs from the models route using key and provider, with the given socket timeout.
# RU: Возвращает идентификаторы из models с ключом key, provider и тайм-аутом timeout.
def model_ids(models, key, provider, timeout=60):
    result = api_json(models, key, provider, purpose='models', timeout=timeout)
    ollama = provider == 'ollama'
    rows = result.get('models' if ollama else 'data') if isinstance(result, dict) else None
    if not isinstance(rows, list):
        raise ValueError('Provider returned an unsupported model list. Check the server address.')
    ids = set()
    for row in rows:
        if not isinstance(row, dict):
            continue
        model = (row.get('model') or row.get('name')) if ollama else row.get('id')
        if (isinstance(model, str) and model.strip() and len(model.encode('utf-8')) <= 256
                and all(c.isprintable() for c in model)
                and not (ollama and (cloud_model(model) or row.get('remote_host') or row.get('remote_model')))):
            ids.add(model)
    return sorted(ids)[:512]


# EN: Verify model on the chosen Strata or Ollama server before any project data is sent.
# RU: Проверяет model на выбранном сервере Strata или Ollama перед отправкой данных проекта.
def check_model(provider, model, key, models, show):
    if provider == 'strata':
        listed = api_json(models, key, provider, purpose='models')
        rows = listed.get('data') if isinstance(listed, dict) else None
        for row in rows if isinstance(rows, list) else ():
            if isinstance(row, dict) and row.get('id') == model:
                return row
        raise ValueError('Strata does not serve this model ID. Check the model list.')
    if provider != 'ollama':
        return {}
    if cloud_model(model):
        raise ValueError('Ollama cloud models are unavailable in home profiles. Select a local model.')
    info = api_json(show, key, provider, {'model': model, 'name': model}, purpose='show')
    if not isinstance(info, dict) or not isinstance(info.get('details'), dict):
        raise ValueError('Could not verify an installed Ollama model. Check the server address.')
    if info.get('remote_host') or info.get('remote_model'):
        raise ValueError('Ollama cloud models are unavailable in home profiles. Select a local model.')
    capabilities = info.get('capabilities')
    if isinstance(capabilities, list) and 'completion' not in capabilities:
        raise ValueError('This Ollama model does not support chat completions.')
    return info


# EN: Find a chat model on standard loopback ports without keys or prompts. Return provider and ID, or empty.
# RU: Ищет модель чата на стандартных локальных портах без ключей и промптов. Возвращает провайдера и ID.
def discover_local():
    timeout = 0.8
    for provider, port in (('lm-studio', 1234), ('ollama', 11434), ('strata', 8080)):
        base = f'http://127.0.0.1:{port}'
        try:
            if provider == 'lm-studio':
                available = api_json(base + '/api/v1/models', '', provider, purpose='models', timeout=timeout)
                rows = available.get('models') if isinstance(available, dict) else None
                if isinstance(rows, list):
                    ready = [row for row in rows if isinstance(row, dict) and row.get('type') == 'llm']
                    ready.sort(key=lambda row: not row.get('loaded_instances'))
                    for row in ready:
                        model = row.get('key')
                        if (isinstance(model, str) and model.strip() and len(model.encode('utf-8')) <= 256
                                and all(char.isprintable() for char in model)):
                            return provider + '\n' + model
            else:
                _, models, show = routes(base, provider)
                ids = model_ids(models, '', provider, timeout=timeout)
                if provider == 'strata' and ids:
                    return provider + '\n' + ids[0]
                for model in ids[:8]:
                    info = api_json(show, '', provider, {'model': model, 'name': model},
                                    purpose='show', timeout=timeout)
                    if isinstance(info, dict) and not (info.get('remote_host') or info.get('remote_model')):
                        capabilities = info.get('capabilities')
                        if isinstance(capabilities, list) and 'completion' in capabilities:
                            return provider + '\n' + model
        except ValueError:
            continue
    return ''


# EN: Read a chat reply from endpoint for model, key and messages. probe bounds synthetic test output.
# RU: Читает ответ endpoint для model, key и messages. probe ограничивает тестовый ответ.
def chat(endpoint, model, key, provider, messages, probe=False):
    payload = {'model': model, 'messages': messages, 'stream': False}
    if probe:
        payload.update(temperature=0, max_tokens=256)
    result = api_json(endpoint, key, provider, payload)
    try:
        choice = result['choices'][0]
        finish = choice.get('finish_reason')
        content = choice['message']['content']
        if finish not in (None, 'stop') and not (probe and finish == 'length' and content):
            raise ValueError('Provider did not finish a complete answer. No edit proposal is accepted.')
        return content
    except (KeyError, IndexError, TypeError, AttributeError):
        raise ValueError('Provider returned an unsupported chat-completions response.') from None


# EN: Probe editing and project JSON on endpoint with synthetic messages for the given model.
# RU: Проверяет JSON правок и проекта на endpoint для model с помощью искусственных сообщений.
def probe(endpoint, model, key, provider, parse):
    prompt = [
        {'role': 'system', 'content': 'Act as an editor protocol test. Return exactly one JSON object. '
         'If the user asks for an edit, return {"explanation":"ok","replacement":"return 2;"}.'},
        {'role': 'user', 'content': 'Propose an edit that changes the synthetic code return 1; to return 2;.'},
    ]
    reply = parse(chat(endpoint, model, key, provider, prompt, probe=True))
    if (not isinstance(reply, dict) or not isinstance(reply.get('explanation'), str)
            or not reply['explanation'].strip() or str(reply.get('replacement', '')).strip() != 'return 2;'):
        return 'Chat responds. The model did not return valid edit JSON.'
    prompt = [
        {'role': 'system', 'content': 'Return JSON only. First request the project file using '
         '{"read":["sample.c"]}. After the file arrives return {"explanation":"ok","files":'
         '[{"path":"sample.c","text":"return 2;"}]}.'},
        {'role': 'user', 'content': 'Project files: sample.c. Read it first, then change return 1; to return 2;.'},
    ]
    try:
        content = chat(endpoint, model, key, provider, prompt, probe=True)
        reply = parse(content)
        if isinstance(reply, dict) and reply.get('read') == ['sample.c']:
            prompt.extend((
                {'role': 'assistant', 'content': content},
                {'role': 'user', 'content': '{"requested_sources":[{"path":"sample.c","text":"return 1;"}]}'},
            ))
            reply = parse(chat(endpoint, model, key, provider, prompt, probe=True))
            if (isinstance(reply, dict) and isinstance(reply.get('explanation'), str)
                    and reply['explanation'].strip()
                    and reply.get('files') == [{'path': 'sample.c', 'text': 'return 2;'}]):
                return automatic_probe(endpoint, model, key, provider, parse)
    except ValueError as error:
        return 'Chat and edit JSON passed. The project test did not complete.\n' + str(error)
    return 'Chat and edit JSON passed. Project JSON failed: project and automatic edits may be unavailable.'

# EN: Sample automatic regression and debugger reply formats without running code.
# RU: Проверяет форматы теста и команды отладки для автоматического режима без запуска кода.
def automatic_probe(endpoint, model, key, provider, parse):
    expected_test = {'path': 'test_regression.py', 'text': 'def check():\n    assert 1 + 1 == 2\n'}
    expected_action = {'kind': 'debugger-probe', 'at': {'path': 'sample.c', 'line': 2}, 'step': 'inspect'}
    expected = {'explanation': 'ok', 'files': [expected_test], 'action': expected_action}
    messages = [
        {'role': 'system', 'content': 'This is an automatic editor protocol test. Return exactly this JSON: '
         + json.dumps(expected)},
        {'role': 'user', 'content': 'Return the synthetic regression test and debugger observation.'},
    ]
    summary = 'Chat, edit JSON and project JSON passed. Automatic checks also need a project recipe.'
    try:
        reply = parse(chat(endpoint, model, key, provider, messages, probe=True))
    except ValueError as error:
        return summary + '\nThe automatic test did not complete.\n' + str(error)
    test = isinstance(reply, dict) and reply.get('files') == [expected_test]
    action = isinstance(reply, dict) and reply.get('action') == expected_action
    return '\n'.join((
        summary,
        'Regression test format passed.' if test else 'Regression test format failed.',
        'Debugger request format passed.' if action else 'Debugger request format failed.',
    ))
