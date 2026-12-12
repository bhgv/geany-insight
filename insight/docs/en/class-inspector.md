# Class Inspector: C++ and Python

Open **Navigate → Inspect C++ / Python Class…**, or the same editor context-menu command. Put the caret inside a class/method definition and leave the class name empty, or enter a qualified class name such as `N::Derived` or `models.Derived`. Press **Inspect / Refresh**.

![Class ancestry, method origins and granting friendship](../media/class-inspector.svg)

The inspector provides coordinated views:

- **Ancestry / friends**: all captured base paths, including repeated diamond paths. C++ edges show access and `virtual`. Friend edges appear under the class granting access; use **Show friend edges** to hide them.
- **Methods / origins**: method name, declaring class, full available signature, lookup state and source location. C++ distinguishes own, inherited lookup candidates, overridden declarations, name hiding and ambiguous lookup. Python also shows replaced definitions, descriptors and nonmethod class bindings that shadow a parent method.
- **Override / lookup chains**: C++ compiler-confirmed override edges; Python per-name definitions/bindings in C3 order. For Python, later entries show where name lookup continues after an owner in cooperative `super()` traversal.
- **Friend grants**: C++ friend classes/functions/templates and the exact granting class. Friendship is neither inherited nor transitive. Python has no corresponding language construct.
- **Python MRO**: the complete computed C3 sequence, including the implicit built-in `object` tail. If parents/order cannot be established, this page stays empty and the status explains the unresolved or inconsistent ancestry.
- **Data members / origins** (C++): name, declaring class, type, access and source for each field or static data member. Separate rows show hiding and ambiguity. Static rows open the definition in the current translation unit or a uniquely verified definition in another project file. The declaration remains available as a fallback.

Select any source row for a syntax-colored, numbered, read-only preview. **Open declaration / definition**, or double click, opens its captured token in the source editor. **Inspect selected class** follows a base or known friend class inside the current request scope. The filter searches names, owners, signatures, states and locations without running another analysis. Inspecting and previewing preserve source text, Undo and clipboard.

## C++ scope and interpretation

C++ uses the native Clang AST and compiler member-name lookup for the current translation unit and its included headers, with captured named open buffers overriding disk contents. Use a `.cpp` translation unit or configure `compile_commands.json` for C++ `.h` headers. Compiler arguments are sanitized and are never executed as shell commands. Ordinary analysis/index formats and rename proof formats remain unchanged.

The inspector shows concrete classes and instantiated template bases available in that AST. It does not instantiate an arbitrary dependent primary template solely to display a guessed hierarchy. Only explicit source methods are listed; implicit generated special members and inherited-constructor expansion are excluded. User-written special members of the selected class are labelled separately. Friend template/dependent relationships retain explicit states.

A lookup candidate identifies where the member name comes from. Declaration access (`public/protected/private`) and inheritance access are shown separately. Actual call selection also depends on arguments, access at the call site and receiver state; the report does not execute virtual dispatch. Overloads retain separate signatures. Nonvirtual diamond object paths are marked ambiguous where needed; virtual-base paths remain distinguishable in ancestry.

To trace `timeout` in `Worker`, open **Data members / origins** and filter for `timeout`. If a member hides a base declaration, both rows remain visible. Double-click the row you want to open. For a method or static member in another `.cpp`, the inspector takes candidates from the ready project index and rechecks their identity with Clang. Each overload has its own signature and source link. **Override / lookup chains** can also open a verified base-method definition. If multiple definitions are confirmed, the row shows that state and continues to open the declaration.

In an open C++ project, **Open descendants graph** hands off the inspected class to the **Relations** panel. The project index supplies the first descendants under the class root. Expand branches for indirect descendants, or double-click a class to open its declaration.

## Python scope and interpretation

Python uses the editor's bundled native indexer on fresh snapshots of the complete project Python file list, or named open Python files without a project. No external Python interpreter or project-module import is used by the inspector. Explicit imports/aliases resolve only to captured source modules; same-name foreign classes are not guessed.

For ordinary literal base lists, C3 determines the static declaring owner and the later per-name lookup chain. For `D(B, C)` with `B(A)` and `C(A)`, the order is `D, B, C, A, object`: a method from C can win over a method from A even though B is the first parent. Methods overwritten later in the same class body and class attributes shadowing methods remain visible.

This is a static declaration view. Dynamic base expressions, explicit metaclasses, decorated classes, missing modules and excessive ancestry prevent a complete MRO claim. Conditional/complex class bodies, generated slot bindings and unknown method decorators mark lookup uncertain. Properties remain descriptor bindings; the inspector does not infer the callable returned by an arbitrary descriptor/decorator or alias assignment. Runtime monkey patching, custom metaclass behavior, instance attributes and dynamically modified `__bases__` can differ from these declarations. Built-in method bodies are not expanded. No project code is executed.

## Refresh and limits

Reports are immutable snapshots. Name edits, **Stop** and closing the window cancel/discard pending requests. Before publishing or opening a location, captured source bytes and dependency stamps are rechecked; changing project/source membership also blocks old Python navigation. Refresh after edits. Partial/ambiguous/unresolved states remain visible instead of silently asserting a complete hierarchy.

Limits: 256 captured inputs, 1 MiB UTF-8 per source, 16 MiB total snapshots, 2,000 ancestry rows, depth 32, 4,096 rows each for methods, data members, lookup chains and friends, 511 captured Python class declarations and 16 million C3 comparisons. Large or unavailable source previews remain non-navigable and mark the report partial. Project search verifies up to eight indexed hits per method or static member and up to 16 file/class pairs per report. Other C++ relationships cover the current translation unit. Uncaptured libraries are outside the request scope.

References: [Python C3/MRO](https://docs.python.org/3/howto/mro.html), [C++ friend declarations](https://eel.is/c++draft/class.friend).
