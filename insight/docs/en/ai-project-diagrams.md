# Project AI diagrams, reports and source editing

[AI and experiments tutorial](ai-experiments-tutorial.md)

Open a project, let its source index finish, and choose **AI Assistant → Edit project files with AI…** on the main toolbar. If you already have a symbol selected, right-click it and choose **Open in AI Assistant…**. Enter starts a new line. Ctrl+Enter sends the request with its editor context.

![Project AI requests and their destinations](../media/ai-project-diagrams.svg)

## Navigate from the diagram to source

| What to ask for | Example prompt | Where the result opens |
| --- | --- | --- |
| C++ or Python class inspection | Inspect `net::Session` in `src/session.cpp`. Show ancestors, derived classes, friends, and which ancestor defines `reset`. | [Class Inspector](class-inspector.md). Select a result to preview it, then open its declaration or definition. Select an ancestor to inspect it in turn. C++ friendship and exact member origins require an appropriate Clang backend. |
| C++ field or static member | Show which class declares `timeout` in `net::Session` from `src/session.cpp`, and where the static member is defined in another project source file. | The Class Inspector opens **Data members / origins**. The requested name is already in the filter. Double-click the desired owner to navigate. |
| C++ method definitions | Show the implementations of `reset` inherited by `net::Session` from `src/session.cpp`. | The Class Inspector opens **Methods / origins**, filtered by name. Each overload opens its own definition when available in the project. |
| Symbol relations | Open a graph of references to `g_active_session`. Then ask for its definitions, or for the members, base classes, or derived classes of a named type. | [Relations](panel-relations.md) in Graph mode. Click nodes to open source. Graph filters, history and exporting are covered in [Relation results](relation-results.md). |
| C++ descendants | Show the project descendants of `net::Session`. | Relations opens an expandable hierarchy. Double-click a source node to open the corresponding class. |
| Call chains | Show call paths from `src/reader.cpp:84` to `db::RecordStore::put`. Show call sites and branch conditions. | [Call paths](source-routes.md). Pick the definition if overloaded, then click a function, call site or condition. The index searches bounded call candidates. The graph shows structural guards without evaluating runtime conditions. |
| Control flow within a function | Build the control-flow graph of the function containing `src/reader.cpp:84`. | [Control flow](source-routes.md). Supported brace-bodied functions show branches, loops, exits and linked statements. The same panel can build a chart for a selected block of complete statements. |
| Variable reads, writes and data transformations | Draw where `g_active_session` is set and read before `src/main.cpp:156`. Label each edge with the value or condition. Alternatively, draw the data flow from `read_packet` to the stored record. | **AI source diagram**. Click a node or activate its row in the table below. The assistant reads relevant project sources and uses the project index to find references. Edges are inferred from the source, with limits for runtime aliasing, dispatch and concurrency. Rebuild the graph after a linked source changes. |

The [call and relation tutorials](relations-calls.md) show how to open caller/callee trees and language-specific analyses directly from the editor. [Source routes](source-routes.md) also explains how to place and link bookmarks manually and save that route with the project.

If project indexing is running when the class inspector opens, the assistant request waits briefly and retries automatically. **Stop** cancels the wait.

## Report on local project work

Ask the project assistant **Show today's work report with a table and chart**, or **Show work from 2026-12-01 through 2026-12-12**. You can also pick **AI Assistant → Project work report…** and enter both dates without a model connection.

The range includes both dates in the editor's local time zone. The table shows file changes, additions, removals and applied AI batches per day. The chart stacks the file operations and gives AI batches their own bar. Counts come from the project's internal Git history. The initial snapshots count as additions. Saving identical contents produces no file delta. The report reads up to 500 records per history branch in the selected period and labels a truncated result. See the [project database guide](project-database.md) and [project AI changes](editor-ai.md) for the recorded snapshots and diffs.

**Files in period** shows changes, additions and removals for each path. Double-click a day in **Daily overview** to filter the file list to that date. **Show all dates** restores the whole interval. Double-click a file to open its current version when it is still in the active project. Files removed during the period remain in the table. Private history entries stored without a path are grouped under **Other project entries**. The report retains up to 50,000 file and day/file summaries combined.

Select a file and click **Compare period** to see a read-only diff from before its first recorded operation to after its last operation in the selected day or interval. **Compare last change** shows the last individual operation in that scope. For a file added and removed within the same interval, use the latter to see the version before removal. Both sides come from the captured private Git history. Comparisons support UTF-8 snapshots up to 1 MiB. If the project history limit is reached, the last-operation comparison stays available.

In **Activity journal**, the newest entries appear first. Use the filter above the list to show changes, additions, removals or AI batches. Search by part of a path to find project file operations and AI batches that affected that path. Select a project file entry to see which paths were saved, added or removed in that recorded operation. Double-click a path to compare its exact before and after snapshots. Select an AI change and click **View AI request and changes** to see the original prompt, choose an affected file and compare the applied change. The journal lists the affected files under the selected AI batch. Double-click a file to open the original prompt with that file selected. Select a file and click **Compare applied change** to open its diff and original prompt directly. Both comparisons remain available after subsequent edits. The journal stores details for up to 50,000 file operations per report.

## Try a different change from an older version

1. Open a file comparison from the work report or from AI change history. Use **Fork left into editor** or **Fork right into editor** to create a separate internal Git branch and open it in a tab named `variant-…`.
   To start from the current buffer, choose **Create variant from editor buffer** in the project source tab’s context menu. This includes unsaved text.
