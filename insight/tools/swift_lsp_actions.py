# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Translates Swift rename and call hierarchy replies into bounded editor records.
# RU: Преобразует ответы о переименовании и иерархии вызовов Swift в ограниченные записи редактора.

import json

from swift_lsp_protocol import coordinates, decode, field


RENAME_LIMIT = 4096
RENAME_BYTES = 2 * 1024 * 1024
CALL_LIMIT = 128
ITEM_LIMIT = 8192


# EN: Require a UTF-8 string value of at most limit bytes, with no embedded NUL.
# RU: Требует строку value в UTF-8 размером до limit байт и без нулевых байтов.
def checked_text(value, limit):
    if not isinstance(value, str) or "\0" in value or len(value.encode()) > limit:
        raise ValueError("SourceKit-LSP returned invalid or oversized text")
    return value


# EN: Return a validated start/end tuple for extent; reversed or missing ranges raise.
# RU: Возвращает проверенные начало и конец extent. Обратный или отсутствующий диапазон вызывает ошибку.
def checked_range(extent):
    span = coordinates(extent)
    if not span or span[:2] > span[2:]:
        raise ValueError("SourceKit-LSP returned an invalid range")
    return span


# EN: Emit the prepared rename range and optional placeholder from result for identifier.
# RU: Передаёт подготовленный диапазон и необязательное имя из result для identifier.
def prepare_rename(bridge, identifier, result):
    if not isinstance(result, dict) or result.get("defaultBehavior"):
        raise ValueError("SourceKit-LSP found no renameable Swift symbol")
    span = checked_range(result.get("range", result))
    placeholder = checked_text(result.get("placeholder", ""), 4096)
    bridge.emit("rename-prepared", identifier, *span, field(placeholder))


# EN: Return document edit groups from result, preferring versioned edits.
# Reject resource operations and ambiguous repeated or invalid document targets.
# RU: Возвращает группы правок из result с приоритетом версионных правок.
# Отклоняет файловые операции, повторяющиеся и неверные цели.
def rename_documents(result):
    if not isinstance(result, dict):
        raise ValueError("SourceKit-LSP returned no rename edits")
    if "documentChanges" in result:
        seen = set()
        for change in result["documentChanges"]:
            document = change.get("textDocument") if isinstance(change, dict) else None
            if not isinstance(document, dict) or "kind" in change:
                raise ValueError("Swift rename supports text edits only")
            uri = checked_text(document.get("uri"), 4096)
            version = document.get("version")
            if version is not None and (type(version) is not int or not 1 <= version < 2**31):
                raise ValueError("SourceKit-LSP returned an invalid document version")
            if uri in seen:
                raise ValueError("SourceKit-LSP returned repeated document changes")
            seen.add(uri)
            yield uri, version or 0, change.get("edits")
    else:
        changes = result.get("changes", {})
        if not isinstance(changes, dict):
            raise ValueError("SourceKit-LSP returned invalid rename edits")
        for uri, edits in changes.items():
            yield checked_text(uri, 4096), 0, edits


# EN: Validate the whole result before emitting any workspace edit for identifier.
# RU: Проверяет весь result перед выдачей правок проекта для identifier.
def rename_edits(bridge, identifier, result):
    rows = []
    total = 0
    for uri, version, edits in rename_documents(result):
        if not isinstance(edits, list) or len(rows) + len(edits) > RENAME_LIMIT:
            raise ValueError("Swift rename exceeds the preview limit")
        encoded_uri = field(uri)
        for edit in edits:
            span = checked_range(edit.get("range"))
            replacement = field(checked_text(edit.get("newText"), 16384), 16384)
            total += len(encoded_uri) + len(replacement)
            if total > RENAME_BYTES:
                raise ValueError("Swift rename exceeds the preview limit")
            rows.append((encoded_uri, version, *span, replacement))
    for row in rows:
        bridge.emit("rename-edit", identifier, *row)


# EN: Relay result items for identifier and direction, merging sites from repeated
# relationships. Preserve opaque LSP items for expansion and report omitted nodes.
# RU: Передаёт элементы result для identifier и direction, объединяя места вызова
# повторных связей. Сохраняет элементы LSP для раскрытия и сообщает о пропусках.
def call_items(bridge, identifier, direction, result):
    if result is None:
        return False
    if not isinstance(result, list):
        raise ValueError("SourceKit-LSP returned invalid call hierarchy items")
    rows = {}
    truncated = False
    for entry in result:
        item = entry.get(direction) if direction else entry
        token = checked_text(json.dumps(item, separators=(",", ":"), sort_keys=True), ITEM_LIMIT)
        if token not in rows:
            if len(rows) >= CALL_LIMIT:
                truncated = True
                continue
            uri = checked_text(item.get("uri"), 4096)
            name = checked_text(item.get("name"), 4096)
            line, column, _, _ = checked_range(item.get("selectionRange"))
            rows[token] = (field(name), field(uri), line, column, set())
        locations = entry.get("fromRanges") if direction else []
        if not isinstance(locations, list):
            raise ValueError("SourceKit-LSP returned invalid call sites")
        rows[token][-1].update(checked_range(location) for location in locations)
    for token, (name, uri, line, column, sites) in rows.items():
        bridge.emit("calls-node", identifier, field(token, ITEM_LIMIT), name, uri, line, column, len(sites))
    return truncated


# EN: Route editor fields through bridge and relay the reply or error for that action.
# RU: Передаёт поля редактора fields через bridge и возвращает ответ либо ошибку команды.
def dispatch_refactor(bridge, fields):
    direction = None
    kind, identifier = fields[1].decode("ascii"), int(fields[2])
    if fields[0] == b"calls-expand":
        method, direction = {
            "incoming": ("callHierarchy/incomingCalls", "from"),
            "outgoing": ("callHierarchy/outgoingCalls", "to"),
        }[kind]
        params = {"item": json.loads(decode(fields[3]))}
        kind = "calls"
    else:
        method = {
            "prepare": "textDocument/prepareRename",
            "rename": "textDocument/rename",
            "calls": "textDocument/prepareCallHierarchy",
        }[kind]
        params = {
            "textDocument": {"uri": decode(fields[3])},
            "position": {"line": int(fields[4]), "character": int(fields[5])},
        }
        if kind == "rename":
            params["newName"] = decode(fields[6])

    # EN: Relay result records or error, then complete the request even if the server found no edits.
    # RU: Передаёт записи result либо error и завершает запрос даже при отсутствии правок.
    def reply(result, error):
        message = ""
        truncated = False
        if error:
            message = str(error.get("message") or "SourceKit-LSP request failed")
        else:
            try:
                if kind == "prepare":
                    prepare_rename(bridge, identifier, result)
                elif kind == "rename":
                    rename_edits(bridge, identifier, result)
                else:
                    truncated = call_items(bridge, identifier, direction, result)
            except (ValueError, TypeError, AttributeError, KeyError, RecursionError) as problem:
                message = str(problem)
        if kind == "calls":
            bridge.emit("calls-done", identifier, field(message), int(truncated))
        else:
            bridge.emit("rename-done", identifier, field(message))

    bridge.request(method, params, reply)
