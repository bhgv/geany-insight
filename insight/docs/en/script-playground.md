# Lua and Python Playground

**Tools → Lua → New Lua Playground** and **Tools → Python → New Python Playground** open an unsaved example and the shared **Script Playground** tab. Use **Run Lua Buffer in Playground** or **Run Python Buffer in Playground** for a script you already have open.

![The editor takes a snapshot and runs it in a Lua or Python process, returning output and inline values](../media/script-playground.svg)

| Control | What it does |
| --- | --- |
| **Run** | Executes the current buffer with its unsaved edits. |
| **Run to Cursor** | Executes from the first line through the caret line inclusive. Put the caret at the end of a complete statement or block. |
| **Stop** | Ends the active interpreter and keeps the collected output. |
| **Inline values** | Turns source annotations on or off for the next run. |
| **Expressions** | In Python, shows results of standalone expressions, skipping `None`. |
| **Clear values** | Clears the annotations for the active buffer. |

Each run starts a fresh interpreter. For a saved script, the working directory is the directory of its resolved source path, so local modules can be loaded from disk. An unnamed buffer inherits Geany's working directory. The panel combines standard output and standard error and shows the exit status. Saving the editor buffer is a separate action.

## Lua

The editor installs the Lua 5.4 Playground interpreter. Use `watch(value)` to show a value beside that line. `watch(...)` returns the original arguments, including `nil` and multiple values.

```lua
local values = {1, 4, 9, 16}
watch(values)
print(table.concat(values, ", "))
```

![Lua Run to Cursor with a watched table and ordinary output in the test project](../media/lua-playground.jpg)

## Python

Use Python 3.8 or later. Geany uses `python3` or `python` from its PATH. Set `GEANY_INSIGHT_PYTHON` to a Python executable to choose the same interpreter for Playground and the debugger, for example the executable from your virtual environment.

```python
squares = [number ** 2 for number in range(1, 5)]
squares
watch(sum(squares))
print(squares)
```

**Expressions** is enabled by default. Python evaluates each standalone expression once. To display only explicit `watch(...)` calls, turn off **Expressions** and leave **Inline values** enabled. `watch(value)` returns the original value.

![Python Run to Cursor with automatic expression values, an explicit watch and ordinary output in the test project](../media/python-playground.jpg)

## Output and values

The Playground keeps the latest value on each line. Editing the source clears annotations and discards late values from that run. Each run accepts up to 4 MiB of source, collects up to 96 KiB of inline values, and stops if console output exceeds 256 KiB. Use the debugger or a terminal for scripts that need interactive input. [Lua debugger](lua-debugger.md) · [Python debugger](python-debugger.md)
