#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Emulate a Swift toolchain and a framed LLDB DAP session for integration tests.
# RU: Имитирует комплект Swift и пакетный сеанс LLDB DAP для тестов.
import json
from pathlib import Path
import sys


# EN: Check the Swift compile flags and materialize an executable fixture at the requested path.
# RU: Проверяет флаги сборки Swift и создаёт тестовый исполняемый файл по указанному пути.
def compile_fixture(argv):
    assert argv[:2] == ['-g', '-Onone'] and argv[2].endswith('.swift') and argv[3] == '-o'
    program = Path(argv[4])
    program.write_text('#!/bin/sh\nexit 0\n')
    program.chmod(0o700)


# EN: Reply to LLDB DAP requests, verifying launch, source breakpoint and line step.
# RU: Отвечает на запросы LLDB DAP и проверяет запуск, точку останова и шаг по строке.
def session():
    sequence = 0
    source = None
    line = 0

    # EN: Write one framed DAP packet from fields. RU: Записывает один пакет DAP из fields.
    def send(**fields):
        nonlocal sequence
        sequence += 1
        data = json.dumps(dict(seq=sequence, **fields)).encode()
        sys.stdout.buffer.write(f'Content-Length: {len(data)}\r\n\r\n'.encode() + data)
        sys.stdout.buffer.flush()

    while True:
        header = sys.stdin.buffer.readline()
        if not header:
            return
        assert sys.stdin.buffer.readline() == b'\r\n'
        request = json.loads(sys.stdin.buffer.read(int(header.split(b':')[1])))
        command = request['command']
        arguments = request.get('arguments', {})
        body = {}
        if command == 'launch':
            assert not arguments['disableASLR'] and arguments['args'] == ['argument with spaces']
            assert Path(arguments['program']).is_file()
            assert Path(arguments['cwd']).is_dir()
        elif command == 'setBreakpoints':
            source = arguments['source']['path']
            assert source.endswith('.swift')
            if arguments['breakpoints']:
                line = arguments['breakpoints'][0]['line']
                body = {'breakpoints': [{'verified': True, 'line': line}]}
            else:
                body = {'breakpoints': []}
        elif command == 'next':
            assert arguments['threadId'] == 7
            line += 1
        elif command == 'threads':
            body = {'threads': [{'id': 7, 'name': 'main'}]}
        elif command == 'stackTrace':
            body = {'stackFrames': [{'id': 3, 'line': line, 'name': 'compute()', 'source': {'path': source}}]}
        elif command == 'scopes':
            assert arguments['frameId'] == 3
            body = {'scopes': [{'name': 'Locals', 'variablesReference': 1}]}
        elif command == 'variables':
            body = {'variables': [{'name': 'score', 'value': str(line + 4)}]}
        send(type='response', request_seq=request['seq'], command=command, success=True, body=body)
        if command == 'launch':
            send(type='event', event='initialized')
        elif command == 'configurationDone' and not line:
            send(type='event', event='output', body={'output': 'Swift fixture ran\n'})
            send(type='event', event='exited', body={'exitCode': 0})
        elif command in ('configurationDone', 'next'):
            send(type='event', event='stopped', body={'threadId': 7, 'reason': 'step'})
        elif command == 'disconnect':
            assert arguments['terminateDebuggee']
            return


if __name__ == '__main__':
    if Path(sys.argv[0]).name.startswith('swiftc'):
        compile_fixture(sys.argv[1:])
    else:
        session()
