// SPDX-License-Identifier: GPL-2.0-or-later
// EN: Compiles an editor snapshot and runs or debugs it on a local JVM.
// RU: Компилирует снимок редактора и запускает или отлаживает его на локальной JVM.

import com.sun.jdi.*;
import com.sun.jdi.connect.*;
import com.sun.jdi.event.*;
import com.sun.jdi.request.*;
import com.sun.source.tree.*;
import com.sun.source.util.JavacTask;
import java.io.*;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import javax.lang.model.element.Modifier;
import javax.tools.*;

final class JavaRunner {
    record Program(String classpath, String mainClass, Set<String> types, List<String> arguments) {}

    static final class Source extends SimpleJavaFileObject {
        final String text;

        // EN: Give text the logical source name for javac diagnostics and class names.
        // RU: Присваивает text имя name для диагностики и имён классов javac.
        Source(String name, String text) throws Exception {
            super(new URI("memory", null, "/" + name, null), Kind.SOURCE);
            this.text = text;
        }

        // EN: Return the immutable source. ignoreErrors is unused.
        // RU: Возвращает неизменяемый исходник. ignoreErrors не используется.
        @Override
        public CharSequence getCharContent(boolean ignoreErrors) {
            return text;
        }
    }

    // EN: Append a complete debugger or compiler record to the private events file.
    // RU: Добавляет полную запись record в закрытый файл событий events.
    static void event(Path events, String record) throws IOException {
        Files.writeString(events, record, StandardOpenOption.APPEND);
    }

    // EN: Resolve the source root for pkg using the saved source path original, if available.
    // RU: Определяет корень исходников для pkg по сохранённому пути original при его наличии.
    static Path sourceRoot(Path original, String pkg) {
        Path dir = original == null ? Path.of("").toAbsolutePath() : original.toAbsolutePath().getParent();
        if (pkg.isEmpty())
            return dir;
        Path root = dir;
        String[] parts = pkg.split("\\.");
        for (int i = parts.length - 1; i >= 0; --i) {
            if (root.getFileName() == null || !root.getFileName().toString().equals(parts[i]))
                return dir;
            root = root.getParent();
        }
        return root;
    }

    // EN: Find the conventional public static void main(String[]) in type.
    // RU: Ищет в type стандартный метод public static void main(String[]).
    static boolean hasMain(ClassTree type) {
        for (Tree member : type.getMembers()) {
            if (member instanceof MethodTree method && method.getName().contentEquals("main") &&
                method.getModifiers().getFlags().containsAll(Set.of(Modifier.PUBLIC, Modifier.STATIC)) &&
                method.getReturnType() != null && method.getReturnType().toString().equals("void") &&
                method.getParameters().size() == 1) {
                String argument = method.getParameters().get(0).getType().toString();
                if (argument.equals("String[]") || argument.equals("java.lang.String[]"))
                    return true;
            }
        }
        return false;
    }

    // EN: Compile snapshot as logicalName into private classes. Emit errors with source locations to events.
    // RU: Компилирует snapshot с именем logicalName в закрытый каталог классов. Пишет позиции ошибок в events.
    static Program compile(Path snapshot, Path events, String logicalName) throws Exception {
        JavaCompiler compiler = ToolProvider.getSystemJavaCompiler();
        if (compiler == null)
            throw new IOException("Install JDK 17 or newer to run Java");
        String content = Files.readString(snapshot);
        Path original = logicalName.isEmpty() ? null : Path.of(logicalName);
        String basename = original == null ? "Main.java" : original.getFileName().toString();
        Path classes = Files.createDirectory(snapshot.resolveSibling("classes"));
        String classpath = System.getenv("CLASSPATH");
        if (classpath == null || classpath.isEmpty())
            classpath = ".";
        try (StandardJavaFileManager files = compiler.getStandardFileManager(null, Locale.getDefault(), StandardCharsets.UTF_8)) {
            JavacTask parse = (JavacTask)compiler.getTask(null, files, diagnostic -> {}, List.of("-proc:none"),
                null, List.of(new Source(basename, content)));
            CompilationUnitTree tree = parse.parse().iterator().next();
            String pkg = tree.getPackageName() == null ? "" : tree.getPackageName().toString();
            String prefix = pkg.isEmpty() ? "" : pkg + ".";
            Set<String> types = new LinkedHashSet<>();
            String mainClass = null;
            for (Tree declaration : tree.getTypeDecls()) {
                if (!(declaration instanceof ClassTree type) || type.getSimpleName().length() == 0)
                    continue;
                String name = type.getSimpleName().toString();
                if (original == null && type.getModifiers().getFlags().contains(Modifier.PUBLIC))
                    basename = name + ".java";
                types.add(prefix + name);
                if (hasMain(type) && (mainClass == null || basename.equals(name + ".java")))
                    mainClass = prefix + name;
            }
            Source source = new Source(basename, content);
            DiagnosticCollector<JavaFileObject> diagnostics = new DiagnosticCollector<>();
            List<String> options = List.of("-g", "-proc:none", "-encoding", "UTF-8", "-d", classes.toString(),
                "-sourcepath", sourceRoot(original, pkg).toString(), "-classpath", classpath);
            boolean compiled = compiler.getTask(null, files, diagnostics, options, null, List.of(source)).call();
            boolean located = false;
            for (Diagnostic<? extends JavaFileObject> message : diagnostics.getDiagnostics()) {
                JavaFileObject file = message.getSource();
                long line = message.getLineNumber();
                System.err.printf("%s:%d:%d: %s: %s%n", file == null ? basename : file.getName(),
                    line, message.getColumnNumber(), message.getKind(), message.getMessage(Locale.getDefault()));
                if (!located && file != null && file.toUri().equals(source.toUri()) && line > 0 &&
                    message.getKind() == Diagnostic.Kind.ERROR) {
                    event(events, "error\t" + line + "\n");
                    located = true;
                }
            }
            return compiled ? new Program(classes + File.pathSeparator + classpath, mainClass, types, List.of()) : null;
        }
    }

