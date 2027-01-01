---
name: platform-catchup
description: >-
  Processes the backlog of `fleet:needs-<host>-smoke` PRs on the current host
  (Linux, macOS, or native Windows — the primary validation host): builds the
  engine demo cohort against `origin/master`, runs each demo with
  `--auto-screenshot`, and on green batch-swaps `fleet:needs-<host>-smoke` →
  `fleet:verified-<host>` on every eligible merged PR; on a build break or a
  per-demo crash it fix-forwards the offender and holds the labels on PRs that
  touch the implicated paths. Use when the human says "platform-catchup",
  "catch up smoke tests", or "catch up Windows builds", or as the dispatched
  `platform-catchup` role's one run per boot; nothing else starts it.
---

# platform-catchup

Builds the demo cohort on `origin/master`, runs it, sweeps the smoke labels on
green, fixes forward on red. Label semantics:
[`docs/agents/FLEET-CROSS-HOST-SMOKE.md`](../../../docs/agents/FLEET-CROSS-HOST-SMOKE.md)
§"Labels at a glance". This skill is the batch path that clears them when no
smoke worker is online for the host.

## When

- The human cues `/platform-catchup`, "catch up on smoke tests", "process the
  smoke backlog", or "verify <host> builds the recent PRs".
- A role banner counted ≥ 5 `fleet:needs-<host>-smoke` PRs and the human
  chooses to spend the wall-time.
- The dispatched `platform-catchup` role runs it once per boot
  ([`role-platform-catchup.md`](../../commands/role-platform-catchup.md)).

Skip when the working tree is dirty, or the marker (step 2) matches
`origin/master`, the engine's too where step 2 asks, and zero PRs are in scope.

## Preconditions

1. `git status --porcelain` is empty; otherwise print
   `platform-catchup: working tree dirty — commit, stash, or discard before invoking`
   and exit.
