# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Adapt local Python, Lua, Java and POSIX shell debuggers to typed AI observations.
# RU: Подключает локальные отладчики Python, Lua, Java и POSIX shell к типизированным запросам ИИ.
import base64
import faulthandler
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile
import time
import traceback


TOOLS = Path(__file__).resolve().parent


class Observed(BaseException):
    """EN: Stop a probe after its last observation. RU: Завершает прогон после последнего осмотра."""


class PythonTrace:
    """EN: Trace source locations in the checkout. RU: Отслеживает исходники в рабочей копии."""

    # EN: Keep requested observations below root. RU: Хранит observations для исходников под root.
    def __init__(self, root, observations):
        self.root = os.path.normcase(os.path.abspath(root)) + os.sep
        self.observations = iter(observations)
        self.point = next(self.observations)
        self.depth = None
        self.cache = {}

    # EN: Return a normalized project filename for frame or an empty string.
    # RU: Возвращает нормализованный исходник проекта для frame либо пустую строку.
    def file(self, frame):
        raw = frame.f_code.co_filename
        if raw.startswith("<"):
            return ""
        if raw not in self.cache:
            name = os.path.normcase(os.path.abspath(raw))
            self.cache[raw] = name if name.startswith(self.root) else ''
        return self.cache[raw]

    # EN: Show up to twelve frames and safe values from the requested frame at point.
    # RU: Показывает до двенадцати кадров и простые значения из кадра point.
    def inspect(self, stack, point):
        for frame in stack[:12]:
            print(f'{self.file(frame)}:{frame.f_lineno} · {frame.f_code.co_name}', flush=True)
        index = point['frame']
        if index < len(stack):
            for name, value in list(stack[index].f_locals.items())[:24]:
                if type(value) in (str, bytes):
                    representation = repr(value[:160])
                elif value is None or type(value) in (int, float, bool):
                    representation = repr(value)
                else:
                    representation = '<' + type(value).__name__ + '>'
                print(f'{name} = {representation[:220]}', flush=True)

    # EN: Handle line events at frame, advancing the requested breakpoint or step sequence.
    # RU: Обрабатывает строки frame, двигаясь по точкам останова и шагам.
    def trace(self, frame, event, _argument):
        name = self.file(frame)
        if not name or event != 'line':
            return self.trace if name else None
        stack, cursor = [], frame
        while cursor:
            if self.file(cursor):
                stack.append(cursor)
            cursor = cursor.f_back
        point = self.point
        depth = len(stack)
        if self.depth:
            mode, maximum = self.depth
            if (mode == 'next' and depth > maximum) or (mode == 'finish' and depth >= maximum):
                return self.trace
            self.depth = None
        elif point['file'] and (name != os.path.normcase(point['file']) or point['line'] != frame.f_lineno):
            return self.trace
        elif point['step'] in ('next', 'step', 'finish'):
            self.depth = point['step'], depth
            return self.trace
        elif point['step'] == 'continue':
            self.point = next(self.observations, None)
            if self.point is None:
                sys.settrace(None)
            return self.trace
        self.inspect(stack, point)
        self.point = next(self.observations, None)
        while self.point and not self.point['file'] and self.point['step'] == 'inspect':
            self.inspect(stack, self.point)
            self.point = next(self.observations, None)
        if self.point is None:
            raise Observed
        if not self.point['file'] and self.point['step'] in ('next', 'step', 'finish'):
            self.depth = self.point['step'], depth
        elif not self.point['file'] and self.point['step'] == 'continue':
            self.point = next(self.observations, None)
            if self.point is None:
                sys.settrace(None)
        return self.trace


# EN: Run Python argv with optional checkout observations and a watchdog traceback.
# RU: Запускает Python argv с наблюдениями в root и выводом стека при тайм-ауте.
def python(root, argv, observations, timeout):
    if observations:
        adapter = PythonTrace(root, observations)
        sys.settrace(adapter.trace)
    sys.argv = argv
    sys.path.insert(0, str(Path(argv[0]).parent))
    faulthandler.dump_traceback_later(timeout, exit=True)
    try:
        runpy.run_path(argv[0], run_name='__main__')
        return 0
    except Observed:
        return 0
    except SystemExit as exc:
        return exc.code
    except Exception:
        traceback.print_exc()
        return 1
    finally:
        sys.settrace(None)
        faulthandler.cancel_dump_traceback_later()


