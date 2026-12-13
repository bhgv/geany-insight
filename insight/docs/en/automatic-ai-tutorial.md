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
| Chromium | `dist/index.html` | Console, exceptions, source-mapped frames, breakpoints and steps |

The assistant replays ordered observations on one saved revision. Give programs with variable inputs repeatable arguments and tests.

## Swift and Node in automatic and semi-automatic mode

For a standalone Swift file, select **Swift (LLDB)** and enter `App.swift`. Geany compiles it with `swiftc -g`. For a Swift package, enter a command such as `swift build -c debug` and an executable such as `.build/debug/App`. Use `lldb-dap` from the same Swift toolchain. The `GEANY_INSIGHT_SWIFTC` and `GEANY_INSIGHT_LLDB_DAP` variables can point to the tools explicitly.

Use Node.js 22 or later for JavaScript and TypeScript debugging. Node.js 22.6+ can run TypeScript directly when the language features only need types removed. For TSX, `tsconfig.json` settings or TypeScript syntax requiring compilation, use your build with local source maps and select the emitted `dist/app.js`. Set breakpoints in the original `src/app.ts`. Set `GEANY_INSIGHT_NODE` to choose a different Node executable.

- In **Automatic** mode, choose the debugger and entry in the run dialog. The assistant uses observations alongside build and test output. **Open manual debugger** during a pause opens the same saved commit with the same launch recipe.
- In **Semi-automatic** mode, choose **Debug Swift / JS / TS / Web…** in the project console, the AI experiment review or its saved checks. Set the source file and breakpoint line. Use a zero line to continue the observation sequence on that commit. **Send output to AI…** opens the assistant with the debugger log and the sources at that commit.

[More AI and experiment exercises](ai-experiments-tutorial.md)

## Fix a SwiftPM crash

Create a Geany project in an empty folder and save the following three project files.

`Package.swift`

```swift
// swift-tools-version: 5.9
import PackageDescription

let package = Package(name: "Demo", targets: [.executableTarget(name: "Demo")])
```

`Sources/Demo/main.swift`

```swift
print("Item count: \(itemCount(["a", "b"]))")
```

`Sources/Demo/Count.swift`

```swift
func itemCount(_ items: [String]) -> Int {
    let count = items.count - 1
    precondition(count == items.count, "Wrong item count")
    return count
}
```

1. Open `Count.swift`, select **Automatic** in the assistant and ask “Find the crash in LLDB. Inspect count before the precondition and fix the calculation while preserving the precondition.”
2. Select **Swift (LLDB)** with `swift build` and `.build/debug/Demo`. Leave the test command empty for this exercise. The original executable stops at the failure. The repaired executable prints `Item count: 2`.
3. Compare the original and repaired trials. Use **Open recorded source** for the failure location. From **Review AI changes**, open the manual debugger with source `Sources/Demo/Count.swift`, line 3. After the observation, **Send output to AI…** opens a follow-up on the same saved revision.

## Compare two TypeScript fixes by tests and timing

Use Node.js 24 and create a project with these four files. The example uses built-in Node modules.

`package.json`

```json
{
  "type": "module",
  "scripts": {
    "test": "node --test score.test.ts",
    "bench": "node bench.ts"
  }
}
```

`score.ts`

```typescript
export function unique(items: number[]): number[] {
    const seen: number[] = [];
    for (const item of items) {
        if (!seen.includes(item)) {
            seen.push(item);
        }
    }
    return seen;
}
```

`score.test.ts`

```typescript
import assert from "node:assert/strict";
import { test } from "node:test";
import { unique } from "./score.ts";

test("deduplicate in input order", () => {
    assert.deepEqual(unique([3, 1, 3, 2, 1]), [3, 1, 2]);
    assert.deepEqual(unique([]), []);
});
```

`bench.ts`

```typescript
import { unique } from "./score.ts";

const values = Array.from({ length: 60_000 }, (_, i) => (i * 13) % 20_000);
for (let run = 0; run < 3; run++) {
    if (unique(values).length !== 20_000) {
        throw new Error("Wrong count of unique values");
    }
}
```