2. `fleet-build` / `fleet-run` on PATH (`fleet-help` for diagnostics; if
   absent, point at `scripts/fleet/install.sh`). `fleet-build` auto-configures;
   never run `cmake --preset`
   ([`CLAUDE-BASELINE.md`](../../../docs/agents/CLAUDE-BASELINE.md) §"Hard
   rules for autonomous fleet roles").
3. A display. If the first run logs `GLFW: failed to create window`, downgrade
   to build-only smoke: sweep only build-clean PRs and flag the missing display
   in the report.
4. `timeout` on PATH. macOS: `brew install coreutils` and put
   `/opt/homebrew/opt/coreutils/libexec/gnubin` ahead of `/usr/bin` (or alias
   `gtimeout` as `timeout`).
5. Bash tool usage per [`CLAUDE-BASELINE.md`](../../../docs/agents/CLAUDE-BASELINE.md)
   §"Bash tool rules" — single commands, no `cd &&`, pipes only to parse
   wrapper output.

## Per-repo configuration

| Repo | Build cohort |
|---|---|
| `jakildev/IrredenEngine` | every `add_executable(...)` across `creations/demos/*/CMakeLists.txt` plus the `lighting/` and `z_yaw_rotation/` `foreach` lists and the `irreden_lua_creation(...)` targets (~51 targets). `ir-run --targets --plan` is incomplete on some hosts — grep the CMakeLists. |
| `jakildev/irreden` | `IRGame` |

Unknown repo → print
`platform-catchup: no smoke-target config for <repo>; add a mapping to .claude/skills/platform-catchup/SKILL.md`
and exit.

Built but not run-gated:

- `IRMetalClearTest` — Metal only; never built on Linux / Windows.
- `DemoMidiDevice` — needs a USB MIDI controller.

Run-gated on an exit-code contract, not a screenshot. Neither services a
capture flag, and `--auto-screenshot` fails such a target at once
(`engine/video/CLAUDE.md`), so each runs with its own invocation and the
no-shots bucket below does not apply:

- `IRRepositionStress` — `fleet-run --timeout 120 IRRepositionStress`. It
  runs a 3600-tick horizon, about 60 s, before exiting; at the 30 s smoke
  budget it is always `ALIVE-TIMEOUT`. Pass = `ir-run: RESULT=CLEAN exit=0`
  plus its own `[reposition_stress] PASSED <N> ticks clean` line.
- `IRRunVerdict` — `fleet-run --timeout 120 IRRunVerdict --verdict-case pass`.
  It ends on its own Lua verdict. Pass = `ir-run: RESULT=CLEAN exit=0` plus
  `[run-verdict] PASS`.

Run with its own warmup; every step 6 criterion still applies:

- `IRLuaSteering` — `--auto-screenshot 150`, the `warmup` in its
  `test/references/manifest.json`, in place of `--auto-screenshot 30`. At 30
  frames no agent has arrived, so it exits 1 with
  `[run-verdict] FAIL reason=unresolved check: arrivals`.

A single-target smoke (`IRShapeDebug` alone) is not a catch-up: a broken
include chain surfaces only in the demos that include it.

## Native Windows delta (host-tag `windows-x86_64`)

Windows is the primary validation host; Linux validation is minimal and
macOS/Metal is the parity backend. Wrappers, the mingw64 PATH fix, and gdb:
[`docs/agents/BUILD.md`](../../../docs/agents/BUILD.md) §"`ir-build` /
`ir-run`", §"Windows-native build", §"Debugging under gdb". Windows has a real
desktop (no build-only downgrade) and MSYS2 ships `/usr/bin/timeout`.

- Every `gh pr list` passes `--limit 500`; the default is 30 and under-counts
  the backlog.
- Building a named target skips `cmake_check_build_system`: after a
  `CMakeLists.txt` edit, reconfigure first
  (`cmd.exe /c "set PATH=C:\msys64\mingw64\bin;%PATH% && cmake <build-dir>"`)
  or build without a single-target filter.
- Shaders are bundled per demo: a `.glsl` edit reaches a demo only after its
  `*Assets` target re-copies it — rebuild the cohort before re-running.
- `fleet-run-targets` mis-scopes `/c/...` vs `C:/...` paths on Windows —
  derive the cohort from the CMakeLists instead.
- A trailing `; echo …` masks a wrapper's exit code — make the command you
  gate on the last one, or scan the log.
- The fleet's own smokes share the gpu lock with the run pass, and a
  reviewer or worker run can hold it for minutes. Take the lock **once** for
  each batch of the run phase: its steps 6 and 6b items run as one child of
  `IR_QUEUE_TIMEOUT=1800 ir-acquire gpu --`, with `IR_RUN_GL_EXCLUSIVE=0`
  exported inside it, so a batch queues a single time and no other pane's
  launch lands between two of its targets. Every nested `fleet-run` sees the
  ancestor's hold (`ir_inherited_lock_covers`) and runs inside it instead of
  queueing on it. Prose claiming a phase-wide lock across separate tool calls
  is not a hold.
- No outer coreutils `timeout` around a native-Windows `fleet-run`. A
  watchdog that kills `ir-run` while the engine child is parked inside the
  driver leaves a live GL context behind, and the next target launches
  beside it. `fleet-run --timeout <budget>` owns termination
  (`RESULT=ALIVE-TIMEOUT`, child waited for); never advance to the next
  target until the active `fleet-run` has returned. Keep the 30 s budget,
  one 300 s retry for `ALIVE-TIMEOUT`, and the one re-run for `HOST-CLOSED`.
- A background command is killed at its `timeout` (7200000 ms at most), and
  no job is left to wait on. The run phase is therefore a series of bounded
  batches, each launched with `timeout: 7200000` under its own gpu hold and
  resumed from a run state pinned to the fetched master commit:
  [`procedures/run-state.md`](procedures/run-state.md). Never start a batch
  while one is running.
- `RESULT=CRASH exe=<name> exit=127 signal=none` is graded as a crash, like
  every other CRASH. A Not Responding window that someone closed while the
  demo was inside a driver compile is reported by `ir-run` as
  `RESULT=HOST-CLOSED exe=<name> exit=<rc> event=Application-Hang/1002 at=<t>`,
  proven by an Application Hang event for that exact process. HOST-CLOSED
  is the only result the pass retries: re-run that demo once; a second
  HOST-CLOSED leaves no verdict, bucketed apart from crash and pass. Never
  reclassify a CRASH from raw event-log messages: a same-second 1002 entry
  carries no process identity, so it can mask a real fault. Nobody at the
  desk should close a demo window during the pass.
- The NVIDIA GL shader cache is keyed per application executable, so every
  demo pays its own cold links on its first run and a second copy of the
  same demo in another worktree pays them again. On a tree with a slow
  kernel a first run can exceed the smoke budget for that reason alone:
  retry an `ALIVE-TIMEOUT` once at 300 s before calling it a hang.
- When `gh pr list` returns `GraphQL: API rate limit already exceeded`, the
  backlog is still readable through REST:
  `gh api --paginate "repos/<repo>/issues?labels=fleet:needs-windows-smoke&state=closed&per_page=100" --jq '.[] | select(.pull_request != null and .pull_request.merged_at != null) | .number'`,
  and the sweep can swap labels through
  `gh api -X POST repos/<repo>/issues/<N>/labels -f "labels[]=fleet:verified-windows"`
  and `gh api -X DELETE repos/<repo>/issues/<N>/labels/fleet:needs-windows-smoke`.
- SIGSEGV (exit 139) backtrace:
  `cmd.exe /c "set PATH=C:\msys64\mingw64\bin;%PATH% && cd /d <exe-dir> && gdb --batch -ex run -ex bt -ex quit --args <exe>.exe --auto-screenshot 5"`
- The native GL driver enforces rules lenient Linux/macOS drivers tolerate (a
  uniform block shared by name across stages must be member-identical;
  out-of-bounds `std::span` reads and GL calls during static destruction fault
  here first). A clean Linux build is not evidence the program links on
  Windows; a Windows run crash is an engine bug to root-cause under gdb, not a
  flaky demo.
- Optional perf row (step 9): on a host with a `perf-baseline` entry for its
  slug (`ir-host-probe --slug`; `git ls-tree origin/perf-baseline
  docs/perf/baseline_latest/`), run `ir-perf-grid --label catchup` on the
  built master and report `check_regression.py`'s verdict as `perf:`. It is
  informational and never gates the sweep. The matrix takes about 220 s on the ship
  host, and its readings are only meaningful with the fleet down and the
  desktop idle (`scripts/perf/README.md` § Exclusivity). A live fleet
  spreads same-SHA runs 10–43% per cell.

## Flow

### 1. Detect host + repo

`uname -s -m` →

| `uname` | marker / log host-tag | label host-tag |
|---|---|---|
| `Linux x86_64` | `linux-x86_64` | `linux` |
| `Darwin x86_64` | `macos-x86_64` | `macos` |
| `Darwin arm64` | `macos-arm64` | `macos` |
| `MINGW*` / `MSYS*` | `windows-x86_64` | `windows` |

Labels use the short tag (`fleet:needs-windows-smoke`, `fleet:verified-linux`);
marker and log paths use the arch-qualified tag. One substitution for both
sweeps the wrong label or splits the marker.

`gh repo view --json nameWithOwner --jq .nameWithOwner` → cohort from the table above.

### 2. Read marker and run state; short-circuit if up to date

Marker: `~/.fleet/platform-catchup/<repo-basename>-<host-tag>.json`, shared by
every worktree of the repo on the host:

```json
{
  "last_verified_commit": "<oid>",
  "engine_commit": "<oid>",
  "last_run_at": "<ISO8601>",
  "last_outcome": "green" | "red" | "partial",
  "held_prs": [<numbers>],
  "skipped_targets": [<names>]
}
```

`fleet-catchup-state show --repo <repo-basename> --host-tag <host-tag>` prints
each unfinished run. Step 4 resumes it first, whoever owns it.

If no run is unfinished, `last_verified_commit == git rev-parse origin/master`
AND
`gh pr list --label "fleet:needs-<label-host-tag>-smoke" --state all --json number --jq length --limit 500`
is `0`, print
`platform-catchup: marker matches origin/master, no labeled PRs in scope; nothing to do`
and exit. A repo that builds on the engine (every repo in the table but the
engine) exits here only when `engine_commit` equals the engine's
`origin/master`; an absent one does not. Every marker write for such a repo
sets it to the `engine=` that step 4's `start` prints.

### 3. Read backlog

```bash
gh pr list --repo <repo> --label "fleet:needs-<label-host-tag>-smoke" \
  --state all --json number,title,state,mergedAt,mergeCommit,labels,headRefName \
  --limit 500 > ~/.fleet/platform-catchup/<host-tag>-backlog.json
```

Drop CLOSED PRs (not on master). MERGED = the swap set; OPEN = not actionable
here (head is not on master) — note in the report, exclude from the sweep.
Skip any PR labeled `fleet:wip`, `human:wip`, or `fleet:needs-fix`; its
smoke label is stale or misapplied.

### 4. Verify tree clean + fetch

```bash
git status --porcelain
git fetch origin --quiet
```

Dirty tree → abort per Preconditions. Fetch failure → print and exit; never
run against a stale `origin/master`.

Call `fleet-catchup-state start` with the fetched `git rev-parse origin/master`
and the step 6 and 6b work list ([`procedures/run-state.md`](procedures/run-state.md)
§ Start or resume), then `git checkout --detach` the `master=` it prints. Steps
5 to 9 key every path on that commit. `result=done` goes straight to step 7.
For a repo that builds on the engine, also pass `--engine`: the `HEAD` of the
engine tree the build uses.

### 5. Aggregate build pass

`<log-dir>` = `~/.fleet/platform-catchup/logs/<host-tag>/<sha12>/` (`mkdir -p`
first; `<sha12>` from the run's commit, `<sha12>-<engine12>` for a run with an
engine commit); steps 5, 6, and 8d write there.
`fleet-catchup-state record` stores each result of steps 5, 6 and 6b.

```bash
fleet-build --target <target-list> -- -k > <log-dir>/build-all.log 2>&1
```

`-- -k` keeps going past the first failure so every regression surfaces in one
run. Scan for `error:`, `FAILED`, `gmake.*Error`; map each failed target to its
source file and message. Failed targets are skipped in step 6; the rest proceed.

Start step 6 only after the build exits. A multi-target build deletes and
re-copies each shared `shaders/` directory several times, so a demo launched
during it can abort on a missing shader.

### 6. Aggregate run pass

Per built target:

```bash
timeout --kill-after=10 <hard-budget> \
  fleet-run --timeout <budget> <target> --auto-screenshot 30 \
  > <log-dir>/<target>.log 2>&1
```

`fleet-run --timeout` precedes the exe name — `ir-run` stops option parsing at
the first positional and passes the rest to the demo. The bash `timeout` is the
backstop for a hang: a target that never arms `--auto-screenshot` exits at once
with an error. The exit-code-contract targets of §"Per-repo configuration" run
with their own invocation in place of this form, here and on `windows-x86_64`. `<budget>` =
30 s (lighting demos and `IRLuaPerfGrid` legitimately run 13–25 s);
`<hard-budget>` = `<budget> + 15` = 45 s.

On `windows-x86_64` there is no outer `timeout`, and steps 6 and 6b run as
bounded batches, each one background command under its own gpu hold
([`procedures/run-state.md`](procedures/run-state.md) § Bounded batches):

```bash
IR_QUEUE_TIMEOUT=1800 ir-acquire gpu -- bash <run-phase.sh> <state> <owner>
```

Per item `<run-phase.sh>` runs
`fleet-run --timeout <budget> <target> --auto-screenshot 30 > <log-dir>/<target>.log 2>&1`,
classifies the `ir-run: RESULT=` line, applies the retry rules and records it.
Step 6b's items follow the smoke targets in the same list. A nested `fleet-run`
inherits the hold via `ir_inherited_lock_covers`, so a batch's log shows one
`gpu` acquisition and no `LOCK-FAILED`. After each batch, and once after the
run pass on other hosts, call `fleet-catchup-state batch-end`.

Pass criteria, all required:

- Wrapper verdict `ir-run: RESULT=CLEAN`
  ([`FLEET.md`](../../../docs/agents/FLEET.md) §"Clean-exit policy" — a
  teardown crash with every shot saved is still a crash).
- Exit code 0 (124 = killed by the bash watchdog → fail).
- ≥ 1 `Saved screenshot:` line. None → the "no-shots" bucket, never a pass.
- No `panic`, `segmentation fault`, `FATAL`, `[error]` in the log tail.

### 6b. Parity leg (`windows-x86_64` only)

The smoke pass proves every demo builds and runs; this leg checks the demos
that carry Windows references still render as those references say. Run it
for every demo with a `creations/demos/<demo>/test/references/windows-debug/`
set, plus every manifest with only `structural` gates (`IRAnalyticOracle`),
skipping targets that failed step 5:

    python3 scripts/render-verify.py --target <T> --no-build \
      > <log-dir>/parity-<T>.log 2>&1

`render-verify` exit 0 with `all N checks PASS` is **green**; any `FAIL` row
or a non-zero exit is **red**. A demo with no `windows-debug` set is
**skipped**, not red (render-verify only runs its structural gates there).
A pass Windows hang handling closed twice (`RESULT=HOST-CLOSED`, reported
by render-verify as no verdict) is **no-verdict**: it holds like red but is
reported apart from it.

A red row is attributed by walking the backlog's merged PRs that touch the
demo **oldest first**: the first PR whose head moves the reference is the
owner, and the re-bless cause names it.

Red and no-verdict demos are the **parity-held** demos. Each one's source
tree joins the held-paths set exactly as a step 6 runtime failure does (the
8b hold-back table), whatever step 7 decides. Parity never adds or removes a
label by itself, and never changes the step 7 outcome.

### 7. Decide outcome

| Build | Run | Outcome |
|---|---|---|
| All targets build | All pass | **green** |
| All targets build | Some hang (124; on `windows-x86_64` `ALIVE-TIMEOUT` again at the 300 s retry) or crash | **partial-runtime** |
| Some targets fail to build | Survivors pass or fail | **partial-build** |
| All targets fail to build | n/a | **red** |

### 8a. green — full label sweep

For every merged PR in the backlog that the run's commit **covers** (exit 0
of `fleet-catchup-state covered`; any other exit keeps the label) and whose
`gh pr diff <N> --name-only` touches no
step 6b parity-held demo's tree, serially and **in merge order, oldest
first** (`gh pr list --state merged --label <label> --json number,mergedAt`
sorted on `mergedAt`), so the ledger is repaid in the order the features
landed (`docs/agents/FLEET-CROSS-HOST-SMOKE.md` § "Catch-up order"):

