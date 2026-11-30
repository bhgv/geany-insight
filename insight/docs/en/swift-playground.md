# Swift language and Playground

Open a Swift file to see its declaration outline and project tags. Types, nested members, extension members, enumeration cases and function signatures are available without a Swift toolchain.

![Swift editing, semantic analysis and execution paths](../media/swift-playground.svg)

## SwiftPM and SourceKit-LSP

Keep **sourcekit-lsp** from your Swift toolchain and **Python 3.8+** on the editor's PATH. Open a saved Swift file and choose **Tools → Swift Language → Start Swift Language Server**. Geany discovers the nearest enclosing **Package.swift** automatically. A standalone file uses its own directory as the workspace.

The first **Ctrl+Space** or **F12** in a named Swift buffer can also start the server. Once connected, typing a member after a dot requests completion. Ctrl+Space explicitly requests it anywhere in code. Accepting a suggestion applies the server's replacement range in one Undo action. F12 opens the definition. **Swift Symbol Information** shows the declaration at the caret and **Find Swift References** lists indexed source locations.

Open Swift buffers are synchronized as you type. Current diagnostics appear in the editor and under **Show Swift Diagnostics**. Double-click a diagnostic or reference to open its source. **Stop** in the Swift Language panel disconnects the active workspace. SwiftPM prepares build settings and its reference index in the background, so the first reference search may need a moment.

![SourceKit-LSP reporting a type error from an unsaved SwiftPM buffer](../media/swift-language.jpg)

## Run a buffer

Make **swift** and **swiftc** available on the editor's PATH. **Tools → Swift Playground → New Swift Playground** opens an unsaved example and the output tab. Click **Run** to execute it. With an existing Swift file open, choose **Run Swift Buffer in Playground** from the same menu. [Swift installation](https://www.swift.org/install/)

Playground executes a snapshot of the whole buffer, including unsaved edits. For a saved file, the script starts in the directory of its resolved path. An unnamed buffer inherits the editor's working directory. The output tab shows standard output, standard error and the exit status. **Stop** ends the run. Each run replaces previous output. The 256 KiB output limit also ends the process when exceeded.

**Inline values** uses the Swift compiler's Playground Transform. It shows the latest recorded value beside each line while the script runs, including named bindings and standalone expressions. Editing the source invalidates the run's annotations. **Clear values** removes them from the current buffer. Turn off **Inline values** to use ordinary Swift script execution.

![Playground values beside the source and ordinary output from the same buffer](../media/swift-playground.jpg)

Use **Build → Compile** to compile a saved file with **swiftc**. **Build → Build** uses **swift build** for a Swift package. Compiler errors with file and line information can be opened from the Compiler tab.

## Scope

Geany connects one active Swift workspace at a time. Its tag index remains available when SourceKit-LSP is inactive. Playground runs a standalone Swift script. To work with an Xcode playground bundle, open **Contents.swift** as a script. The editor, language service and compiler instrumentation have been checked together on Linux with Swift 6.2.4.
