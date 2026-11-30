# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Runs a Python editor snapshot and records explicit and automatic inline values.
# RU: Запускает снимок буфера Python и записывает явные и автоматические значения.

import ast
import base64
import io
import itertools
import linecache
import os
from pathlib import Path
import sys
import threading
import tokenize
import traceback
import types
import uuid


EVENT_LIMIT = 96 * 1024
VALUE_LIMIT = 512
ITEM_LIMIT = 6


# EN: Preview value to a bounded depth without calling user implementations of repr.
# RU: Показывает value до глубины depth без вызова пользовательских реализаций repr.
def preview(value, depth=0):
    kind = type(value)
    if kind is str or kind is bytes:
        return repr(value[:96]) + ("…" if len(value) > 96 else "")
    if kind is int and int.bit_length(value) > 512:
        return f"<int, {int.bit_length(value)} bits>"
    if value is None or kind is bool or kind is int or kind is float or kind is complex:
        return repr(value)
    if kind is list or kind is tuple or kind is dict or kind is set or kind is frozenset:
        if depth >= 2:
            return "…"
        return preview_collection(value, kind, depth + 1)
    return "<" + type.__getattribute__(kind, "__name__") + ">"


# EN: Format up to ITEM_LIMIT children of a built-in collection value of kind at depth.
# RU: Форматирует до ITEM_LIMIT элементов встроенной коллекции value типа kind на глубине depth.
def preview_collection(value, kind, depth):
    if kind is dict:
        elements = [preview(key, depth) + ": " + preview(item, depth)
                    for key, item in itertools.islice(value.items(), ITEM_LIMIT)]
    else:
        elements = [preview(item, depth) for item in itertools.islice(value, ITEM_LIMIT)]
    if len(value) > ITEM_LIMIT:
        elements.append("…")
    contents = ", ".join(elements)
    if kind is list:
        return "[" + contents + "]"
    if kind is tuple:
        return "(" + contents + ("," if len(value) == 1 else "") + ")"
    if kind is set:
        return "{" + contents + "}" if elements else "set()"
    if kind is frozenset:
        return "frozenset({" + contents + "})" if elements else "frozenset()"
    return "{" + contents + "}"


class Values:
    # EN: Open event path, retaining filename for watch; enabled controls value logging.
    # RU: Открывает path событий и запоминает filename для watch; enabled включает запись значений.
    def __init__(self, path, filename, enabled):
        self.file = open(path, "ab", buffering=0) if path else None
        self.filename = filename
        self.remaining = EVENT_LIMIT if enabled else 0
        self.lock = threading.Lock()

    # EN: Record the bounded preview of value on line without interrupting the script on failure.
    # RU: Записывает краткое значение value для line, сохраняя выполнение скрипта при ошибке.
    def record(self, line, value):
        if not self.file:
            return
        with self.lock:
            if not self.remaining:
                return
            try:
                text = preview(value)
                if len(text) > VALUE_LIMIT:
                    text = text[:VALUE_LIMIT - 1] + "…"
                encoded = base64.b64encode(text.encode("utf-8", errors="backslashreplace"))
                record = str(line).encode("ascii") + b"\t\t" + encoded + b"\n"
                if len(record) > self.remaining:
                    self.remaining = 0
                    return
                self.remaining -= len(record)
                self.file.write(record)
            except OSError:
                self.remaining = 0
            except (RuntimeError, ValueError):
                pass

    # EN: Record value from the current script and return that same object.
    # RU: Записывает value из текущего скрипта и возвращает тот же объект.
    def watch(self, value):
        frame = sys._getframe(1)
        if frame.f_code.co_filename == self.filename:
            self.record(frame.f_lineno, value)
        return value

    # EN: Record an automatic expression value on line when it is useful to display.
    # RU: Записывает результат выражения value рядом со строкой line, если есть значение.
    def expression(self, line, value):
        if value is not None:
            self.record(line, value)

    # EN: Record an error line independently of the inline-value quota.
    # RU: Записывает строку ошибки line независимо от исчерпания лимита значений.
    def error(self, line):
        if self.file and isinstance(line, int) and line > 0:
            with self.lock:
                try:
                    self.file.write(f"error\t{line}\n".encode("ascii"))
                except OSError:
                    pass


