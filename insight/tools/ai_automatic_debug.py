# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Run typed debugger observations on an exact local checkout, including an interrupt on GDB timeouts.
# RU: Выполняет типизированные запросы отладки в точной локальной копии и прерывает GDB по тайм-ауту.
import json
from pathlib import Path
import queue
import re
import runpy
import shutil
import subprocess
import sys
import threading
import time


class Mi:
    """EN: Run one local GDB/MI process. RU: Управляет одним локальным процессом GDB/MI."""

    # EN: Start GDB argv and connect its MI output. RU: Запускает GDB argv и подключает вывод MI.
    def __init__(self, argv):
        self.child = subprocess.Popen(argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                      stderr=subprocess.STDOUT, text=True, errors='replace')
        self.reader = queue.Queue(maxsize=256)
        self.token = 0
        self.stop = None
        self.output_bytes = 0
        threading.Thread(target=self.pump, daemon=True).start()

    # EN: Forward bounded lines into self's MI reader queue. RU: Передаёт строки в ограниченную очередь MI.
    def pump(self):
        for line in iter(lambda: self.child.stdout.readline(65536), ''):
            self.reader.put(line.rstrip())
        self.reader.put(None)

    # EN: Read one MI line by deadline and retain async stop events.
    # RU: Читает строку MI до deadline и сохраняет асинхронную остановку.
    def read(self, deadline):
        try:
            line = self.reader.get(timeout=max(0, deadline - time.monotonic()))
        except queue.Empty:
            raise TimeoutError('GDB did not respond before the deadline.') from None
        if line is None:
            raise EOFError('GDB closed the session.')
        if line.startswith('*stopped,'):
            self.stop = line
        if (line.startswith(('*stopped,', '~', '@', '&')) or
                not line.startswith(('=', '^', '*', '(gdb)')) and not re.match(r'^\d+\^', line)):
            if self.output_bytes < 28000:
                print(line[:2000], flush=True)
                self.output_bytes += len(line)
        return line

    # EN: Send command and return its matching response before deadline.
    # RU: Отправляет command и возвращает соответствующий ответ до deadline.
    def send(self, command, deadline):
        self.token += 1
        prefix = str(self.token)
        self.child.stdin.write(prefix + command + '\n')
        self.child.stdin.flush()
        while True:
            result = self.read(deadline)
            if result.startswith(prefix + '^'):
                response = result[len(prefix) + 1:]
                if response.startswith('error'):
                    print(response[:2000], flush=True)
                return response

    # EN: Wait for a stop after command. A timeout interrupts all inferior threads for inspection.
    # RU: Ждёт остановки после command. Тайм-аут прерывает все потоки для осмотра.
    def execute(self, command, deadline):
        self.stop = None
        response = self.send(command, deadline)
        if response.startswith('error'):
            return 'error'
        try:
            while self.stop is None:
                self.read(deadline)
        except TimeoutError:
            print('GDB timed out; interrupting to collect thread stacks.', flush=True)
            interrupted = time.monotonic() + 2
            self.send('-exec-interrupt --all', interrupted)
            while self.stop is None:
                self.read(interrupted)
            return 'timeout'
        match = re.search(r'reason="([^"]+)"', self.stop)
        return match.group(1) if match else 'stopped'

    # EN: Display threads and selected frame data. all_frames includes a backtrace for each thread.
    # RU: Показывает потоки и данные выбранного кадра. all_frames добавляет стек каждого потока.
    def inspect(self, observation, all_frames=False):
        deadline = time.monotonic() + 2
        threads = self.send('-thread-info', deadline)
        print('Threads: ' + threads[:6500], flush=True)
        if all_frames:
            for thread in re.findall(r'(?:\{|,)id="(\d+)"', threads)[:12]:
                print('Stack thread ' + thread + ': ' +
                      self.send('-stack-list-frames --thread ' + thread + ' 0 11', deadline)[:3200], flush=True)
            if not threads.startswith('done,threads=[') or threads.startswith('done,threads=[]'):
                return
        if observation.get('thread'):
            self.send('-thread-select ' + str(observation['thread']), deadline)
        self.send('-stack-select-frame ' + str(observation.get('frame', 0)), deadline)
        print('Frames: ' + self.send('-stack-list-frames 0 11', deadline)[:6500], flush=True)
        print('Locals: ' + self.send('-stack-list-variables --all-values', deadline)[:6500], flush=True)

    # EN: Release the GDB process after a completed or interrupted run. RU: Завершает процесс GDB после запуска.
    def close(self):
        if self.child.poll() is None:
            try:
                self.child.stdin.write('-gdb-exit\n')
                self.child.stdin.flush()
                self.child.wait(timeout=0.6)
            except (OSError, subprocess.TimeoutExpired):
                self.child.kill()
                self.child.wait()


