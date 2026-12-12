# AI and experiments tutorial

Open **AI Assistant → AI and experiments tutorial…** on the main toolbar. To send a request, choose a connection in **Tools → AI Assistant → AI Connections…**. Manual experiments, graph comparisons and checks can run locally.

![From request to transfer out of a private branch](../media/ai-experiments-tutorial.svg)

## 1. Choose an AI mode

| Task | Where to start |
| --- | --- |
| Understand a selection or the word at the caret | Right-click the source and open it in the AI assistant. Add your question. |
| Edit several project files | **AI Assistant → Edit project files with AI…**. Review the affected files before applying. |
| Generate files or a project | Choose generation in the project, outside it, or in a new project from the AI toolbar. The review controls whether to save, open and analyze the files. |
| Diagnose a build error | Select a compiler row and choose **Fix compiler errors with AI…**. The request includes nearby output. |
| Search sources | Right-click a search field and choose **Search with AI…**. Project matches can be pinned and repeated against another branch. |
| Try a change in isolation | Use **AI in an experiment…** or **Continue in an AI experiment…** in the project assistant. |

**Enter** inserts a new line in the request. **Ctrl+Enter** sends it. Include a filename or symbol, the expected behavior and a way to verify the result.

## 2. Go from a failing check to a reviewed branch

1. Create a test project with two files. Put the first block in `pricing.py`.

   ```python
   def discount(total):
       return total * 0.9 if total > 100 else total
   ```

   Put the second block in `test_pricing.py`.

   ```python
   from pricing import discount

   def run():
       assert discount(100) == 90
       assert discount(50) == 50

   if __name__ == "__main__":
       run()
   ```

2. Save both files. In the project's build command settings, set `python3 test_pricing.py` and working directory `%p` for **Make** or **Make Custom Target**. On Windows, `py -3 test_pricing.py` also works with the Python launcher installed.
3. Run the check, select the traceback in the compiler output and open **Fix compiler errors with AI…**. In the assistant, click **Continue in an AI experiment…**. Name the branch and review any commands selected to run after it is committed.
4. Send “Fix the boundary in `discount`. A total of 100 should qualify. Keep the existing test.” The assistant applies its generated sources in a new private Git branch based on the saved project snapshot.
5. In **AI experiment review**, read **Request**. Double-click `pricing.py` in **Changed files** to see its diff. **Experiment checks** shows the command, output, status and commit.
6. Choose **Review impact…**. Look for `discount`, its test caller and the related test. Open the location from the report or run a configured check at the compared commit.
7. Choose **Merge experiment…**, review the selected files and resolve marked conflicts. **Transfer to disk** writes the reviewed batch and creates one restore point. To restore it, open **Project → Project experiments… → Restore experiment transfer…**.

![Checks in the native window using a C fixture](../media/ai-experiment-review.jpg)

## 3. Find the first failing revision

1. Create a manual experiment from the corrected version and run `python3 test_pricing.py`. Wait for a recorded passing check.
2. In the experiment file, change `>=` to `>`. Save and click **Commit saved files**. Then change only a comment, save and commit again. Repeat the same check in the same working directory.
3. Select the failing check and choose **Find first failing revision…**. Pick the earlier passing check. Geany replays the check in commit order and stops at the first reproducible failure. The reported commit should be the one that introduced `>`.

The search follows first-parent history for up to 128 commits. A command that cannot start or a missing working folder stops the scan at the unclassified revision.

## 4. Compare relationship graphs

1. In **Project experiments**, select a branch and choose the other in **Compare with**. On one branch, extract the threshold into a variable named `minimum` and the condition into an `eligible` function. Save and commit.
2. Choose **Compare committed graphs…**. Filter by relationship type and select rows to draw them together. The graph shows additions and removals among calls, literal dependencies and writes. The nodes link to the corresponding Git snapshot.
3. In **Review impact**, check the changed definitions, callers and related tests. Results use lexical evidence. Check dynamic dispatch, macros and overloads manually. The configured build and test commands run at the compared commit.

![Changed relationships between two commits in the C fixture](../media/ai-experiment-graph.jpg)

## 5. Reverse one block from an old AI change

1. Ask the assistant to change two independent blocks, apply them and save. An earlier transferred AI edit also works. Make and save a later manual edit nearby.
2. Open **AI Assistant → AI project changes**. Find the request and choose **Reverse selected AI changes…**.
3. Select one file or block. **Preview inverse merge** combines the inverse with the current saved code. Resolve marked conflicts and confirm the transfer to disk.
4. Verify the other AI block and the compatible manual edit are still present. The inverse transfer now has its own restore point in private Git.

[Diagrams, reports and search reference](ai-project-diagrams.md) · [AI connections](ai-connections.md)

![Merge rehearsal](../media/experiment-merge-rehearsal.svg)

## 6. Rehearse a merge before writing it

1. Save your working project changes. Open **Merge experiment…**, select the files and resolve conflicts.
2. Choose **Check rehearsed merge…** and review the command. Geany creates a separate snapshot from saved project files and the selected merge result, then runs the check at that snapshot's commit.
3. Review the outcome and use **Compare rehearsed file**. Repeat the check if the selected files or project sources change before transfer.

## 7. Replay a check or open its failure in GDB

In the check journal, **Repeat saved revision** uses the original committed sources. **Saved check environment** lists the command, working folder, available tool versions, selected variables and changes from the preceding run. Choose which variables to record via **Check environment settings…**. Replay uses currently installed tools and environment values.

Choose **Debug saved check…** from the journal or after finding the first failure. Enter the relative executable path, program arguments and an optional preparation command that builds debug symbols. Arguments and the command are remembered per experiment. Geany checks out the saved revision, starts local GDB and adds a breakpoint at the diagnostic when one can be resolved. Without a diagnostic location it stops at `main`.

## 8. Compare AI variants and exchange an experiment

Choose two to four variants when starting **AI in an experiment…**. The assistant requests independent plans against the same committed snapshot. When checks are enabled, the comparison runs the test command on the baseline and each usable answer. It uses the build command if no test is configured. Double-click the baseline to see its command output, or a variant to review its diff and checks.

In **Project experiments**, choose **Export experiment patch…** and select the first commit. The `.patch` contains the text changes through the tip and per-commit file statistics. On another machine, open a project with a compatible saved base, use **Import experiment patch…**, and run your checks in the resulting branch. The supported limit is 64 commits and 8 MiB of UTF-8 patch text.

[Automatic debugging and benchmark tutorial](automatic-ai-tutorial.md)