```bash
gh pr edit <N> --repo <repo> \
  --remove-label "fleet:needs-<label-host-tag>-smoke" \
  --add-label "fleet:verified-<label-host-tag>"
```

OPEN PRs and PRs merged after the run's commit keep their label. Marker:
`last_verified_commit = <the run's commit>`, `last_outcome = "green"`,
`held_prs = [<parity-held PRs>]`.

### 8b. partial-runtime — sweep most, hold the offender's PRs

A runtime hang or per-demo crash implicates only that demo's source paths.
Sweep every covered merged PR except those whose `gh pr diff <N> --name-only` touches
the offending demo's tree or a step 6b parity-held demo's tree:

| Offending demo | Hold-back path glob |
|---|---|
| `IRPerfGrid` | `creations/demos/perf_grid/` |
| `IRLuaPerfGrid` | `creations/demos/lua_perf_grid/` |
| `IRCanvasStress` | `creations/demos/canvas_stress/` |
| `IRLighting*` | `creations/demos/lighting/` |
| other | the demo's source dir |

Held PRs keep their labels and are listed in the marker's `held_prs`.

Then fix forward ([`FLEET.md`](../../../docs/agents/FLEET.md)
§"Fix-forward"): bisect the deterministic repro, root-cause, and open a fix PR
this session, whichever merged change introduced it. File instead only when the
fix genuinely exceeds the session (design escalation, other-host-only repro):

