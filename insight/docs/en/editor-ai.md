# Editor and project AI assistant

[Use the project assistant for diagrams, reports and source formatting.](ai-project-diagrams.md)

See the [step-by-step connection tutorial](ai-connections.md) or open **Connection Wizard…** next to the profile selector.

Open **Tools → Editor / Project AI Assistant…** with the source document selected. The assistant lives inside the existing Diff/Merge window. It shares [console assistant](console-ai.md) API settings: OpenAI/ChatGPT API, Grok, DeepSeek, Qwen and compatible servers. Python 3, an API key and a model ID are required. Expand **API settings** to configure them. Keys remain in memory; only endpoint, provider, model and Python executable are saved.

![Accumulating requests and reviewing code variants](../media/editor-ai.svg)

## Main toolbar and project tasks

**AI Assistant** on the main toolbar opens actions for the current buffer, a new project, new files, or a task in the open project. **Create project with AI…** is also available in the **Project** menu.

| Action | Result |
| --- | --- |
| **Write or edit the current buffer with AI…** | Opens the buffer in Diff/Merge. Start with an empty buffer to write a new source. |
| **Create project with AI…** | Proposes starter files. Choose a project name and parent folder in the review to create the sources and a new `.geany` project. |
| **Generate new project files with AI…** | Adds the reviewed files to the current project. Choose whether to save them and whether to open their tabs. |
| **Generate files outside the project with AI…** | Opens the reviewed files as independent editor tabs. Pick a destination folder and choose whether to save immediately. |
| **Edit project files with AI…** | Searches and reads indexed project sources as needed, then proposes a set of edits and new files. Open sources use their editor buffers. |
| **Fix compiler errors with AI…** | Captures compiler output and jumps to the first recognized source location. Use the local terminal's context menu to capture its selection or visible output. |

Choose **Send** to submit the task and allow the assistant to read relevant indexed files for that request. In **Review generated source files…**, compare the contents, choose the files to include, and apply the edits. Each edited buffer receives one Undo action. Select **Save edited files after applying** to write edits to disk immediately. Submit a new request if a source changes after the assistant reads it.

### From the editor context menu

Right-click source and select **Open in AI Assistant…**. The prompt starts with the selection, or the word at the click position. Append your request in the same field. **Enter** inserts a new line and **Ctrl+Enter** sends the request. The caret remains visible while composing.

After sending from a project file, the assistant can request the complete originating buffer, other indexed files, literal searches, and native relationship rows without another attachment step. Open unsaved buffers take priority. Relationship rows provide indexed definitions, scopes, base types and available lexical call candidates. Outside the project, the editor opens the single-buffer review.

### Applied AI changes

Open **AI project changes…** on the main toolbar to find previous applications. Select a request and a file, then choose **Compare applied change**. The two read-only Diff/Merge panes show the captured before/after text with line numbers, highlighted changes and synchronized scrolling. The original request appears above them. These snapshots stay the same after subsequent edits, saves and editor restarts.

Each applied batch becomes a commit on `ai-changes` in the project's private bare Git repository. The commit stores the request and before/after snapshots. The same repository's `project-state` branch records initial on-disk project members, file additions and removals found by project scans, and the exact bytes from saves in the editor.

The private repository is stored next to the index in `insight/projects/<project-id>.pdb.history/history.git` under the editor profile. It uses no working tree or remote. Project files can also be tracked in their own Git repository. Project-state history requires an installed Git. AI changes fall back to local snapshot records if Git is unavailable.

Name the languages and filenames you want in the request, for example `src/main.c`, `tools/check.py` and `scripts/init.lua`. The editor detects the file type from each generated name.

**Save new files to disk** and **Open new files in the editor** are independent for the current-project workflow. With both off, the generated files appear in the project list as session drafts. Open a draft from the list to edit and save it. A normal save creates any required folders and persists the project membership. The editor asks before discarding closed drafts when exiting.

**Analyze source relationships after applying** opens a native report. It reads unsaved tabs and closed project drafts, looks for cross-file call candidates, and lists base types recorded by the parser. For a project it searches the current project scope. Outside the project it analyzes the generated set. Call matches are lexical candidates. The analysis covers up to 256 source files and 32 MiB of text.