1. Open `score.ts` and ask the automatic assistant “Try two implementations that speed up unique. Keep input order and preserve the tests and workload.” Choose **TypeScript (Node.js)**, two attempts, `npm run bench` as the benchmark command and profiling. Geany suggests a test command from `package.json`. You can leave the debugger entry empty for this run.
2. Select the second attempt, open **Compare automatic trials** and choose the first attempt. Compare test outcomes, five timing samples and hotspots. The percentage is shown when the revisions were measured as a pair. Node CPU weights show shares of samples within project code.
3. Select `score.ts` and choose **Show source diff**. Use **Continue from first** to explore the first approach further. Both original attempts remain in the experiment history.

![Paired measurements and saved revisions](../media/automatic-trial-comparison.svg)

## Run browser JavaScript or TypeScript

Choose **JavaScript / TypeScript (Chromium)** and enter the project's HTML path, for example `dist/index.html`. If it needs compiling, enter the build command and enable source maps in the compiler. Chromium uses a separate profile while Geany serves the HTML directory through a temporary local address. The browser mode works with the HTML and static assets in that directory. A TypeScript breakpoint can use the original `src/app.ts` file from the map.

Optionally enter the post-load observation time in milliseconds as the program argument, for example `1500`. Console messages, uncaught exceptions and load errors go to the trial log. **Open recorded source** opens the mapped line from the checked commit. In semi-automatic mode you can add breakpoints and steps, then send the output to the assistant. Set `GEANY_INSIGHT_CHROMIUM` to choose a browser binary.

## Record a form failure, ask AI to fix it, and replay both revisions

Create a project with these two files and use a Chromium or Chrome executable that can open a window. Set `GEANY_INSIGHT_CHROMIUM` to choose it explicitly if needed.

`index.html`

```html
<!doctype html>
<title>Form demo</title>
<form id="signup">
  <label>Name <input id="name" required></label>
  <button id="submit">Submit</button>
</form>
<p id="result"></p>
<script src="form.js"></script>
```

`form.js`

```javascript
document.querySelector("#signup").addEventListener("submit", (event) => {
    event.preventDefault();
    const name = document.querySelector("#wrong-name").value.trim();
    document.querySelector("#result").textContent = "Hello, " + name;
});
```

1. From **Debug Swift / JS / TS / Web…**, select Chromium and `index.html`. Click **Record browser scenario…** and choose where to save `signup.json`.
2. In the new window, enter the sample name `Ada`, submit the form and click **Geany · Finish recording**. The recorder captures actions on supported fields, buttons, links and lists in the main page. It skips passwords, hidden fields and controls marked with `data-insight-private`. Use sample data for recording and sharing.
3. Open `signup.json` and add `{"action":"text","selector":"#result","value":"Hello, Ada"}` at the end of `steps`. A suite can have up to eight named cases. Set `repeat` on a case to collect up to five samples in clean browser profiles.
4. In automatic mode, ask “Reproduce the failed form submission, fix it, and preserve the greeting.” Select Chromium with `index.html` and arguments `200 --scenario "/absolute/path/signup.json"`. Geany freezes the scenario so the original and candidates use the same test.
5. In **Compare automatic trials**, compare the outcomes and action times. The exception points to the submit step, and **Open recorded source** opens the line from the selected commit. Startup and the final observation window are excluded from action timing.

![One form recording replayed against two revisions](../media/browser-scenario-replay.svg)

### Replay with a development server

For Vite, use `package.json` as the entry and the package folder as the working directory. Supply `--dev "npm run dev -- --host 127.0.0.1 --port {port} --strictPort" --route /signup`. Keep the server in the foreground on the assigned loopback port. Geany also sets `HOST`, `PORT` and `GEANY_INSIGHT_WEB_PORT`. Add dependency preparation to the build command where needed. Source navigation works with local or inline source maps.

### Run a command matrix and assemble trial fragments

Enter `@path-to-file.json` as the test command to compare named commands for any language. The following file illustrates one normal case and one edge case.