```bash
gh issue create --repo <repo> \
  --title "platform-parity: <demo> <symptom> on <host-tag>" \
  --body "<...>" --label "fleet:task"
```

Body: the demo, the exact repro command and its `ir-run: RESULT=` line, a log
excerpt, the bisect window or suspected root cause, and what was ruled out.

Marker: `last_outcome = "partial"`, `skipped_targets = [<failed-targets>]`,
`held_prs = [<N>, ...]`.

### 8c. partial-build — identify the offender, fix inline

Every PR merged after the offender sits on a master that does not compile.

**Latent header / missing-include bug** (a header was always wrong; a recent
include chain exposed it):

1. Identify the missing include from the compiler error.
2. `git checkout -b claude/fix-<short-description> origin/master`
3. `git add <header>` and `git commit -m "<...>"`
4. Push and open the PR via `commit-and-push` (or `git push -u` +
   `gh pr create` if a background build would contend for CPU).
5. `gh pr edit <PR> --add-label "fleet:authored-on-<label-host-tag>"`

**Functional bug** introduced by a recent PR: file the issue — the original
author owns the fix —
`gh issue create --title "platform-parity: <host-tag> build break in PR #<N>" --label "fleet:task" --body "<...>"`.

Either way, hold the labels on the offender PR and every PR touching the same
source paths, and continue the run pass for the targets that built.