**Manage AI project drafts…** lists the current project's session drafts and previews the selected source. Select several closed drafts to save them in the project without opening tabs. A file conflict rolls back the new files from that save and keeps the drafts available. **Discard drafts** removes selected closed drafts after confirmation. Use **Analyze selected** to check their relationships before saving.

**Analyze open source relationships…** starts the report separately from any AI request. If the active file belongs to the project, the report uses its project scope. Otherwise it uses the named standalone tabs. **Analyze again** rereads the report's source scope, including current unsaved edits.

Click an underlined source location in the relationship report, or put the caret on it and press **Enter**. Call rows link to both the call site and the definition. Base-type rows link to the declaration that names the base. A project draft opens from memory. If edits move a line, the editor jumps to its unique exact match. If it cannot identify that line, use **Analyze again**.

Project requests support literal search and targeted file reads within the indexed file list. Each request allows up to four model replies, 256 KiB of read source text and 16 proposed files. The single-buffer Diff/Merge workflow is described below.

![Project request and source review workflow](../media/project-ai.svg)

The Linux toolbar test uses a local model fixture to verify diagnostic navigation, reading unsaved source, blocking stale edits, creating a nested file, saving and undoing an edit, and opening a generated project.

## Tasks and accumulated requirements

Choose a standard task and press **Add standard task**, or enter a custom multiline request. Tasks cover syntax/diagnostics, logic/edge cases, formatting, better solutions, readable function/variable/class/struct/macro names, algorithms, function reference, useful comments and documentation.

**Add request and generate variant** sends the new request together with all requirements of the selected variant, the current editable Result, the target path and the displayed project context. Requests accumulate. **Accumulated requirements for this variant** shows the full text. While a request is pending, Result is locked; **Cancel request** preserves the previous variant and the draft request. Closing the window also cancels it.

This is model analysis, not a compiler or test run. Review syntax and logic claims against actual tools. Standard tasks ask for evidence, uncertainty, preserved contracts and any cross-file changes still needed. Unstructured answers are shown as explanations without replacing code.

## Variants and manual correction

Left shows the captured source; Right shows the proposal; **Result is manually editable**. A successful reply stages its complete proposal in Result, leaving the source document unchanged. The next request uses Result, including manual corrections.

- **Undo variant / Redo variant** restore code, accumulated requirements and explanation together. Manual Result changes are retained as a variant before the next request or variant navigation. A new request after Undo branches the history and drops the old Redo branch.
- Normal Diff/Merge **Undo / Redo** operate on Result edits and block choices within the current comparison.
- Each file retains up to 32 in-memory variants. Switching files captures Result and restores that file's own history.

**Apply Result to Source** changes the editor buffer in one Undo only if the captured source still matches and is writable. It never silently overwrites changed/renamed sources. No automatic Save or SSH upload occurs. Use normal editor Save and project validation afterwards.

## Open source and refresh

**Open source in editor** selects the original document in the main editor, keeping AI Diff open and Result staged. Edit there, then press **Refresh sources** in AI Diff. Refresh is explicit; returning focus does not overwrite anything.

Selected sources are reread from open editor buffers (including unsaved edits), or disk. Result and variant histories are retained while Left is refreshed. Automatically generated, unmodified project context is rebuilt too; custom context is retained. Compare the new source against the retained Result before applying. Explicit refresh can reread a closed saved file; an open renamed document must be added again.

## Project review

**Project files…** displays actual indexed project membership. Wait for indexing, select files and press **Add selected files**. **Add current file** captures the current open document. **Remove file** removes the selected file from this session; rebuild context if it included that source.

**Prepare project context** collects complete snapshots of the other selected files. Expand **Project context sent with each request** to inspect or edit it. Selecting files and preparing context do not upload data. Rebuild context for another target as needed. Proposals and application are per file: switch targets and request the corresponding changes. No automatic multifile patches or command execution occur.

