# Lua and Python Playground

**Tools → Lua → New Lua Playground** and **Tools → Python → New Python Playground** open an unsaved example and the shared **Script Playground** tab. Use **Run Lua Buffer in Playground** or **Run Python Buffer in Playground** for a script you already have open.

![The editor takes a snapshot and runs it in a Lua or Python process, returning output and inline values](../media/script-playground.svg)

| Control | What it does |
| --- | --- |
| **Run** | Executes the current buffer with its unsaved edits. |
| **Run to Cursor** | Executes from the first line through the caret line inclusive. Put the caret at the end of a complete statement or block. |
| **Run Selection** | Executes one continuous selection as a fresh script, with original line numbers for values and errors. |
| **Stop** | Ends the active interpreter and keeps the collected output. |
| **Inline values** | Turns source annotations on or off for the next run. |
| **Expressions** | In Python, shows results of standalone expressions, skipping `None`. |
| **Clear values** | Clears the annotations for the active buffer. |
| **Go to Error** | Opens the error line in the unchanged source buffer after a syntax error or uncaught exception. |

Each run starts a fresh interpreter. For a saved script, the working directory is the directory of its resolved source path, so local modules can be loaded from disk. An unnamed buffer inherits Geany's working directory. The panel combines standard output and standard error and shows the exit status. Saving the editor buffer is a separate action.

Select a self-contained statement or block for **Run Selection**. Include any imports and definitions the selection needs. For an indented Python block, its common leading indentation is removed and the content of multiline strings is preserved.

## Cells

Start a cell with `# %%` in Python or `-- %%` in Lua in the first column. Add a title after a space if you want it shown in the panel. Code before the first marker forms its own cell. Marker-like text inside multiline strings and block comments stays in the current cell.

Place the caret in a cell and choose **Cell → Run Cell** or **Cell → Run Cell and Advance** in the Playground panel. The second command moves to the next marker after a successful run if the caret and buffer stayed in place. Each cell starts a fresh interpreter. Include the definitions and imports the cell needs, or use **Run** to execute the file in order with shared state.

**Cell → Go to Cell…** opens the list for the active buffer with titles and line numbers. Type to search by title, or pick a row and press Enter. The list includes code before the first marker and shows the first 4096 entries in larger files.

**Cell → Run Through Cell** starts a fresh process and executes the buffer from the beginning through the end of the current cell. This lets the cell use definitions and imports from earlier blocks. Each invocation reruns that code, including its side effects and input prompts.

Re-running a cell replaces its inline values and keeps the values of other cells in the unchanged buffer. **Clear values** clears the whole buffer's results. The **New Lua Playground** and **New Python Playground** examples include two cells to try.

## Interactive input

Use **Script input** when the script reads from standard input, for example with Lua's `io.read()` or Python's `input()`. Type a line and press **Enter** or **Send**. **Send EOF** closes standard input so reads can finish. The input is line-oriented. Use a terminal for programs that require a terminal interface.

## Lua

The editor installs the Lua 5.4 Playground interpreter. Use `watch(value)` to show a value beside that line. `watch(...)` returns the original arguments, including `nil` and multiple values.

```lua
local values = {1, 4, 9, 16}
watch(values)
print(table.concat(values, ", "))
```

![Lua Run to Cursor with a watched table and ordinary output in the original Playground test](../media/lua-playground.jpg)

## Python

Use Python 3.8 or later. Geany uses `python3` or `python` from its PATH. Set `GEANY_INSIGHT_PYTHON` to a Python executable to choose the same interpreter for Playground and the debugger, for example the executable from your virtual environment.

```python
squares = [number ** 2 for number in range(1, 5)]
squares
watch(sum(squares))
print(squares)
```

**Expressions** is enabled by default. Python evaluates each standalone expression once. To display only explicit `watch(...)` calls, turn off **Expressions** and leave **Inline values** enabled. `watch(value)` returns the original value.

![Python Run to Cursor with expression results and a watch in the original Playground test](../media/python-playground.jpg)

## Output and values

The Playground keeps the latest value on each line. Editing the source clears annotations, discards late values and disables the error jump for that run. **Go to Error** uses the closest stack frame in the executed buffer when one is available. Each run accepts a source snapshot up to 4 MiB, collects up to 96 KiB of inline values, and stops if console output exceeds 256 KiB. [Lua debugger](lua-debugger.md) · [Python debugger](python-debugger.md)
