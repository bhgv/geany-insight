#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Read a frozen browser case and write bounded, ordered subsets of its actions.
# RU: Читает закреплённый сценарий браузера и записывает упорядоченные поднаборы действий.

import json
from pathlib import Path
import sys


# EN: Return the case selected by name from path, or select the sole case when name is empty.
# RU: Возвращает сценарий name из path или единственный сценарий при пустом имени.
def load_case(path, name):
    with path.open('rb') as stream:
        raw = stream.read(32769)
    if len(raw) > 32768:
        raise ValueError('Browser scenario exceeds 32 KiB.')
    plan = json.loads(raw.decode('utf-8-sig'))
    if isinstance(plan, dict) and 'experiment' in plan:
        raise ValueError('Run the end-to-end plan directly to retain its database and multi-tab contracts.')
    cases = plan.get('cases') if isinstance(plan, dict) and plan.get('version') == 1 else None
    if not isinstance(cases, list) or not 1 <= len(cases) <= 8:
        raise ValueError('Expected a version 1 browser suite with one to eight cases.')
    if any(not isinstance(case, dict) or not isinstance(case.get('name'), str) for case in cases):
        raise ValueError('Every case must have a name.')
    matching = [case for case in cases if case['name'] == name] if name else cases
    if len(matching) != 1:
        raise ValueError('Choose one case by its exact name: ' + ', '.join(case['name'] for case in cases))
    case = matching[0]
    if (not isinstance(case.get('steps'), list) or not 1 <= len(case['steps']) <= 60 or
            any(not isinstance(step, dict) for step in case['steps'])):
        raise ValueError('Expected one to sixty browser actions.')
    return case


# EN: Write at most six named, deterministic variants of case to destination, keeping its assertions.
# RU: Пишет до шести именованных вариантов case в destination, сохраняя проверки.
def write_variants(case, destination):
    from copy import deepcopy

    original = deepcopy(case)
    original.pop('repeat', None)
    variants = [original]
    fill = next((index for index, step in enumerate(case['steps']) if step.get('action') == 'fill'), None)
    submit = next((index for index, step in reversed(list(enumerate(case['steps'])))
                   if step.get('action') in ('click', 'press')), None)
    if fill is not None:
        field = case['steps'][fill]
        for name, value in (('Empty input', ''), ('Whitespace', '   '), ('Long input', 'a' * 512)):
            if value == field['value']:
                continue
            item = {**deepcopy(original), 'name': name}
            item['steps'][fill]['value'] = value
            for check in item.get('checks', []):
                if (check.get('kind') == 'field-value' and check.get('selector') == field['selector'] and
                        check.get('value') == field['value']):
                    check['value'] = value
            variants.append(item)
    if submit is not None:
        item = {**deepcopy(original), 'name': 'Double submission'}
        item['steps'][submit]['action'] = 'double-' + item['steps'][submit]['action']
        variants.append(item)
    variants.append({**deepcopy(original), 'name': 'Slow responses', 'latency': max(350, original.get('latency', 0))})
    for index, item in enumerate(variants):
        item['name'] = f"{index + 1}. {item['name'][:95]}"
    data = json.dumps({'version': 1, 'cases': variants}, ensure_ascii=False, indent=2) + '\n'
    if len(data.encode('utf-8')) > 32768:
        raise ValueError('The generated suite exceeds 32 KiB. Reduce the input case first.')
    Path(destination).write_text(data, encoding='utf-8')


# EN: Print the action count or write the nonempty subset selected by a hex bitmask.
# RU: Печатает число действий или сохраняет непустой набор, выбранный шестнадцатеричной маской.
def main():
    source, name, *selection = sys.argv[1:]
    case = load_case(Path(source), name)
    if not selection:
        print(len(case['steps']))
        return
    mask, destination = selection
    if mask == '--variants':
        write_variants(case, destination)
        return
    bits = int(mask, 16)
    if not 0 < bits < (1 << len(case['steps'])):
        raise ValueError('The selected browser actions are outside the case.')
    steps = [step for index, step in enumerate(case['steps']) if bits & (1 << index)]
    plan = {'version': 1, 'cases': [{**case, 'steps': steps}]}
    Path(destination).write_text(json.dumps(plan, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, UnicodeError) as error:
        sys.exit(str(error))
