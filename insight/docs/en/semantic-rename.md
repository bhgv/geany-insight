# Rename a C/C++ symbol

Put the caret on a variable, parameter, field or ordinary function, then choose **Navigate → Clang C/C++ → Rename C/C++ Symbol…**. The editor context menu offers the same command. This requires the native Clang backend.

1. Enter a fresh identifier and press **Preview**.
2. Review the complete file/line/column list. Selecting a row highlights that exact occurrence in numbered, syntax-colored **Before** and **After** panels.
3. Press **Apply complete rename**. Required closed files open in the editor. Each changed buffer receives one Undo action. Save with the normal Save commands when ready.

![Compiler-bound rename with shadowing](../media/semantic-rename.svg)

The scope is the complete stable project file list, or the named open C/C++ files when no project is open. Unsaved buffers override disk contents. C/C++ `.inc` files participate when their include language is known. The scope is shown in the review window; references in other projects or unlisted translation units cannot be discovered automatically. For `.h` headers in C++ projects, provide `compile_commands.json` so Clang can select the including translation unit’s language and flags. Run your normal build/tests after saving.

The command collects exact Clang declaration/reference identities, includes their definitions and preserves unrelated same-name symbols, comments and strings. Before publishing a plan it reparses **all captured sources with the proposed edits** and verifies the new bindings. Ordinary navigation/index caches retain their existing format; this analysis runs only on an explicit Preview. No external search program runs.

The first implementation deliberately requires a name unused by any code identifier in the captured scope. It supports plain variables, parameters, fields and nonvirtual, nontemplate functions. It refuses types, namespaces, operators, program entry points, templates/virtual methods, missing in-scope definitions, macro-generated or escaped spellings, unresolved/inactive same-name tokens, parse errors, ambiguous compiler settings and incomplete coverage. A textual replacement is a separate command with different guarantees. Individual semantic occurrences cannot be unchecked.

Apply rechecks the entire captured source set, document identities, read-only state, compiler configuration and header dependency stamps before editing. Changed input or scope requires another Preview; changing the original caret buffer requires reopening the tool. Unsaved dependencies outside the scope must first be saved. Source files are never saved by Preview or Apply; BOM, encoding and line-ending persistence remain the normal editor Save operation. If an extension interferes between buffer edits, the status reports the number actually changed and each changed file retains Undo.

Limits: 256 captured files, 1 MiB UTF-8 per source, 16 MiB total inputs / 32 MiB proposed sources, 128 changed buffers and 100,000 replacement tokens. Compiler AST/dependency limits can require a narrower scope. **Stop**, name edits and closing the window cancel or discard pending proofs without source edits.
