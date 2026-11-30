// SPDX-License-Identifier: GPL-2.0-or-later
// EN: Records values sent by Swift's Playground Transform to a bounded private file.
// RU: Записывает значения от Playground Transform Swift в ограниченный закрытый файл.

import Foundation

private final class GeanyPlaygroundLog: @unchecked Sendable {
    static let shared = GeanyPlaygroundLog()

    private let lock = NSLock()
    private let file: FileHandle?
    private var remainingBytes = 96 * 1024
    private var remainingRecords = 2048

    // EN: Open the editor's precreated event file, or disable logging if it is unavailable.
    // RU: Открывает созданный редактором файл событий или отключает запись, если он недоступен.
    private init() {
        let path = ProcessInfo.processInfo.environment["GEANY_SWIFT_PLAYGROUND_VALUES"]
        file = path.flatMap { FileHandle(forWritingAtPath: $0) }
    }

    // EN: Write value and name for the 1-based line, within the record and byte budgets.
    // RU: Пишет value и name для строки line от 1 в пределах числа записей и объёма.
    func record<Value>(_ value: Value, name: String, line: Int) {
        guard let file else { return }

        lock.lock()
        let hasRoom = remainingRecords > 0 && remainingBytes > 0
        lock.unlock()
        guard hasRoom else { return }

        let valueText = String(String(describing: value).unicodeScalars.prefix(512))
        let nameText = String(name.unicodeScalars.prefix(128))
        let data = Data(
            "\(line)\t\(Data(nameText.utf8).base64EncodedString())\t\(Data(valueText.utf8).base64EncodedString())\n".utf8
        )

        lock.lock()
        defer { lock.unlock() }
        guard remainingRecords > 0, remainingBytes >= data.count else { return }
        do {
            try file.write(contentsOf: data)
            remainingBytes -= data.count
            remainingRecords -= 1
        } catch {
            remainingBytes = 0
        }
    }
}

// EN: Record value and name on startLine. id, endLine, startColumn, endColumn,
// module and file are metadata supplied by the compiler's callback ABI.
// RU: Записывает value и name на startLine. id, endLine, startColumn, endColumn,
// module и file — метаданные из ABI обработчика компилятора.
public func __builtin_log_with_id<Value>(_ value: Value, _ name: String, _ id: Int,
                                  _ startLine: Int, _ endLine: Int,
                                  _ startColumn: Int, _ endColumn: Int,
                                  _ module: Int, _ file: Int) {
    GeanyPlaygroundLog.shared.record(value, name: name, line: startLine)
}

// EN: Keep ordinary print output. startLine, endLine, startColumn, endColumn,
// module and file describe the call site and are unused.
// RU: Сохраняет обычный вывод print. startLine, endLine, startColumn, endColumn,
// module и file описывают место вызова и не используются.
public func __builtin_postPrint(_ startLine: Int, _ endLine: Int,
                         _ startColumn: Int, _ endColumn: Int,
                         _ module: Int, _ file: Int) {}

// EN: Complete the compiler callback for data, a Void value already written to the event file.
// RU: Завершает вызов компилятора для data, пустого значения уже записанного события.
public func __builtin_send_data(_ data: Void) {}
