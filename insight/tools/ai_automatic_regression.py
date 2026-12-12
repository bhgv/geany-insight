# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Run a generated local check and distinguish an assertion from a runner error.
# RU: Выполняет созданный локальный тест и отличает ошибку проверки от сбоя запуска.
import runpy
import sys
import traceback


# EN: Run check() from path. Report AssertionError separately from an invalid test.
# RU: Выполняет check() из path. Отдельно сообщает AssertionError и ошибку теста.
def main(path):
    try:
        verify = runpy.run_path(path)['check']
        verify()
    except AssertionError:
        traceback.print_exc()
        return 3
    except BaseException:
        traceback.print_exc()
        return 2
    print('Regression assertion passed.')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1]))
