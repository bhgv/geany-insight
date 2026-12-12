# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Build local Swift scripts and run typed observations through the Swift LLDB DAP adapter.
# RU: Собирает локальные сценарии Swift и выполняет типизированные наблюдения через LLDB DAP.
from collections import deque
import json
import os
from pathlib import Path
import queue
import shutil
import subprocess
import tempfile
import threading
import time


class Dap:
    """EN: Run one local DAP process. RU: Управляет одним локальным процессом DAP."""

    # EN: Open adapter with framed stdio and an execution deadline.
    # RU: Открывает adapter с пакетным обменом и сроком timeout.
    def __init__(self, adapter, timeout):
        self.child = subprocess.Popen([adapter], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.messages = queue.Queue(maxsize=256)
        self.responses = {}
        self.events = deque(maxlen=256)
        self.deadline = time.monotonic() + timeout
        self.sequence = 0
        self.launch = None
        self.output = 0
        self.exit_code = None
        threading.Thread(target=self.pump, daemon=True).start()

    # EN: Read bounded Content-Length packets from the child into the queue.
    # RU: Читает ограниченные пакеты Content-Length из процесса в очередь.
    def pump(self):
        try:
            stream = self.child.stdout
            while True:
                line = stream.readline(4096)
                if not line:
                    break
                if not line.lower().startswith(b'content-length:'):
                    continue
                size = int(line.partition(b':')[2])
                if size <= 0 or size > 2000000:
                    break
                while line.strip():
                    line = stream.readline(4096)
                self.messages.put(json.loads(stream.read(size)))
        except (OSError, ValueError):
            pass
        self.messages.put(None)

    # EN: Write message with DAP framing. RU: Записывает message с заголовком DAP.
    def write(self, message):
        body = json.dumps(message).encode('utf-8')
        self.child.stdin.write(f'Content-Length: {len(body)}\r\n\r\n'.encode() + body)
        self.child.stdin.flush()

    # EN: Send command with arguments; return the sequence for its later reply.
    # RU: Отправляет command с arguments и возвращает номер для ответа.
    def send(self, command, **arguments):
        self.sequence += 1
        self.write(dict(seq=self.sequence, type='request', command=command, arguments=arguments))
        return self.sequence

    # EN: Read one packet by deadline, retaining stops and reporting bounded program output.
    # RU: Читает пакет до deadline, сохраняет остановки и выводит ограниченный вывод программы.
    def read(self, deadline):
        try:
            packet = self.messages.get(timeout=max(0, deadline - time.monotonic()))
        except queue.Empty:
            raise TimeoutError('Swift LLDB timed out.') from None
        if packet is None:
            raise EOFError('Swift LLDB closed its debug session.')
        kind = packet.get('type')
        if kind == 'response':
            sequence = packet.get('request_seq')
            self.responses[sequence] = packet
            if sequence == self.launch and not packet.get('success'):
                raise ValueError(packet.get('message') or 'LLDB could not launch the Swift program.')
        elif kind == 'event':
            name = packet.get('event')
            body = packet.get('body') or {}
            if name == 'output':
                output = str(body.get('output', ''))
                if self.output < 28000:
                    print(output[:4000], end='', flush=True)
                    self.output += len(output)
            elif name == 'exited':
                self.exit_code = body.get('exitCode', 1)
                self.events.append((name, body))
            elif name in ('initialized', 'stopped', 'terminated'):
                self.events.append((name, body))
        elif kind == 'request':
            self.sequence += 1
            self.write(dict(seq=self.sequence, type='response', command=packet.get('command'),
                            request_seq=packet.get('seq'), success=False,
                            message='This local debugger has no external terminal adapter.'))

    # EN: Send command and wait for its response during the current operation.
    # RU: Отправляет command и ждёт ответ в пределах текущей операции.
    def request(self, command, **arguments):
        sequence = self.send(command, **arguments)
        while sequence not in self.responses:
            self.read(self.deadline)
        response = self.responses.pop(sequence)
        if not response.get('success'):
            raise ValueError(response.get('message') or f'LLDB rejected {command}.')
        return response.get('body') or {}

    # EN: Return the next event in names, preserving other events in the queue.
    # RU: Возвращает очередное событие из names, сохраняя остальные в очереди.
    def event(self, names):
        while True:
            for index, event in enumerate(self.events):
                if event[0] in names:
                    del self.events[index]
                    return event
            self.read(self.deadline)

    # EN: End the local session and reap the debugger on success or error.
    # RU: Завершает локальный сеанс и отладчик при успехе и ошибке.
    def close(self):
        if self.child.poll() is None:
            try:
                self.send('disconnect', terminateDebuggee=True)
                self.child.wait(timeout=0.8)
            except (OSError, subprocess.TimeoutExpired):
                self.child.kill()
                self.child.wait()


# EN: Find a Swift-matched tool using its configured override, toolchain or default PATH lookup.
# RU: Ищет инструмент Swift через заданный путь, комплект Swift или PATH.
def swift_tool(variable, names, alongside=None):
    configured = os.environ.get(variable)
    if configured:
        found = shutil.which(configured)
        if not found:
            raise FileNotFoundError(f'The tool configured in {variable} was not found.')
        return found
    if alongside:
        for directory in (Path(alongside).parent, Path(alongside).resolve().parent):
            for name in names:
                found = shutil.which(str(directory / name))
                if found:
                    return found
    if shutil.which('xcrun'):
        for name in names:
            result = subprocess.run(['xcrun', '--find', name], text=True, capture_output=True, timeout=4)
            if result.returncode == 0:
                return result.stdout.strip()
    for name in names:
        found = shutil.which(name)
        if found:
            return found
    return None


# EN: Inspect dap thread and frame data. Mark files in root and optionally collect all thread stacks.
# RU: Показывает поток и кадр point в dap. Помечает файлы из root, по выбору снимает все стеки.
def inspect(dap, root, point, thread, all_threads=False):
    threads = dap.request('threads').get('threads', [])
    if not threads:
        return
    selected = point.get('thread') or thread or threads[0]['id']
    print('Threads: ' + ', '.join(f"{item['id']} {item.get('name', '')}" for item in threads[:16]), flush=True)
    ids = [selected]
    if all_threads:
        ids.extend(item['id'] for item in threads[:8] if item['id'] != selected)
    for identifier in ids:
        frames = dap.request('stackTrace', threadId=identifier, startFrame=0, levels=14).get('stackFrames', [])
        for index, frame in enumerate(frames):
            source = (frame.get('source') or {}).get('path')
            location = f'{source}:{frame.get("line", 0)}' if source else ''
            print(f'#{index} {location} · {frame.get("name", "")}'[:1200], flush=True)
            if source and frame.get('line', 0) > 0:
                try:
                    relative = Path(source).resolve().relative_to(root).as_posix()
                    if not any(character in relative for character in '\t\r\n'):
                        print(f'SOURCE\t{relative}\t{frame["line"]}', flush=True)
                except (ValueError, OSError):
                    pass
        frame = point.get('frame', 0)
        if identifier == selected and frame < len(frames):
            scopes = dap.request('scopes', frameId=frames[frame]['id']).get('scopes', [])
            for scope in [item for item in scopes if not item.get('expensive')][:3]:
                values = dap.request('variables', variablesReference=scope['variablesReference'],
                                     start=0, count=24).get('variables', [])
                for value in values[:24]:
                    print(f'{value.get("name", "")} = {value.get("value", "")}'[:700], flush=True)


# EN: Run Swift target and args through adapter with typed observations on sources below root.
# RU: Запускает target Swift с args через adapter и наблюдениями в исходниках root.
def swift_session(adapter, root, target, args, observations, timeout):
    dap = Dap(adapter, timeout)
    commands = {'next': 'next', 'step': 'stepIn', 'finish': 'stepOut', 'continue': 'continue'}
    endings = {'stopped', 'exited', 'terminated'}
    thread = 0
    armed = None

    # EN: Replace the single source breakpoint with point, clearing any former source.
    # RU: Заменяет прежнюю точку останова на point, очищая предыдущий файл.
    def arm(point):
        nonlocal armed
        source = point.get('file')
        if armed and armed != source:
            dap.request('setBreakpoints', source={'path': armed}, breakpoints=[])
        if source:
            dap.request('setBreakpoints', source={'path': source}, breakpoints=[{'line': point['line']}])
        armed = source

    try:
        dap.request('initialize', adapterID='lldb-dap', linesStartAt1=True, columnsStartAt1=True,
                    supportsRunInTerminalRequest=False, pathFormat='path')
        dap.launch = dap.send('launch', name='Geany Swift', type='lldb-dap', request='launch',
                             program=target, args=args, cwd=os.getcwd(), sourcePath=root,
                             stopOnEntry=False, disableASLR=False, enableAutoVariableSummaries=False)
        dap.event({'initialized'})
        if observations:
            arm(observations[0])
        dap.request('configurationDone')
        event, body = dap.event(endings)
        if not observations:
            if event == 'stopped':
                thread = body.get('threadId', 0)
                print(body.get('description') or body.get('reason') or 'Swift program stopped.', flush=True)
                inspect(dap, root, {}, thread, all_threads=True)
                return 1
            return dap.exit_code if dap.exit_code is not None else 0

        for index, point in enumerate(observations):
            if index:
                arm(point)
                if point['file']:
                    dap.request('continue', threadId=thread)
                    event, body = dap.event(endings)
            if event != 'stopped':
                print('Swift program exited before the requested observation.', flush=True)
                return dap.exit_code or 1
            thread = point.get('thread') or body.get('threadId') or thread
            reason = body.get('reason')
            if reason == 'exception':
                print(body.get('description') or 'Swift exception', flush=True)
                inspect(dap, root, point, thread, all_threads=True)
                return 1
            if point['step'] == 'continue':
                if index + 1 < len(observations) and observations[index + 1]['file']:
                    continue
                dap.request('continue', threadId=thread)
                event, body = dap.event(endings)
                if event != 'stopped':
                    return dap.exit_code or (0 if index + 1 == len(observations) else 1)
            elif point['step'] in ('next', 'step', 'finish'):
                dap.request(commands[point['step']], threadId=thread)
                event, body = dap.event(endings)
                if event != 'stopped':
                    print('Swift program exited during the requested step.', flush=True)
                    return dap.exit_code or 1
                thread = body.get('threadId') or thread
            if body.get('reason') == 'exception':
                print(body.get('description') or 'Swift exception', flush=True)
                inspect(dap, root, point, body.get('threadId') or thread, all_threads=True)
                return 1
            inspect(dap, root, point, body.get('threadId') or thread)
        return 0
    except TimeoutError:
        print('Swift LLDB timed out; attempting to collect thread stacks.', flush=True)
        dap.deadline = time.monotonic() + 2
        try:
            if not thread:
                threads = dap.request('threads').get('threads', [])
                thread = threads[0]['id'] if threads else 0
            if thread:
                dap.request('pause', threadId=thread)
                event, body = dap.event(endings)
                if event == 'stopped':
                    inspect(dap, root, {}, body.get('threadId') or thread, all_threads=True)
        except (TimeoutError, EOFError, OSError, ValueError):
            pass
        return 124
    finally:
        dap.close()


# EN: Compile a single Swift source when given one; otherwise run the built executable in argv.
# RU: Собирает одиночный исходник Swift либо запускает готовый исполняемый файл из argv.
def observe_swift(root, argv, observations, timeout):
    compiler = swift_tool('GEANY_INSIGHT_SWIFTC', ('swiftc',))
    adapter = swift_tool('GEANY_INSIGHT_LLDB_DAP', ('lldb-dap', 'lldb-vscode'), alongside=compiler)
    if not adapter:
        raise FileNotFoundError('Install Swift LLDB with lldb-dap or set GEANY_INSIGHT_LLDB_DAP.')
    entry = Path(argv[0]).resolve(strict=True)
    try:
        entry.relative_to(Path(root).resolve(strict=True))
    except ValueError:
        raise ValueError('The Swift entry must resolve inside the saved checkout.') from None
    if entry.suffix.lower() != '.swift':
        return swift_session(adapter, root, str(entry), argv[1:], observations, timeout)
    if not compiler:
        raise FileNotFoundError('Install swiftc or set GEANY_INSIGHT_SWIFTC to build a single Swift file.')
    with tempfile.TemporaryDirectory(prefix='geany-swift-debug-') as name:
        target = Path(name) / ('program.exe' if os.name == 'nt' else 'program')
        start = time.monotonic()
        built = subprocess.run([compiler, '-g', '-Onone', str(entry), '-o', str(target)], timeout=timeout)
        if built.returncode:
            return built.returncode
        remaining = max(1, timeout - (time.monotonic() - start))
        return swift_session(adapter, root, str(target), argv[1:], observations, remaining)
