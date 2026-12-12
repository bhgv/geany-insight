#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Stand in for external MI and profiling tools in automatic-workflow integration tests.
# RU: Заменяет внешние MI и профилировщики в сквозных тестах автоматического режима.
import os
from pathlib import Path
import re
import subprocess
import sys


# EN: Run a deterministic MI stub for argv, honouring launch, breakpoint, step and interrupt.
# RU: Имитирует MI для argv с запуском, точкой, шагом и прерыванием.
def gdb(argv):
    arguments = argv[argv.index('--args') + 1:]
    stopped_at_breakpoint = False
    for line in sys.stdin:
        match = re.match(r'^(\d*)(.*)$', line.rstrip())
        token, command = match.groups()
        if command.startswith('-break-insert'):
            stopped_at_breakpoint = True
        if command.startswith('-gdb-exit'):
            print(token + '^exit', flush=True)
            return
        if command == '-exec-run':
            print(token + '^running', flush=True)
            if stopped_at_breakpoint:
                print('*stopped,reason="breakpoint-hit",thread-id="1"', flush=True)
            elif not os.environ.get('GEANY_FIXTURE_GDB_HANG'):
                result = subprocess.call(arguments)
                if result:
                    print('~"Fixture inferior failed"', flush=True)
                print('*stopped,reason="' + ('exited' if result else 'exited-normally') + '"', flush=True)
        elif command in ('-exec-next', '-exec-step', '-exec-finish', '-exec-continue'):
            print(token + '^running', flush=True)
            print('~"Fixture frames: line 3 after next"', flush=True)
            print('*stopped,reason="end-stepping-range",thread-id="1"', flush=True)
        elif command == '-exec-interrupt --all':
            print(token + '^done', flush=True)
            print('*stopped,reason="signal-received",signal-name="SIGINT",thread-id="1"', flush=True)
        elif command == '-thread-info':
            print(token + '^done,threads=[{id="1"}]', flush=True)
        elif command.startswith('-stack-list-frames'):
            print(token + '^done,stack=[frame={level="0",file="source.c",line="3"}]', flush=True)
        elif command.startswith('-stack-select-frame 1'):
            print('~"Fixture selected frame 1"', flush=True)
            print(token + '^done', flush=True)
        else:
            print(token + '^done', flush=True)


# EN: Create or report controlled CPU samples from perf argv.
# RU: Создаёт или выводит тестовые замеры CPU по argv perf.
def perf(argv):
    if argv[0] == 'record':
        Path(argv[argv.index('-o') + 1]).touch()
    else:
        print('44.5\t[.] score\tsource.c:3')


# EN: Write a minimal peak-heap snapshot to the path requested by argv.
# RU: Записывает минимальный снимок пика кучи по пути из argv.
def valgrind(argv):
    destination = next(arg.split('=', 1)[1] for arg in argv if arg.startswith('--massif-out-file='))
    Path(destination.replace('%p', str(os.getpid()))).write_text(
        'snapshot=0\nmem_heap_B=100\nheap_tree=peak\n n0: 100 0x123: score (source.c:3)\n')


if __name__ == '__main__':
    {'gdb': gdb, 'perf': perf, 'valgrind': valgrind}[Path(sys.argv[0]).name](sys.argv[1:])