Marker: `last_outcome = "partial"`, `held_prs = [<offender-PR-and-related>]`.

### 8d. red — walk back

Full build break (`IRShapeDebug` failed). Linear newest-first walk:

```bash
for pr in <merged-by-mergedAt-desc>:
    git checkout <pr.mergeCommit.oid>
    fleet-build --target IRShapeDebug -- -k > <log-dir>/walkback-<pr.number>.log 2>&1
    if green:
        FIRST_GREEN = pr
        break
```

The offender is the PR merged after `FIRST_GREEN`; file it per 8c "Functional
bug". Restore:

```bash
git checkout master
git pull --ff-only origin master
```

If the pull is not fast-forward, leave the tree at the fetched `origin/master`
SHA, print a note, and exit.

Marker: `last_outcome = "red"`, `last_verified_commit = <last-green oid>`,
`held_prs = <all merged after last green>`.

### 9. Report

After any outcome's labels and marker, take `batches` and `remaining` from
`fleet-catchup-state show --state <state>`. Unless `start` printed `result=done`,
then run `fleet-catchup-state done --state <state> --owner <owner>`.

```
platform-catchup: <repo> on <host-tag>
  backlog: <N-merged> merged PRs labeled fleet:needs-<host-tag>-smoke
           (<N-open> open PRs ignored; <N-closed> closed PRs ignored)
  master:  <oid> (<git log --oneline -1>)
  build:   <X/Y> targets clean (<failed>)
  run:     <X/Y> targets pass (<failed>)
  parity:  green <demos> | red <demos> (held) | no-verdict <demos> (held)
           | skipped <demos> (no windows-debug set)
  perf:    <PASS | FAIL <cells> | no baseline> vs <host_slug> (informational;
           optional, only on a host with a perf-baseline entry)
  outcome: <green | partial-runtime | partial-build | red>
  swept:   <N> PRs (fleet:needs-<label-host-tag>-smoke → fleet:verified-<label-host-tag>)
  held:    <N> PRs (touched <held-paths>; will sweep after <PR/issue> resolves)
  batches: <n> run; remaining: <run-state items left, and why>
  filed:   <N> parity-fix issue(s): <#issue-list>
  fix PR:  #<N> (if step 8c opened one)
  marker:  ~/.fleet/platform-catchup/<repo>-<host-tag>.json
```

