# Swift and Playground

Open a `.swift` file to see Swift keywords and declarations in the editor. The file outline and project index include types, nested members, enum cases, function signatures and members declared in extensions. These features work without the Swift toolchain. After upgrading, the project index refreshes cached Swift entries on its next scan.

![Swift editing and execution paths](../media/swift-playground.svg)

## Run a buffer

Install [Swift](https://www.swift.org/install/) and make `swift` available on the editor’s `PATH`. **Tools → Swift Playground → New Swift Playground** opens an unsaved example and the output tab. Click **Run** to execute it. With an existing Swift file open, choose **Run Swift Buffer in Playground** from the same menu.

The runner takes a snapshot of the entire buffer, including unsaved edits. For a file on disk, Swift starts in the directory of its resolved path. An unnamed buffer inherits the editor’s working directory. The output tab shows standard output, standard error and the exit status. **Stop** ends the Swift process. Each run replaces the previous output. The 256 KiB output limit also ends the process when exceeded.

![Swift Playground after running an unsaved buffer in the Linux editor](../media/swift-playground.jpg)

Use **Build → Compile** to compile a saved file with `swiftc`. **Build → Build** uses `swift build` for a Swift package. Compiler errors with file and line information can be opened from the Compiler tab.

## Scope of the first release

Swift declarations come from a lexical parser. Navigation and completion use the editor’s tag index. Playground runs a single Swift script and displays textual output. For an Xcode playground bundle, open its `Contents.swift` as a script.

The path toward C/C++ feature coverage starts with SourceKit-LSP and SwiftPM project settings. That enables compiler-backed completion, diagnostics, definition and reference lookups, followed by rename and call hierarchy. Inline expression results and live views are separate Playground milestones.