class Expressions(ast.NodeTransformer):
    # EN: Prepare to instrument tree with recorder while preserving actual docstrings.
    # RU: Готовит вставку recorder в tree с сохранением настоящих строк документации.
    def __init__(self, tree, recorder):
        self.recorder = recorder
        self.docstrings = {scope.body[0] for scope in ast.walk(tree)
                           if isinstance(scope, (ast.Module, ast.ClassDef, ast.FunctionDef, ast.AsyncFunctionDef))
                           and scope.body and isinstance(scope.body[0], ast.Expr)
                           and isinstance(scope.body[0].value, ast.Constant)
                           and isinstance(scope.body[0].value.value, str)}

    # EN: Wrap expression statement node so its original expression is evaluated once.
    # RU: Оборачивает инструкцию-выражение node, вычисляя исходное выражение один раз.
    def visit_Expr(self, node):
        value = node.value
        if node in self.docstrings or (
            isinstance(value, ast.Call) and isinstance(value.func, ast.Name) and value.func.id == "watch"
        ):
            return node
        call = ast.Call(func=ast.Name(id=self.recorder, ctx=ast.Load()),
                        args=[ast.Constant(value=node.lineno), value], keywords=[])
        return ast.copy_location(ast.Expr(value=call), node)


# EN: Remove the selection's outer indent from source, preserving literal content and line numbers.
# RU: Удаляет внешний отступ выделения из source, сохраняя содержимое строковых литералов и номера строк.
def dedent_selection(source):
    source = source.replace("\r\n", "\n").replace("\r", "\n")
    ignored = {tokenize.NL, tokenize.NEWLINE, tokenize.COMMENT}
    protected = set()
    strings = []
    try:
        tokens = tokenize.generate_tokens(io.StringIO(source).readline)
        first = next(token for token in tokens if token.type not in ignored)
        if first.type != tokenize.INDENT:
            return source
        indent = first.string
        for token in tokens:
            kind = tokenize.tok_name[token.type]
            if token.type == tokenize.STRING:
                protected.update(range(token.start[0] + 1, token.end[0] + 1))
            elif kind in ("FSTRING_START", "TSTRING_START"):
                strings.append(token.start[0])
            elif kind in ("FSTRING_END", "TSTRING_END"):
                protected.update(range(strings.pop() + 1, token.end[0] + 1))
    except (SyntaxError, tokenize.TokenError, StopIteration):
        return source
    return "\n".join(line[len(indent):] if number not in protected and line.startswith(indent)
                     else line for number, line in enumerate(source.split("\n"), 1))


# EN: Return the innermost line of filename in a runtime error's traceback chain, or zero.
# RU: Возвращает строку ближайшего кадра filename в цепочке chain исключения либо ноль.
def error_line(chain, filename):
    line = 0
    while chain:
        if chain.tb_frame.f_code.co_filename == filename:
            line = chain.tb_lineno
        chain = chain.tb_next
    return line


# EN: Run the UTF-8 snapshot at source_path as filename. events records values/errors.
# mode controls watches and expressions. selection enables indentation normalization.
# RU: Запускает снимок UTF-8 из source_path как filename. events записывает значения и ошибки.
# mode управляет watch и выражениями. selection включает нормализацию отступов.
def run(source_path, filename, events, mode, selection):
    source = Path(source_path).read_bytes().decode("utf-8-sig")
    if selection == "1":
        source = dedent_selection(source)
    values = Values(events, filename, mode != "off")
    module = types.ModuleType("__main__")
    module.__dict__.update(__file__=filename, __spec__=None, __package__=None, watch=values.watch)
    try:
        source_tree = source
        if mode == "expressions":
            original = ast.parse(source, filename=filename)
            recorder = "_geany_playground_" + uuid.uuid4().hex
            module.__dict__[recorder] = values.expression
            source_tree = ast.fix_missing_locations(Expressions(original, recorder).visit(original))
        code = compile(source_tree, filename, "exec", dont_inherit=True)
    except SyntaxError as problem:
        values.error(problem.lineno)
        raise
    linecache.cache[filename] = (len(source), None, io.StringIO(source, newline=None).readlines(), filename)
    sys.modules["__main__"] = module
    sys.path[0:1] = [os.getcwd()]
    sys.argv[:] = [filename]
    try:
        exec(code, module.__dict__)
    except SystemExit:
        raise
    except BaseException as problem:
        values.error(error_line(problem.__traceback__, filename))
        traceback.print_exception(type(problem), problem, problem.__traceback__.tb_next)
        return 1
    return 0


# EN: Use arguments from the editor, returning the script or startup exit status.
# RU: Принимает arguments от редактора и возвращает код завершения скрипта или запуска.
def main(arguments):
    if sys.version_info < (3, 8) or len(arguments) != 5:
        print("Python Playground requires Python 3.8 or later", file=sys.stderr)
        return 2
    try:
        return run(*arguments)
    except (OSError, SyntaxError, UnicodeError) as problem:
        traceback.print_exception(type(problem), problem, None)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