## Safety and budget

- Fixes go on a fresh branch off `origin/master`. `git pull --ff-only` only;
  never `--rebase` or `--force`.
- On `windows-x86_64` the catch-up has no overall deadline, and no single
  command outlives the 7200000 ms background limit: the run phase is bounded
  batches. Keep per-target watchdogs and retries. A session that stops early
  reports `remaining`; the next one, by any session, continues from it.
- On other hosts, keep the 60-minute Bash tool timeout and report at
  expiry, even mid walk-back.
- Walk-back is linear newest-first; move to `git bisect run` only if backlogs
  routinely exceed 30 PRs.
- GitHub labels are the shared state; there is no cross-host ledger. On one
  host every session, in the fleet or outside it, shares the marker and the run
  state (`procedures/run-state.md` § One record per host). The cohort is rebuilt
  unconditionally (no Lua-only-PR shortcut). Game / editor cohorts need a config row.

## Failure modes

| Condition | Response |
|---|---|
| Dirty tree | Refuse to run. |
| No display | Build-only smoke; sweep only build-clean PRs; flag it in the report. |
| `fleet-build` reconfigures (build dir gone) | Allow — auto-configure is normal. |
| Demo hangs past hard budget | Bash `timeout` kills it (124); recorded as a run failure; 8b path. On `windows-x86_64` `fleet-run --timeout` reports `ALIVE-TIMEOUT` and the 300 s retry decides. |
| `gh pr edit` rate-limited | Back off 60 s, retry once; on second failure write the unprocessed PR list to marker `skipped_prs` and exit. |
| `git fetch` fails | Print and exit. |
| Unknown repo | Print and exit. |

## Recovery after a mid-flight exit

1. Re-invoke. Step 2's `fleet-catchup-state show` prints an unfinished run,
   and step 4 resumes it at its own commit from `remaining`.
2. `git status` — a detached HEAD at a run's `master` is that run's
   checkout; one left by walk-back is restored with `git checkout master`.
3. Read the marker: `last_run_at` is the last write; `held_prs` was not swept.
   Step 2 exits if no PRs are in scope and neither HEAD nor the engine moved.
