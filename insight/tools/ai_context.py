# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Fits optional context around the current home-model task without modifying source.
# RU: Укладывает необязательный контекст в окно домашней модели, сохраняя исходники.
import json
import re

MAX_WINDOW = 262144
OMITTED = '[Earlier context omitted]\n'
OVERFLOW = ('The current task exceeds the home model context. Increase its context on the server, '
            'select less code or ask for fewer files at a time.')


# EN: Validate a reported window size value in tokens, returning 0 if unknown.
# RU: Проверяет размер окна value в токенах. Возвращает 0, если размер неизвестен.
def tokens(value):
    return min(MAX_WINDOW, value) if type(value) is int and value >= 1024 else 0


# EN: Extract the loaded window for model from LM Studio's result, if present.
# RU: Извлекает размер окна загруженной model из ответа result LM Studio.
def studio_window(result, model):
    rows = result.get('models') if isinstance(result, dict) else None
    for row in rows if isinstance(rows, list) else ():
        if not isinstance(row, dict) or row.get('type') != 'llm':
            continue
        instances = row.get('loaded_instances')
        for instance in instances if isinstance(instances, list) else ():
            if not isinstance(instance, dict) or model not in (row.get('key'), instance.get('id')):
                continue
            config = instance.get('config')
            if isinstance(config, dict) and tokens(config.get('context_length')):
                return tokens(config['context_length'])
    return 0


# EN: Extract the serving window for model from Ollama result or its Modelfile metadata.
# RU: Извлекает окно запущенной model из result Ollama или метаданных Modelfile.
def ollama_window(result, metadata, model):
    aliases = (model, model + ':latest') if ':' not in model.rsplit('/', 1)[-1] else (model,)
    rows = result.get('models') if isinstance(result, dict) else None
    for row in rows if isinstance(rows, list) else ():
        if isinstance(row, dict) and (row.get('model') or row.get('name')) in aliases:
            if tokens(row.get('context_length')):
                return tokens(row['context_length'])
    params = metadata.get('parameters')
    match = re.search(r'^\s*num_ctx\s+(\d{1,8})\s*$', params, re.M) if isinstance(params, str) else None
    return tokens(int(match[1])) if match else 0


# EN: Resolve the window for provider/model at endpoint using key, existing metadata and an optional configured value.
# RU: Определяет окно provider/model на endpoint с key, имеющимися metadata и необязательным значением configured.
def context_window(api, provider, endpoint, model, key, metadata, configured):
    if provider not in api['LOCAL']:
        return 0
    if tokens(configured):
        return tokens(configured)
    if provider == 'geany-share':
        return 0
    if provider == 'strata':
        for name in ('context_length', 'max_context_length', 'max_model_len'):
            if tokens(metadata.get(name)):
                return tokens(metadata[name])
        meta = metadata.get('meta')
        return (tokens(meta.get('n_ctx')) if isinstance(meta, dict) else 0) or 4096
    base = endpoint[:-len('/v1/chat/completions')]
    suffix = '/api/ps' if provider == 'ollama' else '/api/v1/models'
    try:
        result = api['api_json'](base + suffix, key, provider, purpose='models', timeout=2)
    except ValueError:
        result = {}
    if provider == 'ollama':
        return ollama_window(result, metadata, model) or 4096
    return studio_window(result, model) or 4096


# EN: Estimate the token cost of text, allowing for punctuation and non-ASCII prompts.
# RU: Оценивает число токенов в text с учётом пунктуации и нелатинского текста.
def estimate(text):
    return max((len(text) + 2) // 3, (len(text.encode('utf-8')) + 3) // 4)


# EN: Keep the newest part of value within limit, preferring whole lines when possible.
# RU: Сохраняет конец value в пределах limit, по возможности начиная с целой строки.
def tail(value, limit):
    if estimate(json.dumps(value, ensure_ascii=False)) <= limit:
        return value
    if limit < 32:
        return ''
    lo, hi = 0, min(len(value), 3 * limit)
    while lo < hi:
        count = (lo + hi + 1) // 2
        candidate = OMITTED + value[-count:]
        if estimate(json.dumps(candidate, ensure_ascii=False)) <= limit:
            lo = count
        else:
            hi = count - 1
    if not lo:
        return ''
    suffix = value[-lo:]
    newline = suffix.find('\n')
    if 0 <= newline < len(suffix) // 4:
        suffix = suffix[newline + 1:]
    return OMITTED + suffix


# EN: Return estimated cost of all messages, counting text and allowing room for images and files.
# RU: Оценивает цену всех messages, учитывая текст и резерв для изображений и файлов.
def estimate_messages(messages):
    total = 64
    for message in messages:
        content = message['content']
        total += 12
        if isinstance(content, str):
            total += estimate(content)
        else:
            total += sum(estimate(part['text']) if part['type'] == 'text' else 1024 for part in content)
    return total


class ContextBudget:
    # EN: Prepare fitting for window, editable prompt fields and optional project paths.
    # RU: Готовит ограничение по window для полей запроса fields и необязательных путей paths.
    def __init__(self, window, fields, paths):
        self.window = window
        self.fields = fields
        self.paths = paths
        self.reduced = False

    # EN: Replace only the first user prompt and path preview in messages using fields and paths.
    # RU: Заменяет только первый запрос пользователя и список путей в messages из fields и paths.
    def compose(self, messages, fields, paths):
        fitted = [entry.copy() for entry in messages]
        prompt = json.dumps(fields, ensure_ascii=False)
        original = messages[1]['content']
        if isinstance(original, list):
            fitted[1]['content'] = [{'type': 'text', 'text': prompt}, *original[1:]]
        else:
            fitted[1]['content'] = prompt
        if self.paths is not None:
            listing = {'project_files': paths}
            if len(paths) < len(self.paths):
                listing['more_project_files'] = 'Use project search to find other paths.'
            fitted[2]['content'] = json.dumps(listing, ensure_ascii=False)
        return fitted

    # EN: Fit messages to the home-model input budget. Fail when the mandatory data cannot fit.
    # RU: Укладывает messages в лимит домашней модели. При избытке обязательных данных возвращает ошибку.
    def fit(self, messages):
        if not self.window:
            return messages
        budget = self.window - min(8192, max(512, self.window // 4))
        if estimate_messages(messages) <= budget:
            return messages
        optional = ('console', 'editor_documentation', 'earlier_conversation')
        fields = dict(self.fields, **dict.fromkeys(optional, ''))
        paths = []
        available = budget - estimate_messages(self.compose(messages, fields, paths))
        if available < 0:
            raise ValueError(OVERFLOW)
        if self.paths:
            for path in self.paths:
                cost = estimate(json.dumps(path, ensure_ascii=False)) + 2
                if cost > available // 3:
                    break
                paths.append(path)
                available -= cost
        for key in optional:
            allowance = available if key == 'earlier_conversation' else available // 2
            fields[key] = tail(self.fields[key], allowance)
            available -= max(0, estimate(json.dumps(fields[key], ensure_ascii=False)) - 1)
        fitted = self.compose(messages, fields, paths)
        if estimate_messages(fitted) > budget:
            raise ValueError(OVERFLOW)
        self.reduced = True
        return fitted
