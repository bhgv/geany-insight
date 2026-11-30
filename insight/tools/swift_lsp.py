#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Bridges the editor's tab-separated Swift messages to SourceKit-LSP JSON-RPC.
# RU: Передаёт табличные сообщения редактора Swift в JSON-RPC SourceKit-LSP.

import base64
import binascii
import json
import subprocess
import sys
import threading


MAX_FRAME = 16 * 1024 * 1024
MAX_COMMAND = 4 * 1024 * 1024
METHODS = {
    "completion": "textDocument/completion",
    "definition": "textDocument/definition",
    "references": "textDocument/references",
    "hover": "textDocument/hover",
}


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


class Bridge:
    # EN: Connect to server for folder and initialize concurrent protocol state.
    # RU: Подключается к server для folder и создаёт состояние параллельного обмена.
    def __init__(self, server, folder):
        self.folder = folder
        self.process = subprocess.Popen(
            [server], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL
        )
        self.lock = threading.RLock()
        self.output_lock = threading.Lock()
        self.ready = threading.Event()
        self.shutdown = threading.Event()
        self.stopping = False
        self.pull = False
        self.versions = {}
        self.inflight = {}
        self.refresh = set()
        self.pending = {}
        self.next_id = 0

    # EN: Send fields to Geany as one line, serializing writes from both threads.
    # RU: Отправляет fields в Geany одной строкой с упорядоченной записью из двух потоков.
    def emit(self, *fields):
        with self.output_lock:
            write_editor(*fields)

    # EN: Send a JSON-RPC object built from message. Caller holds self.lock.
    # RU: Отправляет объект JSON-RPC из message. Вызывающий удерживает self.lock.
    def send(self, **message):
        encoded = json.dumps({"jsonrpc": "2.0", **message}, separators=(",", ":")).encode()
        self.process.stdin.write(f"Content-Length: {len(encoded)}\r\n\r\n".encode())
        self.process.stdin.write(encoded)
        self.process.stdin.flush()

    # EN: Queue method and params with callback. Caller holds self.lock.
    # RU: Ставит method и params в очередь с callback. Вызывающий удерживает self.lock.
    def request(self, method, params, callback):
        if len(self.pending) >= 256:
            callback(None, {"message": "SourceKit-LSP has too many pending requests"})
            return
        self.next_id += 1
        self.pending[self.next_id] = callback
        self.send(id=self.next_id, method=method, params=params)

    # EN: Publish readiness or terminate setup when result/error rejects UTF-16 use.
    # RU: Сообщает о готовности или прекращает настройку, если result/error исключает UTF-16.
    def initialized(self, result, error):
        if error:
            raise ValueError(error.get("message", "Could not initialize SourceKit-LSP"))
        capabilities = result.get("capabilities", {})
        if capabilities.get("positionEncoding", "utf-16") != "utf-16":
            raise ValueError("SourceKit-LSP did not select UTF-16 positions")
        self.pull = bool(capabilities.get("diagnosticProvider"))
        self.send(method="initialized", params={})
        self.emit("ready")
        self.ready.set()

    # EN: Read JSON-RPC replies and requests until the server disconnects.
    # RU: Читает ответы и запросы JSON-RPC до отключения сервера.
    def receive(self):
        try:
            while True:
                packet = read_frame(self.process.stdout)
                if packet is None:
                    raise ValueError("SourceKit-LSP closed its output")
                with self.lock:
                    self.dispatch(packet)
        except (OSError, ValueError, TypeError, AttributeError, RecursionError) as error:
            if not self.stopping:
                self.emit("failure", field(str(error)))
        finally:
            self.ready.set()
            self.shutdown.set()

    # EN: Process a reply, notification or server request carried by packet.
    # RU: Обрабатывает ответ, уведомление или запрос сервера из packet.
    def dispatch(self, packet):
        method = packet.get("method")
        identifier = packet.get("id")
        params = packet.get("params") or {}
        if not method:
            reply = self.pending.pop(identifier, None)
            if reply:
                reply(packet.get("result"), packet.get("error"))
            return
        if identifier is not None:
            if method == "workspace/configuration":
                self.send(id=identifier, result=[None for _ in params.get("items", [])])
            elif method == "workspace/workspaceFolders":
                self.send(id=identifier, result=[{"uri": self.folder, "name": "Swift"}])
            elif method in ("client/registerCapability", "client/unregisterCapability",
                            "window/workDoneProgress/create", "workspace/diagnostic/refresh"):
                self.send(id=identifier, result=None)
                registered = method == "client/registerCapability" and any(
                    item.get("method") == "textDocument/diagnostic"
                    for item in params.get("registrations", [])
                )
                if registered:
                    self.pull = True
                if registered or method == "workspace/diagnostic/refresh":
                    for uri in self.versions:
                        self.diagnose(uri, refresh=True)
            else:
                self.send(id=identifier, error={"code": -32601, "message": "Client method unavailable"})
        elif method == "textDocument/publishDiagnostics" and not self.pull:
            self.diagnostics(params.get("uri"), params.get("version"), params.get("diagnostics", []))

    # EN: Emit bounded diagnostics for uri and version if they match the live buffer.
    # RU: Передаёт ограниченную диагностику для uri и version текущего буфера.
    def diagnostics(self, uri, version, items):
        if version is None or self.versions.get(uri) != version:
            return
        rows = ["diagnostics", field(uri), str(version)]
        for item in items[:128]:
            extent = coordinates(item.get("range"))
            message = item.get("message")
            if extent and isinstance(message, str):
                rows.extend((str(item.get("severity") or 1), *map(str, extent), field(message, 1024)))
        self.emit(*rows)

    # EN: Pull diagnostics for uri, or remember refresh if a pull is already pending.
    # RU: Запрашивает диагностику uri либо запоминает refresh при текущем запросе.
    def diagnose(self, uri, refresh=False):
        if not self.pull or uri not in self.versions:
            return
        if uri in self.inflight:
            if refresh:
                self.refresh.add(uri)
            return
        version = self.versions[uri]
        self.inflight[uri] = version

        # EN: Publish result for the captured version and retry if the buffer changed.
        # RU: Передаёт result захваченной версии и повторяет запрос при изменении буфера.
        def reply(result, error):
            if self.inflight.get(uri) == version:
                self.inflight.pop(uri)
                if not error and result:
                    self.diagnostics(uri, version, result.get("items", []))
                again = uri in self.refresh or self.versions.get(uri) != version
                self.refresh.discard(uri)
                if again:
                    self.diagnose(uri)

        self.request("textDocument/diagnostic", {"textDocument": {"uri": uri}}, reply)

    # EN: Synchronize uri with unsaved text at version and request fresh diagnostics.
    # RU: Синхронизирует uri с несохранённым text версии version и обновляет диагностику.
    def sync(self, uri, version, text):
        document = {"uri": uri, "version": version}
        if uri in self.versions:
            self.send(method="textDocument/didChange", params={
                "textDocument": document, "contentChanges": [{"text": text}],
            })
        else:
            document.update(languageId="swift", text=text)
            self.send(method="textDocument/didOpen", params={"textDocument": document})
        self.versions[uri] = version
        self.diagnose(uri)

    # EN: Emit plain completion edits from result for identifier, respecting limit.
    # RU: Передаёт текстовые правки дополнения из result для identifier в пределах limit.
    def completions(self, identifier, result, limit):
        items = result.get("items", []) if isinstance(result, dict) else result
        for item in items[:limit]:
            if item.get("additionalTextEdits") or item.get("command") or item.get("insertTextFormat") == 2:
                continue
            label = item["label"]
            edit = item.get("textEdit") or {}
            if not edit:
                extent = (-1, -1, -1, -1)
            else:
                extent = coordinates(edit.get("replace", edit.get("range")))
            if extent is None:
                continue
            replacement = edit.get("newText", item.get("insertText", label))
            if not isinstance(replacement, str) or len(replacement) > 4096:
                continue
            self.emit("completion", identifier, *extent, field(label), field(replacement),
                      field(item.get("detail") or ""))

    # EN: Emit file locations for identifier from result, which may contain LocationLinks.
    # RU: Передаёт позиции файлов из result для identifier, включая ссылки LocationLink.
    def locations(self, identifier, result):
        items = [result] if isinstance(result, dict) else result
        for item in items[:512]:
            uri = item.get("targetUri", item.get("uri", ""))
            extent = coordinates(item.get("targetSelectionRange", item.get("range")))
            if uri.startswith("file:") and extent:
                self.emit("location", identifier, *extent, field(uri))

    # EN: Emit hover text from LSP markup in result for identifier.
    # RU: Передаёт текст подсказки из разметки LSP в result для identifier.
    def hover(self, identifier, result):
        content = result.get("contents", "")
        if not isinstance(content, list):
            content = [content]
        parts = [item.get("value", "") if isinstance(item, dict) else item for item in content]
        self.emit("hover", identifier, field("\n\n".join(parts)))

    # EN: Send positional request kind for uri and relay its result with editor identifier.
    # RU: Отправляет позиционный запрос kind для uri и передаёт результат редактору с identifier.
    def query(self, kind, identifier, uri, line, column, limit):
        params = {
            "textDocument": {"uri": uri},
            "position": {"line": line, "character": column},
        }
        if kind == "references":
            params["context"] = {"includeDeclaration": True}
        if kind == "completion":
            params["context"] = {"triggerKind": 1}

        # EN: Relay result and error for this editor request, even if upstream returned no rows.
        # RU: Передаёт result и error этого запроса, включая пустой ответ сервера.
        def reply(result, error):
            if result:
                if kind == "completion":
                    self.completions(identifier, result, limit)
                elif kind == "hover":
                    self.hover(identifier, result)
                else:
                    self.locations(identifier, result)
            self.emit("done", identifier, field(error.get("message", "")) if error else "")

        self.request(METHODS[kind], params, reply)

    # EN: Decode one bounded editor packet from fields and deliver it in FIFO order.
    # RU: Декодирует ограниченный пакет редактора fields и передаёт его по порядку.
    def command(self, fields):
        action = fields[0]
        if action == b"sync":
            self.sync(decode(fields[1]), int(fields[2]), decode(fields[3]))
        elif action == b"close":
            uri = decode(fields[1])
            self.versions.pop(uri, None)
            self.send(method="textDocument/didClose", params={"textDocument": {"uri": uri}})
        elif action == b"save":
            uri = decode(fields[1])
            self.send(method="textDocument/didSave", params={"textDocument": {"uri": uri}})
            if uri.endswith("/Package.swift"):
                self.send(method="workspace/didChangeWatchedFiles", params={
                    "changes": [{"uri": uri, "type": 2}],
                })
            self.diagnose(uri)
        elif action == b"query":
            kind, identifier = fields[1].decode(), int(fields[2])
            self.query(kind, identifier, decode(fields[3]), *map(int, fields[4:7]))
        else:
            raise ValueError("Unknown Swift editor message")

    # EN: Start the LSP reader, initialize the server and consume editor stdin.
    # RU: Запускает чтение LSP, инициализирует сервер и читает stdin редактора.
    def run(self):
        threading.Thread(target=self.receive, daemon=True).start()
        with self.lock:
            self.request("initialize", {
                "processId": None,
                "clientInfo": {"name": "Geany Insight"},
                "rootUri": self.folder,
                "workspaceFolders": [{"uri": self.folder, "name": "Swift"}],
                "capabilities": {
                    "general": {"positionEncodings": ["utf-16"]},
                    "workspace": {
                        "workspaceFolders": True,
                        "configuration": True,
                        "diagnostics": {"refreshSupport": True},
                    },
                    "textDocument": {
                        "diagnostic": {"dynamicRegistration": True},
                        "publishDiagnostics": {"versionSupport": True},
                        "completion": {"completionItem": {"snippetSupport": False}},
                        "hover": {"contentFormat": ["plaintext", "markdown"]},
                        "definition": {"linkSupport": True},
                    },
                },
            }, self.initialized)
        if not self.ready.wait(45):
            raise ValueError("SourceKit-LSP initialization timed out")
        if self.shutdown.is_set():
            return
        while line := sys.stdin.buffer.readline(MAX_COMMAND + 1):
            if not line.endswith(b"\n") or len(line) > MAX_COMMAND:
                raise ValueError("Swift editor message exceeds the size limit")
            if self.shutdown.is_set():
                break
            with self.lock:
                self.command(line[:-1].split(b"\t"))

    # EN: Shut down SourceKit-LSP when the editor closes its pipe and reap the process.
    # RU: Завершает SourceKit-LSP после закрытия канала редактором и дожидается процесса.
    def close(self):
        self.stopping = True
        if self.process.poll() is None:
            try:
                with self.lock:
                    self.request("shutdown", None, lambda _result, _error: self.shutdown.set())
                if self.shutdown.wait(0.75):
                    with self.lock:
                        self.send(method="exit")
                self.process.wait(timeout=0.25)
            except (OSError, subprocess.TimeoutExpired):
                self.process.kill()
                self.process.wait()


# EN: Run the bridge for the server and folder from argv and report failures to the editor.
# RU: Запускает мост для сервера и каталога из argv и сообщает ошибки редактору.
def main(argv):
    bridge = None
    try:
        bridge = Bridge(argv[1], argv[2])
        bridge.run()
    except (OSError, ValueError, KeyError, IndexError, UnicodeError, binascii.Error) as error:
        try:
            emit = bridge.emit if bridge else write_editor
            emit("failure", field(str(error)))
        except OSError:
            pass
    finally:
        if bridge:
            bridge.close()


if __name__ == "__main__":
    main(sys.argv)