Limits: **16 files** per session; **128 KiB** per complete UTF-8 source/Result; **64 KiB** project context per request; **4 KiB** additional request; **16 KiB** accumulated requirements. Oversize input is rejected without silent truncation. This reviews the selected group, not necessarily a complete large project; use separate sessions for other groups.

## Recent and frequent requests

**Recent and frequent requests** offers up to 20 recent and 20 most-used requests. Selection appends text to the draft without sending it. Standard tasks also append to the current draft.

**Errors → source**, **Shell help**, **Explain output** and **Connection help** stage an editable prompt. History and the four frequent requests are separated by usage context: Local terminal, SSH, TTY, manual console, diagnostics, program help, source help, and Editor/Project. Each context retains up to **100 unique requests**; repeating a request updates its frequency and recency, and adding the 101st discards the oldest. Selecting does not send: edit the text, then press **Send**. **Delete selected** removes one entry; **Clear history** clears this context only and leaves the current prompt editable. Answer history is separate: up to 32 replies held in the window's memory.

Requests are saved immediately before dispatch in **`<project-file>.ai-history/`**, beside the project file, with a separate `.conf` per context. The directory can be tracked with the project in Git. Without a project, storage uses `insight/ai-history/` under the configuration directory. Restarting reloads the history. An open window stays bound to the project it was created for; reopening terminal Ai after switching projects creates a window with the new project's history. The history controls' tooltip shows the file path. Only request text, frequency and timestamp are stored, excluding API keys, replies, terminal output and attached source. A save failure displays an error and prevents dispatch.

## Validation

Core tests cover accumulated requirements, variant Undo/Redo, branching, bounds and durable prompt usage. The full-editor Linux GUI test uses a real indexed project and loopback mock API to check project context, manually edited Result in subsequent requests, cumulative requirements, variant navigation, source opening, refresh without Result loss, stale/read-only guards, one Undo, unchanged disk, prompt lists and cancellation. Live provider accounts, Windows and Android were not tested.


The **Project consistency** task reviews the target and selected context together and lists evidence and cross-file corrections. Standard task prompts follow the selected interface language.


**Recompare variant** retries a cancelled/failed comparison without losing the retained variant. It first captures manual Result corrections when a complete comparison is available.


## Actual application window

This is the real editor/project AI panel in the complete Linux editor under Xvfb. The project source, requests and replies are synthetic loopback mock API fixtures, not a live provider session. The snapshot shows cumulative requirements, a retained manual correction, explicit refresh and editable Result.

![Editor/project AI in the native Diff/Merge window](../media/editor-ai.jpg)


Verified implementation: [`08eb8655d4d40be8c8c61f62a07d65224c0791cb`](https://github.com/bhgv/geany-insight/commit/08eb8655d4d40be8c8c61f62a07d65224c0791cb). [Native Linux run 39602110109](https://github.com/bhgv/geany-insight/actions/runs/39602110109): complete editor build/install with VTE, comparison-core checks and **68/68 selected tests passed**, zero failures, skips or timeouts. Includes variant recovery after cancelled comparison, compact search keyboard commands and prompt usage shared by review windows. Live provider accounts were not tested.

[Shared AI Connections / Общие подключения ИИ](ai-connections.md) — shared profiles, optional key storage and parallel answer selection supersede the earlier single-connection setup.

[Shared comparison layout / Единое оформление сравнений](comparison-layout.md).

## Connection fields, collapse and a unified conversation screen

API URL, model, key and helper executable fields have purpose tooltips and expand with the window. The **Collapse** tab folds the top block down to its tab strip; select another tab to restore its content. The conversation receives the freed height.

In the regular AI window, input and replies share one black screen. Earlier messages are protected; edit the current request after **You>**. **Enter** inserts a line; **Ctrl+Enter** or **Send** submits. Native selection, copy and paste are supported. Select a saved request to edit it before resending. Command actions, attachments and answer variants are in the upper tabs. The editor assistant retains its main Diff / Merge area for reviewing code.

Initial geometry is bounded to the current monitor's work area, accounting for the titlebar. Title buttons minimize, maximize/restore and close the window. Resizing gives free space primarily to the conversation screen (or code comparison in the editor assistant).
