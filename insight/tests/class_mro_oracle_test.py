#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Compare the production C3 implementation with CPython on generated test-only classes; no project source is imported.
# RU: Сравнивает рабочую реализацию C3 с CPython на сгенерированных тестовых классах; исходники проекта не импортируются.
import ctypes
from pathlib import Path
import random
import subprocess
import tempfile


class Node(ctypes.Structure):
    _fields_ = [('bases', ctypes.POINTER(ctypes.c_uint)), ('count', ctypes.c_size_t)]


# EN: Compile the production C3 core, then verify seeded valid/inconsistent class orders against CPython; failures raise assertions.
# RU: Компилирует рабочее ядро C3 и проверяет воспроизводимые допустимые/противоречивые порядки через CPython; ошибки вызывают assertions.
def main():
    root = Path(__file__).resolve().parents[2]
    randomizer = random.Random(281129)
    checked = rejected = 0
    with tempfile.TemporaryDirectory(prefix='mro-oracle-', dir=Path.cwd()) as directory:
        shared = Path(directory) / 'mro.so'
        subprocess.run(['cc', '-std=c99', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                        str(root / 'insight/core/class_mro.c'), '-o', str(shared)], check=True)
        library = ctypes.CDLL(str(shared))
        library.insight_class_mro.argtypes = [ctypes.POINTER(Node), ctypes.c_size_t, ctypes.c_uint,
                                             ctypes.POINTER(ctypes.c_uint), ctypes.c_size_t,
                                             ctypes.POINTER(ctypes.c_size_t)]
        library.insight_class_mro.restype = ctypes.c_int
        for trial in range(400):
            classes = [object]
            arrays = []
            graph = []
            for index in range(24):
                if not index:
                    bases = []
                    created = object
                else:
                    candidates = [n for n, value in enumerate(classes) if value is not None]
                    bases = randomizer.sample(candidates, min(len(candidates), randomizer.randint(1, 3)))
                    try:
                        created = type(f'Trial{trial}Class{index}', tuple(classes[n] for n in bases), {})
                    except TypeError:
                        created = None
                array = (ctypes.c_uint * len(bases))(*bases)
                arrays.append(array)
                graph.append(Node(array, len(bases)))
                if index:
                    classes.append(created)
                nodes = (Node * len(graph))(*graph)
                output = (ctypes.c_uint * 512)()
                total = ctypes.c_size_t()
                status = library.insight_class_mro(nodes, len(graph), index, output, 512, ctypes.byref(total))
                if created is None:
                    assert status == 4 and total.value == 0, (trial, index, status)
                    rejected += 1
                else:
                    expected = [classes.index(value) for value in created.__mro__]
                    assert status == 0 and list(output)[:total.value] == expected, (trial, index, status, expected)
                    checked += 1
    print(f'Production C3 / CPython oracle: {checked} exact orders, {rejected} precedence refusals passed')


if __name__ == '__main__':
    main()