# EN: Resolve an explicitly configured or standard interpreter for backend.
# RU: Находит настроенный либо стандартный интерпретатор backend.
def interpreter(backend):
    choices = {
        'lua': ('GEANY_INSIGHT_LUA', ('lua', 'lua5.4', 'lua5.3', 'luajit')),
        'java': ('GEANY_INSIGHT_JAVA', ('java',)),
        'bash': ('GEANY_INSIGHT_BASH', ('bash',)),
        'ash': ('GEANY_INSIGHT_ASH', ('ash', 'busybox')),
    }
    environment, defaults = choices[backend]
    configured = os.environ.get(environment)
    for name in (configured,) if configured else defaults:
        path = shutil.which(name)
        if path:
            return [path, 'ash'] if backend == 'ash' and Path(path).stem.lower().startswith('busybox') else [path]
    raise FileNotFoundError(f'{backend} interpreter was not found. Configure {environment}.')


# EN: Run Lua argv with the small debug-hook adapter when observations are requested.
# RU: Запускает Lua argv, подключая отладочный hook при наличии observations.
def lua(argv, observations, timeout):
    command = interpreter('lua')
    if not observations:
        return subprocess.call([*command, *argv], timeout=timeout)
    payload = []
    for point in observations:
        payload.extend((point['file'], str(point['line']), point['step'], str(point['frame'])))
    return subprocess.call([*command, str(TOOLS / 'ai_automatic_lua.lua'), str(len(observations)),
                            *payload, *argv], timeout=timeout)


class FileSession:
    """EN: Control an existing Geany debugger via its file protocol.
    RU: Управляет штатным отладчиком Geany по файловому протоколу."""

    # EN: Open process argv using events and control in folder until timeout seconds.
    # RU: Запускает argv с events/control в folder на срок timeout секунд.
    def __init__(self, argv, folder, timeout):
        self.events = folder / 'events'
        self.control = folder / 'control'
        self.breakpoints = folder / 'breakpoints'
        for file in (self.events, self.control, self.breakpoints):
            file.touch()
        self.pending = ''
        self.serial = 0
        self.deadline = time.monotonic() + timeout
        self.child = subprocess.Popen(argv, stdin=subprocess.DEVNULL)
        self.stream = self.events.open(encoding='utf-8', errors='replace')

    # EN: Wait for an event in kinds, printing stack and locals received on the way.
    # RU: Ждёт событие kinds и выводит стек и переменные, полученные по пути.
    def take(self, kinds):
        while time.monotonic() < self.deadline:
            chunk = self.stream.readline(65536)
            self.pending += chunk
            if self.pending.endswith('\n'):
                row = self.pending.rstrip('\n').split('\t')
                self.pending = ''
                if row[0] == '1' and len(row) == 3:
                    label, value = (base64.b64decode(item).decode('utf-8', 'replace') for item in row[1:])
                    print(label + ': ' + value[:4000], flush=True)
                if row[0] in kinds:
                    return row
            elif not chunk:
                if self.child.poll() is not None:
                    return None
                time.sleep(0.02)
            elif len(self.pending) > 65536:
                raise ValueError('Debugger supplied an oversized event.')
        raise TimeoutError('Debugger observation timed out.')

    # EN: Atomically publish body with a request serial for step or inspect.
    # RU: Атомарно публикует body с номером запроса шага или осмотра.
    def send(self, body):
        self.serial += 1
        updated = self.control.with_suffix('.next')
        updated.write_text(body.format(serial=self.serial) + '\n', encoding='utf-8')
        updated.replace(self.control)

    # EN: Close private files and stop the paused child. RU: Закрывает файлы и завершает остановленный процесс.
    def close(self):
        self.stream.close()
        if self.child.poll() is None:
            self.child.terminate()
            try:
                self.child.wait(timeout=0.5)
            except subprocess.TimeoutExpired:
                self.child.kill()
                self.child.wait()