```json
{
  "version": 1,
  "cases": [
    {"name": "Normal input", "argv": ["node", "--test", "normal.test.ts"], "repeat": 3},
    {"name": "Empty input", "argv": ["node", "--test", "empty.test.ts"]}
  ]
}
```

Open **Assemble trial fragments…** in the report. Preview and select text hunks from saved attempts. Overlaps are reported against the common baseline. **Build and check variant** creates a separate Git branch and reruns the saved build, tests and scenarios. After a successful check, **Review and transfer…** opens the normal review for an explicit transfer to the project.

## Find which change broke a form and verify a repair in a separate branch

Use the form and saved scenario from the previous exercise.

1. Change `#wrong-name` to `#name` and save a working revision. Run the scenario and save a harmless follow-up, such as a CSS change.
2. Restore the broken selector and save it, then save another unrelated edit. You now have a known good revision, the first failure and a later failing revision.
3. Open an automatic report that uses the same scenario. Choose **Find the first bad commit…**, select the good and later failing revisions, choose **Debugger**, and keep three checks per revision. Geany validates the endpoints and runs `git bisect` in a separate worktree along the bad revision's first-parent history.
4. Compare the repeated outcomes in the journal. Inconsistent or untestable revisions are skipped. The result remains unresolved when there is no unique reproducible first failure. For a unique match, open its source location and first-parent diff.
5. Choose **Fix in a new AI experiment…** and send the request. The repair inherits the frozen scenario and starts on a branch at the identified commit. Review its output and diff before transferring changes.

![Regression search and its repair branch](../media/automatic-regression-search.svg)

### Run rules and environment matrices

Set **AI rules file (optional)** to a local INI file. `allow` and `protect` take semicolon-separated glob lists. Protection takes precedence. Use `inputs` for exact paths to benchmark inputs. These files are protected and their snapshots are included in run comparisons. `require` accepts configured stages from `build`, `debug` and `test`. Set `minimum-gain` from 1 to 99 when a benchmark command is configured.

```ini
[rules]
allow=form.js;src/*;
protect=src/fixtures/*;
require=debug;
```

A JSON `@file` command matrix can give each case an `env` object, a `prepare` argv array and a `version` argv array. For Node 22 and 24, specify the matching executable in each case's `argv` and `version`. Preparation and version probes run before timed repetitions. The matrix report records tool version output and omits the environment values themselves.

**Saved AI runs…** compares independent runs by median time, recorded peak heap, frozen inputs and tool/environment records. It labels different conditions explicitly. After interruption, open the report and choose **Resume saved checkpoint**, then send the stored request. Finished trials remain in the report. An already committed candidate can repeat its unfinished check without asking the model for another patch.

## Isolate the edit that broke the form, reduce the repair and rehearse its transfer

Continue the previous exercise. In the commit that restores the broken selector, make an unrelated edit elsewhere in the source. Add an optional action to the recorded form, such as filling a field the submit handler ignores.

1. From the automatic run report, select **Investigate saved revisions…**, then **Reduce browser scenario**. Choose the working and failing commits. For a suite, enter the exact name of the case. Geany tries removing groups of actions and keeps a plan that passes on the working commit and reproduces the same failure on the bad one. Use **Save reduced scenario** to export it as JSON.
2. Find the first failing commit with `git bisect`. Open **Investigate saved revisions…** in the result. **Isolate regression fragments** starts with the first parent, the culprit and the same check. If the failure requires a combination of edits, the journal retains the group that reproduced it. Geany saves that variant as a separate experiment branch.
3. Create a repair using **Fix in a new AI experiment…**. Select the successful trial and run **Reduce repair patch**. Each retained variant reruns the configured checks. Use **Compare investigation result** to see what was removed. The experiment list keeps the full and reduced variants.
4. Select **Rehearse this repair…**. Save any newer project edits you want included first. Geany applies the repair to a clean copy of the latest saved internal project revision and replays the saved scenario and the other configured checks. Review Git diagnostics if there is a conflict. After a successful rehearsal, choose **Transfer rehearsed changes**. Rehearse again if the saved project or target file changed in the meantime.
5. Choose **Measure intermittent failures** and increase the repetition count when the failure comes and goes. The report lists each revision’s outcomes, unavailable runs, actual Chromium version and matrix tool versions when present. Run order reverses in each successive pair. Find the journal again under **Investigation history**.