    // EN: Return the JVM command for program. address enables its loopback debugger connection.
    // RU: Возвращает команду JVM для program. address включает локальное подключение к отладчику.
    static ProcessBuilder process(Program program, String address) {
        Path bin = Path.of(System.getProperty("java.home"), "bin");
        Path java = bin.resolve(Files.exists(bin.resolve("java.exe")) ? "java.exe" : "java");
        List<String> command = new ArrayList<>();
        command.add(java.toString());
        command.add("-Dfile.encoding=UTF-8");
        if (address != null)
            command.add("-agentlib:jdwp=transport=dt_socket,server=n,suspend=y,address=" + address);
        command.addAll(List.of("-cp", program.classpath(), program.mainClass()));
        command.addAll(program.arguments());
        return new ProcessBuilder(command).redirectErrorStream(true);
    }

    // EN: Pump stdin and merged output for child. Return the output thread to drain on exit.
    // RU: Передаёт stdin и объединённый вывод child. Возвращает поток вывода для ожидания при завершении.
    static Thread connectPipes(Process child) {
        Thread input = new Thread(() -> {
            try (OutputStream destination = child.getOutputStream()) {
                byte[] buffer = new byte[4096];
                int length;
                while ((length = System.in.read(buffer)) != -1) {
                    destination.write(buffer, 0, length);
                    destination.flush();
                }
            } catch (IOException ignored) {
                // The child can close stdin before the editor does.
            }
        }, "editor-stdin");
        input.setDaemon(true);
        input.start();
        Thread output = new Thread(() -> {
            try (InputStream source = child.getInputStream()) {
                source.transferTo(System.out);
            } catch (IOException ignored) {
                // The stream can close when the child is terminated.
            }
        }, "java-output");
        output.setDaemon(true);
        output.start();
        return output;
    }

    // EN: Track main and nested source classes from program, compiling breakpoints against loaded locations.
    // RU: Отслеживает классы исходника program и связывает точки останова с загруженными инструкциями.
    static final class Debugger {
        final VirtualMachine vm;
        final EventRequestManager requests;
        final Program program;
        final Path events;
        final Path control;
        final Path breakpoints;
        final Set<ReferenceType> loaded = new HashSet<>();
        final Map<Location, BreakpointRequest> active = new HashMap<>();
        Set<Integer> lines = Set.of();
        String previousLines = "";
        String previousCommand = "";
        BreakpointRequest entry;
        StepRequest step;

        // EN: Set up class-prepare requests on vm for program and store the private editor channels.
        // RU: Настраивает события загрузки классов program на vm и сохраняет закрытые каналы редактора.
        Debugger(VirtualMachine vm, Program program, Path events, Path control) {
            this.vm = vm;
            this.requests = vm.eventRequestManager();
            this.program = program;
            this.events = events;
            this.control = control;
            this.breakpoints = control.resolveSibling("breakpoints");
            for (String name : program.types()) {
                watchClass(name);
                watchClass(name + "$*");
            }
        }

