# Bash and ash in Geany Insight

**Bash** and **Ash** are editor filetypes with shell syntax highlighting, comment commands and a function outline. The editor recognizes `.bash` and `.ash` extensions, plus Bash and ash shebangs such as `#!/usr/bin/env bash` and `#!/bin/busybox ash`. Choose the filetype manually when a script has a generic `sh` shebang.

Use the **Build** menu to check or run a saved script. **Tools → Bash** and **Tools → ash** can check, run or step through the current editor buffer, including unsaved changes. The selected menu determines the interpreter. Set options such as `set -e` in the script when launching from these menus. Keep `bash` in PATH for Bash, and `ash` or BusyBox with its `ash` applet in PATH for ash.

![Shell editor and debugger workflow](../media/shell-scripting.svg)

## Step through a script

Choose **Step Through Current Script…** in the language's Tools menu. The debugger uses the selected interpreter's syntax parser. It stops before a complete top-level statement. Loops, function definitions, conditionals, pipelines and heredocs run as units. Several statements on one line also run together. Variables, functions, working directory and shell options carry over between steps in the same session.

| Action | Result |
| --- | --- |
| **Step** | Execute the current unit and wait before the next one. |
| **Continue** | Execute the remaining units without pauses. |
| **Go to Source** | Open the current step in the unchanged editor buffer. |
| **Send** / **Send EOF** | Send an input line or close the script's standard input. |
| **Stop** | Stop the active interpreter. |

Stepping requires a POSIX host and Python 3.8 or later. It accepts snapshots up to 2048 physical lines. The debugger introduces a startup script and a step function, so use a normal run for scripts that depend on the exact value of `$0` or on observing every shell command through a trap. The step function uses names with the `__geany_shell_` prefix.