2. Edit the new tab independently. Each fork starts from the selected snapshot. **Save** commits the editor contents to that branch in the project's hidden Git. The original source remains in place. **Save As** exports the variant to a separate file.
3. Choose **Compare variants…** in the project source tab’s context menu or in a historical comparison for that source. Select a saved branch on the right and click **Open selected variant** to continue editing it after closing the tab or restarting. To compare, choose the left and right versions and click **Compare**. The list includes available snapshots, saved branches and the current source buffer when open. For an open branch, comparison uses the latest editor text, including unsaved edits.

4. Select a saved branch on the right and click **Show branch revisions** to add its latest 100 commits to both selectors. The most recently saved branches appear first. Each revision shows its local save time and short commit ID and uses the committed text. Select any listed revision on the right and click **Fork from revision** to continue in a new branch.

5. With the original source open, select a version on the right and click **Apply variant to source**. The editor saves the previous buffer, including unsaved edits, in an internal Git branch named `backup-…` before replacing it. **Undo** restores the buffer in one step. Use **Save** on the source tab when you want to write the change to disk.

6. Select a branch on the right and click **Name variant…** to give it a recognizable label. Geany stores the label in the project's hidden Git. Clear the name to show only the generated identifier again.

7. Type part of a name, date or commit ID in either selector and choose a suggestion. The entry context menu also offers **Search with AI…**. The assistant drafts a request using the available choices. The same command is available in GTK search fields across the editor, including Find, Find in Files and the project search. Project source search can use the project index. Review the query and context before sending it.

## Multi-file experiments

![Experiment branch, working buffers and checks](../media/project-experiment-workflow.svg)

1. Choose **Project → Project experiments… → New experiment…**. The private Git branch starts from the latest saved project snapshot. Open files from its list. Use **New experiment file…** for a relative path in the checkout. Save the tabs and click **Commit saved files**.
2. **Compare with** selects the working project or another experiment. **Changed files only** lists difference candidates, including unsaved edits. Comparison between two experiments is read-only. **Compare / apply blocks…** opens the selected file in Diff / Merge using the live buffer when present. **Apply selected files** transfers whole text files to working buffers. It backs up existing contents in hidden Git before applying. Removals can be reviewed as diffs. The transfer supports UTF-8 files up to 1 MiB and does not save working buffers to disk.
3. **Run experiment build…** or **Run experiment tests…** prepares the configured command for review. The command runs on the branch’s committed files in a separate checkout with your normal user permissions. Select a diagnostic to open the experiment file or choose **Review diagnostic with AI…** for a correction. Apply the review, save the experiment file, commit and **Rerun check**.
4. **Experiment checks** in the project work report includes the committed revision, command, status and output for the chosen dates. A repeated check links to its predecessor. Applied AI edits retain the request and a side-by-side diff in **View applied AI edit**.
5. In **Source matches**, click **Pin AI search**. Open **Pinned AI searches…** from the main AI menu to revisit results in the message-area notebook. Results are grouped by file and show the matched line, source preview and why the model selected it.
6. Source diagrams use solid lines for indexed static calls and dashed lines for AI-inferred links. Reads, writes, call sites and conditions can appear as separate node roles. Native call paths and control flow retain their source links and structural branch conditions.

## Format source and add comments

1. Open a file and pick **Format source with AI…** or **Add source comments with AI…** from the toolbar's AI menu. The draft includes the current file when it belongs to the project.
2. Name any additional files or narrow the request. For example, ask to follow `.clang-format` in `src/reader.cpp` and `src/writer.cpp`, or to document the queue's ownership rules in `src/queue.cpp`.
3. Send with Ctrl+Enter. Review the proposed source for each file and choose what to apply and save. Check the original request and applied comparison later under **AI project changes…**.

### Merge, restore and revisit results

1. Save and commit the experiment, then choose **Merge experiment…**. The editor uses the common Git ancestor, the committed experiment and the working project files on disk. Save any open project edits before transferring. The review lists modifications, additions, deletions and detected renames.
2. Double-click a row to compare the working file with the proposed result. Git combines compatible edits and marks conflict blocks. Resolve the blocks in the result pane or leave the file out of the transfer. **Transfer to disk** stores both sides of the selected batch in the project's private Git before writing. Transfers accept UTF-8 text up to 1 MiB per file, 128 changes and 32 MiB across saved snapshots.
3. **Restore experiment transfer…** selects a restore point and previews the files it will restore. The same operation restores deleted files and removes files added by the transfer. If any affected file has changed since the transfer, restore stops before touching the reviewed batch.
4. In **Experiment checks**, select a run and choose **Compare check runs…**. Select the baseline. The table shows new, resolved and remaining diagnostics. Its two source buttons open a read-only snapshot at the diagnostic's line from the corresponding run's commit.
5. In **Pinned AI searches**, choose **Repeat pinned search…**, select the working project or an experiment, and send the saved query. The **Change** column shows new, removed and unambiguously relocated matches. In an experiment, the assistant reads that worktree's sources and open buffers.
6. In **Project work report**, choose **Export work report…**. Markdown and optional HTML include the period, daily totals, commit and AI activity, and experiment check outcomes. HTML also includes a daily activity chart. The save dialog lets you include original requests and before/after source excerpts.