![From a broken form to a rehearsed transfer](../media/automatic-regression-investigation.svg)

A reduction checks up to 40 candidate sets per run and handles up to 60 actions or fragments. The result is a verified subset within that budget. File additions, deletions, mode changes and binary changes are treated as whole units. A rehearsed transfer supports up to 128 UTF-8 files of 1 MiB each.

## Fix double submission and verify normal submission and retry after an error

Use the [complete form, local server and scenario suite](../ru/automatic-ai-tutorial.md#исправить-двойную-отправку-формы-и-доказать-что-обычная-отправка-и-повтор-после-ошибки) from the Russian exercise. Select Chromium and `index.html` with `750 --dev 'node server.cjs' --scenario forms.json --coverage`.

1. Confirm that a single click submits once, a double click reproduces two `POST /save` requests, and a server error permits retry. The suite checks request counts, DOM element counts and retained field values. `allowHttp` permits an exact same-origin route and status code during the intended failure case.
2. Ask automatic AI to prevent concurrent submissions while allowing retry after a response or failed request. In the repaired branch, rerun the entire saved suite.
3. Open **Investigate saved revisions… → Compare browser scenario variants** and select the normal-submit case. Compare the full case and variations with empty, whitespace and long values, double submission and network latency. Export the suite if a variation needs different expected results, such as zero requests for empty input.
4. Inspect the cases that executed changed browser functions and open their committed source. **Review impact…** opens the static callers, dependencies and related test files. Observed coverage reports executed named browser functions and uses available source maps.
5. Open **Checks and trade-offs** to compare saved branches by checks, median time, peak heap and changed lines. Time and memory are available when the run collected them. Choose limits and pin checks for a branch. Save an affected file and confirm the offered background rerun. Its report shows changes since the last successful check.

![Form assertions, source evidence and the next saved edit](../media/automatic-form-assurance.svg)

## Submit from two tabs, trace the duplicate and verify there is one database row

Copy the [browser end-to-end example](../../examples/browser-e2e) into a project. Its local development server uses Node.js 24 and the private SQLite fixture provided by the runner. In Geany, choose Chromium, `index.html`, and `750 --dev 'node server.cjs' --scenario experiment.json` with a 45-second timeout.

1. Run the original version. Two tabs submit the same order key and the browser observes two requests. The API and database checks fail because the final state contains two copies of that key. The seeded row survives each run, and the fixture starts fresh for every case and repeat.
2. In **Checks and trade-offs → End-to-end trace**, select a POST and choose **Follow request**. The report links its request ID to the server handler and its SQLite write. Open the source of a server event from the report.
3. Repair the server in a separate branch. Add `CREATE UNIQUE INDEX one_entry ON entries (key)` at initialization and change the insertion to `INSERT INTO entries (key) VALUES (?) ON CONFLICT(key) DO NOTHING`. Rerun the same plan. Both the parallel submission and reload-and-retry cases should leave the seed and one order row. The rejected-key case checks that a 422 response leaves the original seed alone.
4. Use this same command in a fresh CI checkout. Archive the TSV even if the assertions fail. From Geany’s AI toolbar, use **Open end-to-end report…**. The CI report shows the revision and links to current project files; reports from saved editor trials open their committed snapshots.

```sh
python3 insight/tools/ai_browser_experiment.py \
  --root insight/examples/browser-e2e --entry index.html \
  --dev 'node server.cjs' --scenario insight/examples/browser-e2e/experiment.json \
  --timeout 45 --report form-e2e.tsv
```

Configure `GEANY_INSIGHT_CHROMIUM` if needed and pass `--build` for projects that require a build command. The sample exits with `1` before the repair and `0` after it. Use a new filename for each report.

![Two browser tabs, request correlation and the final SQLite state](../media/browser-e2e-trace.svg)

Use `GEANY_EXPERIMENT_DB` for the private database and `GEANY_EXPERIMENT_TRACE` for structured JSONL from your server. Propagate the incoming `X-Request-Id` in `handler`, `log`, and `database` events. Include project-relative `source` and `line` for navigation. The plan supports up to four tabs, parallel groups across different tabs, reloads and bounded waits. SQLite expectations are unordered row sets with multiplicity. API checks use exact same-origin GET paths, optional expected JSON and an explicit before phase when needed. Use fixture data in report samples.

## Commit an order, lose the response, and prove that retry returns the same order without duplicates

Copy the [browser recovery example](../../examples/browser-recovery) into a project and use Chromium with `index.html`, a 45-second timeout and `750 --dev 'node server.cjs' --scenario sqlite-recovery.json`. The sample server uses Node.js 24.

1. The original handler produces a duplicate when the app is stopped after commit or just before its response. The before-write checkpoint leaves only the original seed row until retry. Inspect these transitions in **Checks and trade-offs → End-to-end trace**, including the **Elapsed (ms)** column and the links to the handler.
2. Inside SQLite's `BEGIN IMMEDIATE`, look up the order by its key. Commit and return its stored ID if it exists. Insert a new order and one outbox row together for a new key. Rerun the same cases. Retry should return `#2` and leave one order for that key and one outbox row.
3. Run `postgres-recovery.json` with `initdb`, `postgres` and `psql` available in `PATH` or `GEANY_INSIGHT_POSTGRES_BIN`. The experiment starts a password-authenticated temporary PostgreSQL cluster on loopback, applies the old fixture and `postgres-upgrade.sql`, verifies the legacy row and repeats the after-commit interruption. `GEANY_EXPERIMENT_PG_DSN` points the app to this private instance.
4. Run the same JSON in CI with `ai_browser_experiment.py` and open its TSV in Geany. A report links migration and fault events to their source files.

![Timeline from commit through interrupted response and retry](../media/browser-recovery-timeline.svg)

To instrument your own application, acknowledge the matching test-only `x-geany-experiment-fault` token at `GEANY_EXPERIMENT_FAULT_POINT`. Atomically write `{token, point, requestId, source, line}` into `GEANY_EXPERIMENT_FAULT_DIR/reached.json` and suspend that request. The runner stops only its owned server and restarts it with the same database. `restart-at-fault` goes after the browser action that triggers the chosen request. The `recovered` API and database checks run before the browser retries. Each plain-SQL setup or migration file is transactional and supports up to 12 KiB.

## Stop the worker after delivery and prove that retry applies the notification once

Copy [browser-delivery](../../examples/browser-delivery) into a project. With Node.js 24, select Chromium, `index.html`, a 45-second timeout and `750 --dev 'node server-v1.cjs' --scenario delivery.json`.

1. Run the original receiver. It accepts a notification, then Geany stops the worker at `after-send` before the durable sent marker. On restart, the scenario advances the virtual clock through the lease deadline. The old receiver applies two effects for one notification.
2. Inspect **End-to-end trace**. Follow the original request across `WORKER`, `RECEIVER`, `FAULT`, and restart events. `CLOCK` shows virtual changes, while **Elapsed (ms)** describes the real execution timeline.
3. Give `effects.id` a primary key in `receiver.cjs` and use `INSERT INTO effects VALUES (?, ?) ON CONFLICT(id) DO NOTHING`. Keep the attempt journal and effect in one transaction. Retry should produce two accepted attempts, one effect and one `sent` job.
4. Review the retry-limit case. An unavailable receiver produces attempts at virtual times 0, 1 and 3 seconds. No fourth attempt occurs after the job is marked failed. In the mixed-version case, the v1 server submits before and after the migration, while the v2 worker processes both v1 payloads.

![Receiver acknowledgement, worker interruption, lease deadline and one effect](../media/browser-delivery-timeline.svg)

Configure owned component `command` arrays under `experiment.delivery` with optional `version` and a project-relative `directory`. A case can override `receiver`, `worker`, and `server`, and defer migration with `migrateAt: "worker-start"`. Use `start-worker`, `restart-worker-at-fault`, `advance-clock` and `await-delivery`. A `delivery:name` checkpoint can check SQLite and the receiver API with `target: "receiver"`. The clock file contains `{nowMs}`; workers acknowledge a drained tick by writing `{generation, nowMs}` atomically to the configured tick file. The tutorial uses the same portable CLI and TSV report as the previous exercise.

## Resume an expired worker and prove it cannot overwrite the other worker's result

Open `races.json` from [browser-delivery](../../examples/browser-delivery) in the Chromium recipe with `index.html`, up to 65 seconds and `750 --dev 'node server-v1.cjs' --scenario races.json`. The fixture receiver rejects the first transport attempt and applies one effect on the second.

1. Geany pauses the first worker before its result update, advances the virtual clock past its lease, and starts the second owner. The three named schedules resume the first worker before the second claim, during the second attempt, and after the second result. The decision journal detects an accepted stale update even when the final queue state later recovers.
2. Repair `race-worker.cjs` so its update succeeds only for the current attempt token in state `sending` with an unexpired lease. Verify the affected row count. The first worker's late retry decision must be rejected, the second marks the job sent, and the receiver applies one effect.
3. From the failing **End-to-end trace**, choose **Save race replay…**, or pass `--reduced-scenario race-replay.json` to the CLI. The generated plan replays one order. Reduction retains the scheduling actions and verifies the same failed invariant and the same observed holds and resumes in fresh fixtures.

![Lease expiry and a late result from the old worker](../media/browser-race-timeline.svg)

`start-race-worker`, `hold-worker`, and `resume-worker` address `first` and `second`. Each worker writes its point and generation atomically to `GEANY_EXPERIMENT_RACE_HELD` and waits for the matching release in `GEANY_EXPERIMENT_RACE_RESUME`. `raceOrders` expands up to six named sequences at `race-slot`. Use `invariant: "after"` or a named delivery checkpoint and a `raceReduction` budget from zero to eight replays.

## Generated lease schedules, lost replies and verified combinations

Open **AI Assistant → Experiment practice labs** and copy the browser-delivery exercise into a fresh folder. Run `race-matrix.json` or `transport.json` with `index.html` and `--dev 'node server-v1.cjs'`. The first experiment generates up to six schedules from `raceMatrix.groups` and their `after` dependencies. It also checks a successful lease renewal and rejection after expiry. The second injects loss of a reply after the receiver writes, verifies a producer upgrade and rollback, and requeues a failed job after retry exhaustion.

`observe-delivery` records an immediate API or database invariant. Give it optional `source` and `line` for source navigation. `resume-worker` can set `waitForResult` to synchronize on the worker's durable result. Use `reducible: true` for a clock advance that may be removable. Select a case and repetition and click a timeline event to select its row. Open the source, save the case as JSON, or send the visible rows to an editable AI investigation.

![From a failed invariant to compared evidence](../media/experiment-evidence-flow.svg)

Store the project's automatic rules in `.geany-insight-ai.ini`. `commands` lists the exact configured build, test and benchmark command strings. `max-seconds` and `max-attempts` cap the recipe, while `independent-candidates=true` generates each proposal from the original saved revision. Java, Python, Lua, Bash and ash also appear in the saved experiment debugger. Java uses JDI, Python uses its tracing adapter and ash can use BusyBox.

Use `ai_experiment_workflow.py run --base BASE --candidate FIX --recipe checks.json --out report.json --history runs` to run a repository recipe in Git worktrees. It can select checks from changed paths and observed coverage, alternate warm benchmarks, report percentiles and run a temporary mutation with `--mutation`. Use `combine` with `--take REV:PATH`, `--patch` and `--branch` to verify selected changes together. For a Geany private `history.git`, use `--subdir files` and `--register NAME` to add the verified branch to the experiment catalogue. The project's work report exports Markdown and HTML for a selected period.

Use `ai_experiment_evidence.py compare BEFORE AFTER` for the first divergence, `extract REPORT` for the saved case, `coverage RECIPE REPORT` to seed observed paths, and `--format html history RUNS` to summarize failures by revision and recipe. Each command supports `--out FILE` before the command.