# EN: Start local GDB with argv, replay observations, and return a program or probe status before timeout.
# RU: Запускает локальный GDB с argv, повторяет observations и возвращает статус за timeout.
def gdb(argv, observations, timeout):
    binary = shutil.which('gdb') or shutil.which('gdb-multiarch')
    if not binary:
        raise FileNotFoundError('GDB was not found.')
    mi = Mi([binary, '--nx', '--quiet', '-iex', 'set auto-load off', '--interpreter=mi2', '--args', *argv])
    deadline = time.monotonic() + timeout
    commands = {'step': '-exec-step', 'next': '-exec-next', 'finish': '-exec-finish',
                'continue': '-exec-continue'}
    try:
        for command in ('mi-async on', 'confirm off', 'pagination off', 'disable-randomization off',
                        'print elements 16', 'startup-with-shell on', 'debuginfod enabled off'):
            mi.send('-gdb-set ' + command, deadline)
        if not observations:
            reason = mi.execute('-exec-run', deadline)
            if reason == 'exited-normally':
                return 0
            if reason not in ('error', 'exited'):
                mi.inspect({}, all_frames=True)
            return 124 if reason == 'timeout' else 1
        running = False
        for observation in observations:
            path, line = observation['file'], observation['line']
            reason = None
            if path:
                location = json.dumps(path + ':' + str(line), ensure_ascii=False)
                if mi.send('-break-insert -t -- ' + location, deadline).startswith('error'):
                    return 2
                reason = mi.execute('-exec-continue' if running else '-exec-run', deadline)
                running = True
            if reason not in ('timeout', 'exited', 'exited-normally', 'error'):
                if observation['thread']:
                    mi.send('-thread-select ' + str(observation['thread']), deadline)
                step = commands.get(observation['step'])
                if step and observation['frame']:
                    mi.send('-stack-select-frame ' + str(observation['frame']), deadline)
                if step:
                    reason = mi.execute(step, deadline)
            if reason == 'error':
                return 2
            if reason in ('exited', 'exited-normally'):
                print('The program exited before the requested observation.', flush=True)
                return 1
            mi.inspect(observation, all_frames=reason == 'timeout')
            if reason == 'timeout':
                return 124
        return 0
    except TimeoutError as error:
        print(error, flush=True)
        return 124
    finally:
        mi.close()


# EN: Decode the editor's typed argv and invoke the selected local language backend.
# RU: Разбирает типизированные argv редактора и запускает выбранный локальный отладчик.
def main(arguments):
    backend, root, target, timeout, size, *args = arguments
    size, timeout = int(size), max(1, int(timeout))
    observations = []
    for index in range(size):
        offset = index * 6
        path, line, step, thread, frame, variable = args[offset:offset + 6]
        observations.append(dict(file=path, line=int(line), step=step,
                                 thread=int(thread), frame=int(frame), variable=variable))
    argv = [target, *args[size * 6:]]
    if backend == 'gdb':
        return gdb(argv, observations, timeout)
    if backend == 'swift':
        swift = runpy.run_path(str(Path(__file__).with_name('ai_swift_observe.py')))
        return swift['observe_swift'](root, argv, observations, timeout)
    if backend in ('javascript', 'typescript', 'chromium'):
        node = runpy.run_path(str(Path(__file__).with_name('ai_node_observe.py')))
        if backend == 'chromium':
            return node['observe_browser'](root, argv, observations, timeout)
        return node['observe_node'](backend, root, argv, observations, timeout)
    adapters = runpy.run_path(str(Path(__file__).with_name('ai_automatic_scripts.py')))
    return adapters['observe'](backend, root, argv, observations, timeout)


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv[1:]))
    except (TimeoutError, subprocess.TimeoutExpired) as exc:
        print(exc, file=sys.stderr)
        sys.exit(124)
    except (OSError, EOFError, ValueError, subprocess.SubprocessError) as exc:
        print(exc, file=sys.stderr)
        sys.exit(2)
