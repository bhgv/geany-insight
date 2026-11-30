# Java in Geany Insight

The Java filetype provides syntax highlighting and a symbol outline. Open **Tools → Java** to compile, run or debug the current editor buffer with a JDK 17 or newer. The tools find Java through `GEANY_INSIGHT_JAVA`, `JAVA_HOME`, or `PATH`, in that order.

![Java editor and JVM workflow](../media/java-debugger.svg)

| Command | Result |
| --- | --- |
| **Check Java Compilation** | Compile the buffer and show compiler diagnostics. **Go to Source** jumps to the first error located in that buffer. |
| **Run Current Java Buffer** | Compile and run the buffer in a separate JVM, with program output and line-oriented standard input. |
| **Debug Current Java Buffer…** | Pause at the entry to `main` or an earlier breakpoint and display the stopped thread's stack and visible local variables. |

The tools compile a private copy of the buffer, including unsaved edits. A runnable file must declare a top-level type with `public static void main(String[] args)`. For a saved file whose directory matches its `package`, javac also finds dependencies under the package's source root. Dependencies on the editor's `CLASSPATH` are available to javac and the JVM. The **Build → Execute** command can also launch a saved Java source file directly.

Set breakpoints from **Tools → Java → Toggle Breakpoint at Cursor**. Executable lines bind as their classes load. Use **Step Into**, **Step Over**, **Step Out**, or **Continue** to move through the program. **Go to Source** and editor highlighting are available for stops in the original, unchanged buffer. Point changes in that buffer take effect during the session. The stack can also show frames in dependencies. Breakpoints live in the open buffer.

The editor compiles the active source and reachable source dependencies using the JDK. Maven, Gradle and custom module builds can still be run with their own build commands.