# EN: Drive JavaRunner using argv, its source snapshot and the existing JDI step protocol.
# RU: Управляет JavaRunner с argv, снимком исходника и штатным протоколом шагов JDI.
def java(argv, observations, timeout):
    with tempfile.TemporaryDirectory(prefix='geany-java-observe-') as name:
        folder = Path(name)
        source = folder / 'snapshot.java'
        shutil.copyfile(argv[0], source)
        command = [*interpreter('java'), str(TOOLS / 'JavaRunner.java'), 'debug' if observations else 'run',
                   str(source), str(folder / 'events'), str(folder / 'control'), argv[0], *argv[1:]]
        if not observations:
            return subprocess.call(command, timeout=timeout)
        session = FileSession(command, folder, timeout)
        try:
            row = session.take({'step'})
            for point in observations:
                if point['file'] and os.path.normcase(point['file']) != os.path.normcase(argv[0]):
                    raise ValueError('Java breakpoints currently use the entry source and its nested types.')
                if row and point['line'] and int(row[1]) != point['line']:
                    session.breakpoints.write_text(str(point['line']) + '\n', encoding='utf-8')
                    session.send('{serial} continue')
                    row = session.take({'step'})
                    session.breakpoints.write_text('', encoding='utf-8')
                if not row:
                    return 1
                step = {'next': 'over', 'step': 'into', 'finish': 'out', 'continue': 'continue'}.get(point['step'])
                if step:
                    session.send('{serial} ' + step)
                    row = session.take({'step'})
                    if not row and step != 'continue':
                        return 1
                if row:
                    print(f'{argv[0]}:{row[1]}', flush=True)
            return 0
        finally:
            if session.child.poll() is None:
                try:
                    session.send('{serial} stop')
                    session.child.wait(timeout=0.4)
                except subprocess.TimeoutExpired:
                    pass
            session.close()


# EN: Drive Geany's instrumented Bash/ash statement engine. Observations may inspect a variable.
# RU: Управляет шагами штатного движка Bash/ash. Наблюдение может запросить значение переменной.
def shell(backend, argv, observations, timeout):
    command = interpreter(backend)
    if not observations:
        return subprocess.call([*command, *argv], timeout=timeout)
    with tempfile.TemporaryDirectory(prefix='geany-shell-observe-') as name:
        folder = Path(name)
        source = folder / 'source'
        shutil.copyfile(argv[0], source)
        driver = [sys.executable, '-I', str(TOOLS / 'shell_debug.py'), str(source), str(folder / 'events'),
                  str(folder / 'control'), command[0], command[1] if len(command) > 1 else '', *argv[1:]]
        session = FileSession(driver, folder, timeout)
        ranges = {}
        try:
            row = session.take({'range', 'step'})
            while row and row[0] == 'range':
                ranges[int(row[1])] = int(row[2])
                row = session.take({'range', 'step'})
            for point in observations:
                if point['file'] and os.path.normcase(point['file']) != os.path.normcase(argv[0]):
                    raise ValueError('Shell debugging uses statement locations in the entry script.')
                if not row:
                    return 1
                line = point['line']
                current = int(row[1])
                if line and not current <= line <= ranges.get(current, current):
                    gate = next((start for start, end in ranges.items() if start <= line <= end), None)
                    if gate is None:
                        raise ValueError('No executable shell statement at the requested line.')
                    session.send(str(current) + ' {serial} until ' + str(gate))
                    row = session.take({'step'})
                    if not row:
                        return 1
                if point['step'] in ('next', 'step', 'continue', 'finish'):
                    session.send(row[1] + ' {serial} ' + ('continue' if point['step'] == 'continue' else 'step') + ' 0')
                    row = session.take({'step'})
                    if not row:
                        return 0 if point['step'] == 'continue' else 1
                print(f'{argv[0]}:{row[1]}', flush=True)
                if point['variable']:
                    session.send(row[1] + ' {serial} inspect ' + point['variable'])
                    result = session.take({'inspected', 'inspect-error'})
                    if result and result[0] == 'inspected':
                        value = (folder / 'variable').read_text(encoding='utf-8', errors='replace')[:4000]
                        print(point['variable'] + ': ' + value, flush=True)
            return 0
        finally:
            session.close()


# EN: Route a typed request for backend, with root and argv from the saved checkout.
# RU: Передаёт запрос backend с root и argv из сохранённой копии.
def observe(backend, root, argv, observations, timeout):
    if backend == 'python':
        return python(root, argv, observations, timeout)
    if backend == 'lua':
        return lua(argv, observations, timeout)
    if backend == 'java':
        return java(argv, observations, timeout)
    if backend in ('bash', 'ash'):
        return shell(backend, argv, observations, timeout)
    raise ValueError('Unknown debugger backend.')
