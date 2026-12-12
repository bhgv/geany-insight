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
    cases = plan.get('cases') if isinstance(plan, dict) and plan.get('version') == 1 else None
    if not isinstance(cases, list) or not 1 <= len(cases) <= 8:
        raise ValueError('Expected a version 1 browser suite with one to eight cases.')
    if any(not isinstance(case, dict) or not isinstance(case.get('name'), str) for case in cases):
        raise ValueError('Every case must have a name.')
    matching = [case for case in cases if case['name'] == name] if name else cases
    if len(matching) != 1:
        raise ValueError('Choose one case by its exact name: ' + ', '.join(case['name'] for case in cases))
    case = matching[0]
    if not isinstance(case.get('steps'), list) or not 1 <= len(case['steps']) <= 60:
        raise ValueError('Expected one to sixty browser actions.')
    return case


# EN: Print the action count or write the nonempty subset selected by a hex bitmask.
# RU: Печатает число действий или сохраняет непустой набор, выбранный шестнадцатеричной маской.
def main():
    source, name, *selection = sys.argv[1:]
    case = load_case(Path(source), name)
    if not selection:
        print(len(case['steps']))
        return
    mask, destination = selection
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
