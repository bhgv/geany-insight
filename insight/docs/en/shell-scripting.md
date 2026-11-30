# Bash and ash in Geany Insight

**Bash** and **Ash** are editor filetypes with shell syntax highlighting, comment commands and a function outline. The editor recognizes `.bash` and `.ash` extensions, plus Bash and ash shebangs such as `#!/usr/bin/env bash` and `#!/bin/busybox ash`. Choose the filetype manually when a script has a generic `sh` shebang.

Use the **Build** menu to check or run a saved script. **Tools → Bash** and **Tools → ash** can check, run or step through the current editor buffer, including unsaved changes. The selected menu determines the interpreter. Set options such as `set -e` in the script when launching from these menus. Keep `bash` in PATH for Bash, and `ash` or BusyBox with its `ash` applet in PATH for ash.

![Shell editor and debugger workflow](../media/shell-scripting.svg)

## Run and check a buffer

Open **Shell Run Settings…** in the language's Tools menu to set the positional arguments and working directory for **Run Current Buffer** and **Step Through Current Script…**. Select **Remember for this file** to store these settings in the local editor profile. For a new buffer the profile is written on its first save. Clear the checkbox and apply to remove the stored settings for that file.

For example, enter `'two words' --verbose ''` to pass three arguments, including an empty third argument. An empty working directory uses the script's folder, or the editor's current working directory for a new buffer. A relative working directory is resolved from that same location.

**Restart** runs the current text of the original buffer with its current settings. It also works after an unsaved edit and during an active debug session. In the syntax checker window it checks the current text again.

**Check Current Buffer Syntax** and the debugger's initial syntax check mark the first error in the editor when the interpreter reports a line number. Choose **Go to Source** in the shell window to jump to it. The marker clears when the buffer changes or the shell window closes.

## Step through a script

Choose **Step Through Current Script…** in the language's Tools menu. The debugger uses the selected interpreter's syntax parser. It highlights the next statement in the original editor buffer while paused. Loops, function definitions, conditionals, pipelines and heredocs run as units. Several statements on one line also run together. Variables, functions, working directory and shell options carry over between steps in the same session.

| Action | Result |
| --- | --- |
| **Step** | Execute the current unit and wait before the next one. |
| **Continue** | Run to the next breakpoint or the end of the script. |
| **Run to Cursor** | Run to the later statement under the source caret, pausing early if a breakpoint is hit. |
| **Go to Source** | Open the current step in the unchanged editor buffer. |
| **Inspect Variable** | Read a named variable from the paused interpreter. |
| **Send** / **Send EOF** | Send an input line or close the script's standard input. |
| **Stop** | Stop the active interpreter. |

Use **Toggle Breakpoint at Cursor** or **Shift-click** the marker margin to add or remove a red breakpoint. **Go to Next Shell Breakpoint** moves through the markers and wraps at the end of the buffer. **Clear Shell Breakpoints** also removes the file's stored breakpoints.

For saved scripts within the debugger's size limits, breakpoints are restored when you reopen the file. If you edit the buffer, save it to store the new marker positions. After an external edit, the debugger restores an affected marker only when its original line text was unique and still has exactly one match.

You can change breakpoints during a debug session while the source is unchanged. A marker or caret inside a multi-line statement selects the start of that statement. Blank lines and standalone comments between statements have no stop of their own.

At a pause, type a variable name without a leading `$` and press **Inspect Variable** or **Enter**. You can read variables that were never exported. The debugger distinguishes unset variables from empty values and shows up to 4096 bytes of a value, including line breaks. Bash arrays are read as scalar expansions.

Stepping requires a POSIX host and Python 3.8 or later. It accepts snapshots up to 2048 physical lines. The debugger introduces a startup script and a step function, so use a normal run for scripts that depend on the exact value of `$0` or on observing every shell command through a trap. The step function uses names with the `__geany_shell_` prefix.