        // EN: Listen for classes matching the binary name or suffix pattern in name.
        // RU: Слушает загрузку классов по двоичному имени или шаблону name.
        void watchClass(String name) {
            ClassPrepareRequest request = requests.createClassPrepareRequest();
            request.addClassFilter(name);
            request.enable();
        }

        // EN: Create a VM-wide breakpoint at location.
        // RU: Создаёт на location точку останова для всей JVM.
        BreakpointRequest install(Location location) {
            BreakpointRequest request = requests.createBreakpointRequest(location);
            request.enable();
            return request;
        }

        // EN: Refresh requested lines and reconcile locations when a class was prepared or the file changed.
        // RU: Обновляет строки и инструкции при загрузке класса prepared или изменении файла точек.
        void refreshBreakpoints(boolean prepared) throws IOException {
            String text = Files.readString(breakpoints);
            if (!prepared && text.equals(previousLines))
                return;
            if (!text.equals(previousLines)) {
                previousLines = text;
                Set<Integer> newLines = new HashSet<>();
                for (String line : text.lines().toList())
                    newLines.add(Integer.parseInt(line));
                lines = newLines;
            }
            Set<Location> wanted = new HashSet<>();
            for (ReferenceType type : loaded) {
                try {
                    for (Location location : type.allLineLocations())
                        if (lines.contains(location.lineNumber()))
                            wanted.add(location);
                } catch (AbsentInformationException ignored) {
                    // A synthetic or stripped class can have no line table.
                }
            }
            for (Location location : new HashSet<>(active.keySet()))
                if (!wanted.contains(location))
                    requests.deleteEventRequest(active.remove(location));
            for (Location location : wanted)
                active.computeIfAbsent(location, this::install);
        }

        // EN: Track a newly prepared type and arrange the initial stop in its main method.
        // RU: Запоминает загруженный type и задаёт первую остановку в методе main.
        void prepared(ReferenceType type) throws IOException {
            loaded.add(type);
            if (entry == null && type.name().equals(program.mainClass())) {
                for (Method method : type.methodsByName("main", "([Ljava/lang/String;)V")) {
                    if (method.isStatic() && method.location() != null) {
                        entry = install(method.location());
                        break;
                    }
                }
            }
            refreshBreakpoints(true);
        }

        // EN: Wait for debugger events, keeping breakpoint edits in sync while the VM runs.
        // RU: Ждёт события отладки и синхронизирует правки точек, пока JVM выполняется.
        void loop() throws Exception {
            while (true) {
                EventSet batch = vm.eventQueue().remove(100);
                if (batch == null) {
                    refreshBreakpoints(false);
                    continue;
                }
                LocatableEvent stopped = null;
                for (Event next : batch) {
                    if (next instanceof VMDeathEvent || next instanceof VMDisconnectEvent)
                        return;
                    if (next instanceof ClassPrepareEvent prepared)
                        prepared(prepared.referenceType());
                    if ((next instanceof BreakpointEvent || next instanceof StepEvent) && stopped == null)
                        stopped = (LocatableEvent)next;
                }
                if (stopped != null)
                    pause(stopped.thread(), stopped.location());
                batch.resume();
            }
        }

        // EN: Publish the suspended thread at location and wait for a unique editor command.
        // RU: Передаёт состояние остановленного thread на location и ждёт новую команду редактора.
        void pause(ThreadReference thread, Location location) throws Exception {
            if (entry != null) {
                requests.deleteEventRequest(entry);
                entry = null;
            }
            if (step != null) {
                requests.deleteEventRequest(step);
                step = null;
            }
            List<StackFrame> frames = thread.frames(0, Math.min(thread.frameCount(), 20));
            StringBuilder stack = new StringBuilder();
            for (StackFrame frame : frames) {
                Location at = frame.location();
                stack.append(at.declaringType().name()).append('.').append(at.method().name())
                    .append(':').append(at.lineNumber()).append('\n');
            }
            StringBuilder locals = new StringBuilder();
            if (!frames.isEmpty())
                showLocals(frames.get(0), locals);
            int line = loaded.contains(location.declaringType()) ? Math.max(0, location.lineNumber()) : 0;
            event(events, field("stack", stack.toString()) + field("locals", locals.toString()) +
                "step\t" + line + "\n");
            while (true) {
                refreshBreakpoints(false);
                String command = Files.readString(control).strip();
                if (!command.isEmpty() && !command.equals(previousCommand)) {
                    previousCommand = command;
                    String action = command.substring(command.indexOf(' ') + 1);
                    if (action.equals("stop")) {
                        vm.exit(0);
                        return;
                    }
                    resume(thread, action);
                    return;
                }
                Thread.sleep(40);
            }
        }

