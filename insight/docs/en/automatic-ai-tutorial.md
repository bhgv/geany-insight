# Automatic debugging and optimization with AI

![From build and GDB to a verified revision](../media/automatic-ai-workflow.svg)

Choose the mode next to **Send** in the **AI Assistant** console. **Semi-automatic** opens the answer and proposed edits for review. **Automatic** runs a workflow in the project's private Git branches. Builds, GDB, tests and timings run on your machine. The selected model receives their output and the relevant project sources.

## Repair a crash with GDB

1. Open a project and save its sources. For a first run, try a separate project with this `demo.c` file.

   ```c
   #include <stddef.h>

   static int first(const int *values)
   {
       return values[0];
   }

   int main(void)
   {
       const int values[] = {42};
       return first(NULL) == 42 ? 0 : 1;
   }
   ```

2. Open **AI Assistant**, select **Automatic** and send “Find the crash, repair the call to `first`, and verify the result.” Enter the following in the run dialog. An empty working directory means the project root.

   | Field | Value |
   | --- | --- |
   | Build command | `cc -g -O0 demo.c -o demo` |
   | Program to debug | `demo` |
   | Program arguments | Leave blank |
   | Test command | `./demo` |

3. Geany builds the saved commit, runs the program under local GDB and sends the model stack frames, arguments and available locals. The model can set a breakpoint in a source it has read, step, and select a thread or frame based on earlier evidence. Observations form a sequence on the same saved revision. Geany then saves the proposed change on a separate branch and runs the checks again.
4. Select a row in **Automatic AI report** to see its output. **Review AI changes** opens the diff against the initial commit. Transfer selected files or blocks via **Merge experiment…**. Reopen the report later from **Project experiments**.

## Compare the speed of two implementations

Try a separate project with this `bench.c`. It prints a checksum for Euclid's algorithm using subtraction.

```c
#include <stdio.h>

static unsigned gcd(unsigned a, unsigned b)
{
    while (a != b)
    {
        if (a > b)
            a -= b;
        else
            b -= a;
    }
    return a;
}

int main(void)
{
    unsigned long total = 0;
    for (unsigned i = 100000; i < 150000; i++)
        total += gcd(i, 32);
    printf("%lu\n", total);
    return 0;
}
```

Send “Optimize the GCD calculation and preserve the program's result.” Set **Build command** to `cc -O2 bench.c -o bench`, **Test command** to `test "$(./bench)" = 175008`, and **Benchmark command** to `./bench`. Leave the GDB executable blank for this performance task.

After checks pass, Geany warms up each revision once and records five measured runs. It alternates the order when comparing with the selected revision. The report shows the samples, their range and the paired medians. The selection advances when a verified candidate improves on the best result by at least 3%. Increase the workload for very short runs. Timing includes command startup and output collection. A candidate that fails tests is excluded from the timing comparison.

**Cancel request** stops the current step. Completed trials and their measurements remain in the report. The run dialog remembers its settings for the project.

## Prove a repair with a regression test

Enable **Generate and prove a regression test before editing** in the `demo.c` example. The model first proposes a separate Python file with a `check()` function. Geany verifies that it raises `AssertionError` on the original revision, then runs the identical test on each candidate. The selected candidate's diff includes the repair and the test. If the test fails to reproduce the bug, the report explains why the run stopped before editing.

![From reproduction to a verified patch](../media/automatic-ai-evidence.svg)

## Inspect hotspots

In the `bench.c` example, add `-g` to the build command and enable **Profile CPU and peak allocations**. Geany collects CPU samples with `perf` and peak allocation sites with Valgrind Massif. When `perf` yields no samples, Callgrind can show executed instruction counts instead. It profiles the benchmark command or the test command when no benchmark is configured. Double-click a row with a location to open the saved source. Debug symbols provide source lines. The **CPU and memory** tab reports missing profilers and sampling failures.

## Pause and continue a run

The **Automatic run journal** shows the stage, selected revision and reasons for proposed edits. **Pause automatic run** waits for the current stage to finish. For C and C++, **Open manual GDB** starts a separate session on that commit with the same arguments. **Resume automatic run** returns control to the assistant. In a saved report, **Continue from selected commit** starts a new run with the saved request. When GDB reaches its execution limit, Geany requests an interrupt and tries to collect the thread stacks.

## Debug other languages

Select the debugger explicitly. For scripts and Java, enter the project-relative entry source in **Program to debug**.

| Debugger | Example entry | Available observations |
| --- | --- | --- |
| Python | `main.py` | Project source lines, steps, frames and locals |
| Lua | `main.lua` | Source steps and locals. Requires a Lua runtime |
| Java | `src/Main.java` | JDI stack, entry-source breakpoints and steps. Requires JDK 17+ |
| Bash | `main.bash` | Entry-script statements and variable values |
| ash | `main.sh` | Statement stepping with ash or BusyBox |
| Swift | `App.swift` or `.build/debug/App` | LLDB DAP frames, steps and locals |
| JavaScript | `app.js`, `app.mjs` or `app.cjs` | Node Inspector breakpoints, steps and variables |
| TypeScript | `app.ts` or `dist/app.js` | Node Inspector breakpoints in original TypeScript |

The assistant replays ordered observations on one saved revision. Give programs with variable inputs repeatable arguments and tests.

## Swift and Node in automatic and semi-automatic mode

For a standalone Swift file, select **Swift (LLDB)** and enter `App.swift`. Geany compiles it with `swiftc -g`. For a Swift package, enter a command such as `swift build -c debug` and an executable such as `.build/debug/App`. Use `lldb-dap` from the same Swift toolchain. The `GEANY_INSIGHT_SWIFTC` and `GEANY_INSIGHT_LLDB_DAP` variables can point to the tools explicitly.

Use Node.js 22 or later for JavaScript and TypeScript debugging. Node.js 22.6+ can run TypeScript directly when the language features only need types removed. For TSX, `tsconfig.json` settings or TypeScript syntax requiring compilation, use your build with local source maps and select the emitted `dist/app.js`. Set breakpoints in the original `src/app.ts`. Set `GEANY_INSIGHT_NODE` to choose a different Node executable.

- In **Automatic** mode, choose the debugger and entry in the run dialog. The assistant uses observations alongside build and test output. **Open manual debugger** during a pause opens the same saved commit with the same launch recipe.
- In **Semi-automatic** mode, choose **Debug Swift / JS / TS…** in the project console, the AI experiment review or its saved checks. Set the source file and breakpoint line. Use a zero line to continue the observation sequence on that commit. **Send output to AI…** opens the assistant with the debugger log and the sources at that commit.

[More AI and experiment exercises](ai-experiments-tutorial.md)
