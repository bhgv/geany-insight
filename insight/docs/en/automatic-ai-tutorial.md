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

3. Geany builds the saved commit, runs the program under local GDB and sends the model stack frames, arguments and available locals. The model may request another stop at a line of a source it has read and one GDB step. Geany then saves the proposed change on a separate branch and runs the checks again.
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

After checks pass, Geany runs the benchmark command three times and shows the median elapsed time. The selection advances when a verified candidate improves on the best result by at least 3%. Increase the workload for very short runs. Timing includes command startup and output collection. A candidate that fails tests is excluded from the timing comparison.

**Cancel request** stops the current step. Completed trials and their measurements remain in the report. The run dialog remembers its settings for the project.

[More AI and experiment exercises](ai-experiments-tutorial.md)
