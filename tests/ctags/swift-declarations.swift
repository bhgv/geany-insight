// EN: Verifies Swift declarations, nested scopes, and token boundaries.
// RU: Проверяет объявления Swift, вложенные области и границы лексем.

protocol Renderable {
    associatedtype Output
    func render(_ input: String) -> Output
}

struct Board<Value: Equatable> {
    let value: Value

    init(value: Value) {
        self.value = value
    }

    enum State { case waiting, ready(Int) }

    struct Entry {
        func `repeat`(_ count: Int = 1) -> String {
            let local = "day"
            return String(repeating: local, count: count)
        }
    }
}

extension Board.Entry {
    func display() -> String { "Entry" }
}

class Factory {
    class func create() -> Factory { Factory() }
}

actor Worker {
    func update(_ values: [Int]) async { }
}

/* comment /* nested comment */ struct Hidden {} */
let raw = ##"quoted \" func hidden() { }"##
let interpolated = "value \(String(describing: "func ignored()"))"
let multiline = """
    extension Hidden { func ignored() {} }
    """
let pattern = #/ func\s+ignored /#

if let hidden = Optional(2) {
    print(hidden)
}

repeat { print("once") } while false

typealias Count = Int
func café(_ value: Count) -> Count { value }
