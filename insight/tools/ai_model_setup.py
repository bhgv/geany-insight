# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Downloads or loads a model through the selected home server's documented management API.
# RU: Скачивает или загружает модель через документированный API выбранного домашнего сервера.
from pathlib import Path
import os
import re
import runpy
import shutil
import subprocess
import time
import urllib.parse

PROVIDER = runpy.run_path(str(Path(__file__).with_name('ai_provider.py')))
DOWNLOAD_LIMIT = 1800


# EN: Check that model is a catalog ID or a concrete HTTPS Hugging Face repository.
# RU: Проверяет, что model — идентификатор каталога или точный HTTPS-адрес репозитория Hugging Face.
def lm_download_id(model):
    component = r'[A-Za-z0-9][A-Za-z0-9_.-]*'
    return bool(re.fullmatch(r'(?:https://huggingface\.co/)?' + component + '/' + component, model))


# EN: Request LM Studio download for model at base using key and wait for its bounded job status.
# RU: Запускает скачивание model в LM Studio на base с key и ограниченно ждёт завершения задания.
def lm_download(base, model, key):
    if not lm_download_id(model):
        raise ValueError('Enter an LM Studio catalog ID or a Hugging Face repository URL.')
    path = base + '/api/v1/models/download'
    payload = {'model': model}
    if model.startswith('https://huggingface.co/'):
        payload['quantization'] = 'Q4_K_M'
    report = PROVIDER['api_json'](path, key, 'lm-studio', payload, purpose='management')
    deadline = time.monotonic() + DOWNLOAD_LIMIT
    while isinstance(report, dict):
        status = report.get('status')
        if status in ('already_downloaded', 'completed'):
            return 'Download finished. List models and select the installed ID.'
        if status == 'paused':
            raise ValueError('The download is paused on the server. Resume it in LM Studio.')
        if status == 'failed':
            raise ValueError('The model download failed on the server. Check LM Studio.')
        job = report.get('job_id')
        if status != 'downloading' or not isinstance(job, str) or not re.fullmatch(r'[A-Za-z0-9_-]{1,128}', job):
            break
        if time.monotonic() >= deadline:
            return 'The server is still downloading. Check its downloads and refresh the model list later.'
        time.sleep(2)
        report = PROVIDER['api_json'](path + '/status/' + job, key, 'lm-studio', purpose='management')
    raise ValueError('The server returned an unsupported model download response.')


# EN: Prepare the official Coder pack through installed local Strata at base, using the optional key.
# RU: Устанавливает официальный пакет Coder через локальную Strata по base с необязательным key.
def strata_prepare(base, key):
    address = urllib.parse.urlsplit(base)
    if address.scheme != 'http' or address.hostname not in ('127.0.0.1', 'localhost') or address.path:
        raise ValueError('Prepare Strata Coder on the computer running Strata, using its loopback address.')
    cli = shutil.which('strata')
    if not cli:
        raise ValueError('Install Strata Terminal or download the pack from the Strata desktop app.')
    args = [cli, 'launch', '--family', 'coder', '--access', 'local', '--port', str(address.port or 80),
            '--yes', '--no-tui']
    env = os.environ.copy()
    if key:
        env['GEANY_STRATA_PREPARE_KEY'] = key
        args.extend(('--api-key-env', 'GEANY_STRATA_PREPARE_KEY'))
    else:
        args.append('--no-api-key')
    try:
        job = subprocess.run(args, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, timeout=3600, check=False)
    except (OSError, subprocess.TimeoutExpired):
        raise ValueError('Strata preparation did not finish. Check Strata on this computer.') from None
    if job.returncode:
        raise ValueError('Strata could not prepare Coder. Check its installed CLI, storage and active server.')
    return 'Strata Coder is ready. List models and select the served ID.'


# EN: Download a supported model on provider from base with key. Return a localized status ID.
# RU: Скачивает поддерживаемую model на provider по адресу base с key. Возвращает ключ подписи результата.
def download(base, provider, model, key):
    if provider == 'lm-studio':
        return lm_download(base, model, key)
    if provider == 'ollama':
        local_id = r'[A-Za-z0-9][A-Za-z0-9_.-]*(?:/[A-Za-z0-9][A-Za-z0-9_.-]*)?(?::[A-Za-z0-9_.-]+)?'
        if not re.fullmatch(local_id, model) or PROVIDER['cloud_model'](model):
            raise ValueError('Enter a local model ID from the Ollama library.')
        result = PROVIDER['api_json'](base + '/api/pull', key, provider, {'model': model, 'name': model, 'stream': False},
                                      purpose='management', timeout=DOWNLOAD_LIMIT)
        if not isinstance(result, dict) or result.get('status') != 'success':
            raise ValueError('The model download failed on the server. Check Ollama.')
        return 'Download finished. List models and select the installed ID.'
    return strata_prepare(base, key)


# EN: Load the selected installed model using provider, base, models, show and key.
# RU: Загружает выбранную установленную model через provider, base, models, show и key.
def load(base, provider, model, key, models, show):
    PROVIDER['check_model'](provider, model, key, models, show)
    if provider == 'lm-studio':
        if model.startswith(('https://', 'http://')):
            raise ValueError('List models and choose the installed LM Studio model ID before loading.')
        result = PROVIDER['api_json'](base + '/api/v1/models/load', key, provider, {'model': model},
                                      purpose='management', timeout=300)
        if not isinstance(result, dict) or result.get('status') != 'loaded':
            raise ValueError('The server could not load the model. Check its installed ID and memory.')
    elif provider == 'ollama':
        result = PROVIDER['api_json'](base + '/api/generate', key, provider,
                                      {'model': model, 'prompt': '', 'stream': False},
                                      purpose='management', timeout=300)
        if not isinstance(result, dict) or result.get('done') is not True:
            raise ValueError('The server could not load the model. Check its installed ID and memory.')
    elif provider == 'strata':
        PROVIDER['api_json'](base + '/v1/load', key, provider, {}, purpose='management', timeout=300)
        result = PROVIDER['api_json'](base + '/v1/status', key, provider, purpose='management')
        if not isinstance(result, dict) or result.get('loaded') is not True:
            raise ValueError('Strata has not reported that the model is loaded. Check its Serving page.')
    else:
        raise ValueError('Manage this model on the computer that runs its provider.')
    return 'Model loaded. Test the connection or save to activate it.'


# EN: Dispatch operation on the provider API routes, preserving the original configured address.
# RU: Выполняет operation по путям API provider с исходным настроенным адресом.
def manage(operation, provider, endpoint, model, key, models, show):
    if provider not in ('lm-studio', 'strata', 'ollama'):
        raise ValueError('Manage this model on the computer that runs its provider.')
    base = endpoint[:-len('/v1/chat/completions')]
    if operation == 'download-model':
        return download(base, provider, model, key)
    return load(base, provider, model, key, models, show)