        // EN: Install a one-shot source-line step for thread when command requests one.
        // RU: Для команды шага command создаёт одноразовую остановку thread на строке исходника.
        void resume(ThreadReference thread, String command) {
            int depth = switch (command) {
                case "into" -> StepRequest.STEP_INTO;
                case "over" -> StepRequest.STEP_OVER;
                case "out" -> StepRequest.STEP_OUT;
                default -> -1;
            };
            if (depth >= 0) {
                step = requests.createStepRequest(thread, StepRequest.STEP_LINE, depth);
                for (String prefix : List.of("java.*", "javax.*", "jdk.*", "sun.*", "com.sun.*"))
                    step.addClassExclusionFilter(prefix);
                step.addCountFilter(1);
                step.enable();
            }
        }
    }

    // EN: Append the visible variables of frame to destination without invoking target methods.
    // RU: Добавляет видимые переменные frame в destination без вызова методов программы.
    static void showLocals(StackFrame frame, StringBuilder destination) {
        try {
            List<LocalVariable> visible = frame.visibleVariables();
            Map<LocalVariable, Value> values = frame.getValues(visible);
            for (LocalVariable variable : visible) {
                Value value = values.get(variable);
                destination.append(variable.name()).append(" = ");
                if (value instanceof StringReference string)
                    destination.append('"').append(string.value().replace("\0", "\\0")).append('"');
                else if (value instanceof ArrayReference array)
                    destination.append(array.referenceType().name()).append(" length=").append(array.length());
                else if (value instanceof ObjectReference object)
                    destination.append(object.referenceType().name()).append('@').append(object.uniqueID());
                else
                    destination.append(value);
                destination.append('\n');
                if (destination.length() > 1024)
                    break;
            }
        } catch (AbsentInformationException ignored) {
            // Dependencies may not contain local variable information.
        }
    }

    // EN: Encode a bounded value text for the named editor field.
    // RU: Кодирует ограниченный текст text для поля редактора name.
    static String field(String name, String text) {
        int limit = text.offsetByCodePoints(0, Math.min(720, text.codePointCount(0, text.length())));
        String encodedName = Base64.getEncoder().encodeToString(name.getBytes(StandardCharsets.UTF_8));
        String encodedValue = Base64.getEncoder().encodeToString(text.substring(0, limit).getBytes(StandardCharsets.UTF_8));
        return "1\t" + encodedName + "\t" + encodedValue + "\n";
    }

    // EN: Launch program using mode and the private events/control channels.
    // RU: Запускает program с mode через закрытые каналы events и control.
    static int launch(Program program, String mode, Path events, Path control) throws Exception {
        ListeningConnector connector = null;
        Map<String, Connector.Argument> settings = null;
        String address = null;
        if (mode.equals("debug")) {
            connector = Bootstrap.virtualMachineManager().listeningConnectors().stream()
                .filter(candidate -> candidate.name().equals("com.sun.jdi.SocketListen")).findFirst().orElseThrow();
            settings = connector.defaultArguments();
            settings.get("localAddress").setValue("127.0.0.1");
            settings.get("port").setValue("0");
            settings.get("timeout").setValue("10000");
            address = connector.startListening(settings);
        }
        Process child = null;
        try {
            child = process(program, address).start();
            Thread output = connectPipes(child);
            if (connector != null) {
                VirtualMachine vm = connector.accept(settings);
                connector.stopListening(settings);
                connector = null;
                try {
                    new Debugger(vm, program, events, control).loop();
                } catch (VMDisconnectedException ignored) {
                    // Normal VM exit can close the event queue before its final event.
                }
            }
            int status = child.waitFor();
            output.join();
            return status;
        } finally {
            if (child != null && child.isAlive())
                child.destroyForcibly();
            if (connector != null)
                connector.stopListening(settings);
        }
    }

    // EN: Compile the snapshot and run the requested action from args.
    // RU: Компилирует снимок и выполняет команду из args.
    public static void main(String[] args) {
        try {
            Path events = Path.of(args[2]);
            Program program = compile(Path.of(args[1]), events, args[4]);
            if (program == null)
                System.exit(1);
            if (args[0].equals("check"))
                return;
            if (program.mainClass() == null)
                throw new IOException("The current Java source has no public static void main(String[] args)");
            if (args.length > 5)
                program = new Program(program.classpath(), program.mainClass(), program.types(),
                    Arrays.asList(args).subList(5, args.length));
            System.exit(launch(program, args[0], events, Path.of(args[3])));
        } catch (Exception error) {
            System.err.println(error.getMessage());
            System.exit(2);
        }
    }
}
