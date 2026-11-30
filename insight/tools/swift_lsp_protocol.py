# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Validates SourceKit-LSP frames and encodes the editor bridge's wire fields.
# RU: Проверяет кадры SourceKit-LSP и кодирует поля протокола моста редактора.

import base64
import json
import sys

MAX_FRAME = 16 * 1024 * 1024


# EN: Return UTF-8 text encoded as a single field, limited to size characters.
# RU: Возвращает текст UTF-8 как одно поле, ограничивая его size символами.
def field(value, size=4096):
    return base64.b64encode(value[:size].encode("utf-8", errors="replace")).decode("ascii")


# EN: Decode the Base64 UTF-8 bytes in value or raise on invalid input.
# RU: Декодирует байты Base64 UTF-8 из value, выдавая ошибку при неверном вводе.
def decode(value):
    return base64.b64decode(value, validate=True).decode("utf-8")


# EN: Send editor fields as a single ASCII line with a platform-independent terminator.
# RU: Отправляет fields редактору строкой ASCII с единым окончанием для всех платформ.
def write_editor(*fields):
    packet = "\t".join(map(str, fields)).encode("ascii") + b"\n"
    sys.stdout.buffer.write(packet)
    sys.stdout.buffer.flush()


# EN: Read one bounded LSP object from stream. EOF returns None, malformed frames raise.
# RU: Читает один ограниченный объект LSP из stream. EOF даёт None, ошибки вызывают исключение.
def read_frame(stream):
    length = None
    for index in range(32):
        header = stream.readline(4097)
        if not header and index == 0:
            return None
        if not header.endswith(b"\n"):
            raise ValueError("Invalid SourceKit-LSP header")
        if not header.strip():
            break
        key, separator, value = header.partition(b":")
        if separator and key.lower() == b"content-length":
            if length is not None or not value.strip().isdigit():
                raise ValueError("Invalid SourceKit-LSP frame length")
            length = int(value)
    else:
        raise ValueError("Too many SourceKit-LSP headers")
    if length is None or not 0 < length <= MAX_FRAME:
        raise ValueError("SourceKit-LSP frame exceeds the size limit")
    payload = stream.read(length)
    if len(payload) != length:
        raise ValueError("Incomplete SourceKit-LSP frame")
    packet = json.loads(payload)
    if not isinstance(packet, dict):
        raise ValueError("Expected a SourceKit-LSP object")
    return packet


# EN: Return four validated UTF-16 coordinates from extent, or None for invalid ranges.
# RU: Возвращает четыре проверенные координаты UTF-16 из extent либо None при ошибке.
def coordinates(extent):
    try:
        start, end = extent["start"], extent["end"]
        numbers = (start["line"], start["character"], end["line"], end["character"])
    except (TypeError, KeyError):
        return None
    return numbers if all(type(item) is int and 0 <= item < 2**31 for item in numbers) else None
