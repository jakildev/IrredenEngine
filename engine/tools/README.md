# engine/tools/

Engine-level utilities that the fleet, a solo dev, and CI all use to
coordinate the same machine: who owns the CPU right now, who owns the
GPU, who is mid-perf-measurement.

This directory is the new home for tooling that has historically lived
under `scripts/fleet/` (`fleet-build`, `fleet-run`) but is really an
engine concern — the fleet is just the noisiest client. Sub-task 2 of
#1074 migrates those scripts here; this PR (sub-task 1) lands the lock
primitives and host probe they will sit on top of.

## Status

Sub-tasks 1–3 of issue #1074 (T-318, T-329, T-330). Lands:

- `ir-host-probe` — deterministic hardware fingerprint
- `ir-acquire` — CPU / GPU / perf lock primitives + `benchmark` canned mode
- `ir-build` — cmake wrapper, wraps the build in `ir-acquire cpu`
- `ir-run` — exe runner, verb-conditional `ir-acquire` (`gpu` for
  `--auto-screenshot` and for `--counts-only` profiling, `benchmark` for
  `--auto-profile`)
- `ir-perf-grid` — perf-matrix runner; wraps the matrix in
  `ir-acquire benchmark` and captures `ref_ms` from `ir_ref_bench` so the
  comparator can normalize per-cell measurements when the host was loaded
- `ir_ref_bench` — synthetic-load reference micro-bench (IRMath hot paths),
  deterministic, ~50ms target on the calibration host
- shared library (`lib/concurrency_helpers.sh`) and engine defaults
  (`concurrency.toml`)
- `scripts/fleet/tests/test_ir_acquire_concurrency.sh` /
  `scripts/fleet/tests/test_ir_host_probe_calibration.sh` /
  `test/tools/normalization_test.sh`

`scripts/fleet/fleet-build` and `scripts/fleet/fleet-run` are one-line
shims that exec into `ir-build` / `ir-run`. Old invocations continue to
work; agents need not rewrite call sites.

Sub-task 4 (doc-only worker-role updates around the acquire-late /
release-early rule) ships as its own follow-up PR.

## Inventory

| Path | Role |
|---|---|
| `bin/ir-host-probe` | Print this host's JSON fingerprint. Cached at `$XDG_CACHE_HOME/irreden/host-fingerprint.json`. |
| `bin/ir-acquire` | Acquire CPU slots, GPU, perf, or all three (`benchmark`). Releases on command exit. |
| `bin/ir-build` | `cmake --build` wrapper, holds `ir-acquire cpu` for the build window. Each worktree builds into its own `build/`; a second build of the same directory waits for the first. Records each explicitly named target it completes (§"Build records"). With no `-j`, a build wider than the free CPU slots takes the free count, never under 2, and prints the narrower width; `-j<N>` asks for exactly N. |
| `bin/ir-run` | Run a built executable from its own directory; wraps `--auto-screenshot` in `ir-acquire gpu` and `--auto-profile` in `ir-acquire benchmark` — or in `gpu`, unguarded for timing, when `--counts-only` precedes the executable name. On native Windows every run takes the gpu lock (`IR_RUN_GL_EXCLUSIVE=0` opts out) — a second live GL context stalls other engine processes' shader links for minutes. |
| `bin/ir-perf-grid` | Perf-matrix runner (`ir-perf-grid [matrix-args]`, `ir-perf-grid calibrate`, `ir-perf-grid ref`). Wraps `scripts/perf/perf_grid_matrix.sh` in `ir-acquire benchmark` and splices ref_ms + host fingerprint into `manifest.json`; each cell also records `load_ref_ms` readings taken inside the hold: `before`, the median of three back-to-back samples (kept in `before_samples`), and one `after`. `check_regression.py` grades on `before` only, and only for the host classes in `scripts/perf/README.md`. |
| `bench/ir_ref_bench.cpp` | Deterministic IRMath hot-path mini-bench. Tuned to ~50ms on the calibration host; ref_ms above target means the host was loaded and per-cell measurements should be weighted normalized. |
| `lib/concurrency_helpers.sh` | Sourced by `bin/ir-*`. Lock primitives + 3-layer config resolver. |
| `py/ir_build_record.py` | Writes and checks the build records. Called by `ir-build` and imported by `scripts/verify_common.py`. |
| `py/ir_hardware_probe.py` | Python module called by `ir-host-probe`. Linux, macOS, and Windows. |
| `concurrency.toml` | Committed engine defaults — first layer of the three-layer config. |

## Build records

`ir-build --target <T>...` writes `<build>/.ir-build/records/<T>.json` when the
whole build succeeds: when it started, the source tree and build type, and the
executable it left. `light-verify.py`, `pipeline-verify.py` and
`render-verify.py` refuse to run a demo whose record is missing or older than
an input, so `--no-build` cannot grade or bless an old binary. To ask directly:

```sh
python3 engine/tools/py/ir_build_record.py check --build-dir build IRShapeDebug
```

A record of target T is current while all of these hold:

1. A build that named T through `ir-build` succeeded, and no build of the
   directory has started since.
2. The executable that `ir-run` would launch is the file that build left.
3. No input is newer than that build's start. The inputs are the code of the
   engine, of the shared build files and of T's creation, every file the
   makefiles of these list as read or copied, every file CMake read to generate
   the tree, and every link followed to reach one. That includes the
   `CMakeLists.txt` of every creation in the tree, because CMake does not say
   which targets a file reaches. Files in the build directory are outputs and
   are not compared.
4. An edit that make's comparison of times can miss still reaches the program.

**The record takes the build's dependency lists as complete**: the rules CMake
generated and the depfiles the compilers wrote. It corrects only how make
compares times. After one of these, build the target clean:

- a deleted input, or one whose modification time was restored or kept;
- an input that no rule or depfile lists: a new file that an existing compile
  would now find (a header that takes another's place, or one asked for with
  `__has_include`), a file that only a command line names (a file of options, a
  linker script, a linker map), or a file a recipe reads without naming it in
  `DEPENDS`;
- two rules whose order no dependency fixes;
- the compiler, and anything else outside the source tree that no makefile names;
- a build not run through `ir-build` or `fleet-build`.

If a target of the repository can reach one of these, fix the CMake rule that
omits the dependency.

What follows from the contract:

- **A build tree with no records needs one targeted build.** `fleet-build
  --target <T>` writes the record even when nothing needs compiling. A build
  without `--target`, and a raw `cmake --build`, write none.
- **The first build in a tree without a usable `.ir-build/settled` compiles its
  target in full**, and so does the first build of each other target after it.
  Nothing shows what the tree's outputs were made from, so none of them is kept.
- **An output the next build must remake is dated 1980-01-02 (UTC)** until that
  build writes it. A file listing, and the launcher's "Built" time, show that
  date for a target not built since.
- **Each build drops every record of its directory**, whatever it was asked for:
  it can change what any target staged or reads. Name all the targets you need in
  one build, `fleet-build --target <T1> <T2>`. A target that is already built
  usually costs a few seconds.
- **A failed or interrupted build leaves no records at all.** That covers targets
  that finished under `-- -k`: build the ones you need again. A dry run (`-- -n`)
  or a native option the module does not know counts as a build that did not
  finish.
- **Builds of one directory run one at a time**, whichever path names it: a link,
  or on macOS and Windows another case. The second waits, so a record never covers
  a build that started later. A raw `cmake --build` takes no lock
  and can still stage files under a current record. If it relinks the target,
  the target is refused, during a verifier run too.
- **A verifier takes no lock, so do not build its directory while it runs.** A
  build that starts between its check and the end of a launch stops the run
  before that launch is graded or stored, even if the build succeeds. Run the
  verifier again; passes it had already finished keep their results.
- **An edit made while the build runs is refused, and the next build brings it
  in, although make alone may not.** Make keeps an output that is as new as its
  input, so it misses an edit made while its file compiled, a link moved to an
  older file and, on macOS, an edit in the second of the last write. Each build
  therefore first makes old every output that lists an input changed unseen since
  the last build started. It also starts in a later second than the last output,
  which can delay a build by up to a second when one follows another at once.
- **Only files in the build directory change.** An output with other hard links,
  as `ccache` can make, is replaced by a copy, so those keep their times. If an
  output that a rule writes outside the build directory may be stale, the build
  runs but is not recorded, and `ir-build` names the file. Delete it and build
  the target twice: such a file counts as an input too, so the build that writes
  it cannot be the one that proves the target current.
- A target with no executable, such as `help`, gets no record of its own.
- `<build>/package/` holds second copies of packaged executables. The records,
  the verifiers and `ir-run` skip it. Any other second executable with the
  target's name is refused. On Windows `<T>` and `<T>.exe` count as the same name,
  and so does the launcher's fixed path in any case.

### Ninja trees

`cmake --preset macos-debug-ninja` configures a second tree in `build-ninja/`.
`ir-build` always picks the Makefile preset by itself, so name the tree:

```sh
cmake --preset macos-debug-ninja
IRREDEN_BUILD_DIR=$PWD/build-ninja fleet-build --target IrredenEngineTest
ctest --test-dir build-ninja
```

- **Use it to build and to run unit tests.** The records read makefiles only, so
  `check`, and every verifier run with `--no-build`, refuses the tree and names
  its generator.
- `fleet-run --targets --plan`, `build_input_census.py` and
  `lint_creation_manifests.py --build-dir` cannot read it either.
- A failed build is not retried. Ninja generates the tree again by itself when a
  CMake file changes, so a target added since the last configure builds in one
  call.

What each tool does in a Ninja tree, with the reading:
[the trial](../../docs/design/ninja-generator-trial.md).

## Three-layer config

Highest specificity wins:

1. **Env vars** — `IR_CPU_BUDGET`, `IR_FLEET_WORKERS`, `IR_BUILD_JOBS`,
   `IR_GPU_EXCLUSIVE`, `IR_QUEUE_TIMEOUT`, and the `IR_QUIET_*` tuning values.
2. **Host overrides** at `~/.config/irreden/host.toml` — per-host
   quirks (thermal-throttling box wants `per_build_max = 6`, etc.).
3. **Engine defaults** in this directory's `concurrency.toml`.

The values themselves (CPU budget, per-build cap, GPU exclusivity, perf
target ms) are documented inline in `concurrency.toml`.

## Fleet suite slots

`ir-acquire suite PID COMMAND` probes one slot for a live caller. The
launcher in `scripts/fleet/suite_slots.sh` polls once a second and reports
holder PIDs, commands and ages on the first wait and at least once a minute.
The pool is independent of CPU slots and benchmark quiet windows.
`[suites] slots` (`IR_SUITE_SLOTS`) defaults to half the online cores,
rounded down with a minimum of one. Zero disables it, including on hosted CI.
Master and trial-merge readings also set zero for their serial suite runs.
Their deadline covers the entire reading, including any confirmation runs,
so each reading can run one suite alongside a full pool.
`wait_seconds` (`IR_SUITE_WAIT`) defaults to 240. Expiry returns 75 before
any suite runs. Tool errors warn and allow the run through.

The runner, a positive control across both stages, or a direct Bash suite
sourcing `lib_assert.sh` owns one slot until its process exits. Descendants
inherit `IR_SUITE_HELD`. Extra parallel workers borrow a slot per suite and
yield for one poll before borrowing again. They can wait while work remains
because the first worker keeps running. Run Python suites through
`run_all.sh --only` to participate.

## Lock model

Lock dirs under `$XDG_RUNTIME_DIR/irreden/locks/` (Linux) or
`/tmp/irreden-$USER/locks/` (macOS / hosts without `$XDG_RUNTIME_DIR`).
Three resource types, plus the gate that serializes CPU slot walks:

- `cpu/slot-{1..budget}/` — N independent slot dirs, one per core in the
  budget. Acquiring N slots = grabbing N free slot dirs.
- `cpu/walk/` — exclusive gate over one slot walk. A requester first counts
  the free slots, a dead holder's included, and takes none when there are too
  few, so a queued request never holds slots it cannot use. The count and the
  walk run under the gate; a held gate counts as a failed attempt and is
  retried. Two ungated walks that overlap leapfrog each other into a livelock
  on a many-core host. `ir-acquire --info` prints `cpu walk gate: held by …`
  while it is held.
- `gpu/lock/` — single exclusive lock dir.
- `perf/lock/` — single exclusive lock dir.

Blocking GPU and perf requests, including GPU lease reacquisitions, take a
place under the resource's `queue/`. The first live waiter gets the next turn.
A place is published by one line appended to `queue/arrivals`, and the order of
those lines is the order of the queue. The file is never trimmed (about 25
bytes a request; it goes with the lock root). A quiet-window park keeps the
place but lets others pass. A heartbeat older than 30 seconds stops counting
even if the pid is in use, and a returning waiter refreshes its original place.
A request reads its turn again once it holds the lock and gives the lock back
to an earlier waiter that has returned. When the rename that gives it back
fails, the request retries it before its next attempt; a lent GPU lock stays
lent until its turn comes. `--nonblock` takes no place and refuses an exclusive
lock that a published place waits for. Older helpers share exclusion but do not
participate in ordering. Build-directory locks have no queue: each directory has
its own lock, so a build waits only for another build of the same directory.

An unguarded benchmark waits for its GPU turn without occupying CPU slots.
Once the GPU is free, a CPU reservation lets earlier builds finish and
holds later builds back. A smaller build may still pass a larger build.
The reservation lasts up to `[concurrency] reservation_seconds` (300,
`IR_RESERVATION_SECONDS`), then lapses for `reservation_gap_seconds` (60,
`IR_RESERVATION_GAP_SECONDS`). Later captures may run while slots
drain. An earlier waiter that returns from a park goes first and ends the
reservation. Once enough slots are free the benchmark tries all three
resources together. A miss releases everything, including the reservation,
and later captures must wait. A benchmark queued behind one that still lets
captures pass holds none back itself. A request from inside a hold on CPU slots
or `perf` (a guarded benchmark, a benchmark recovering a lent GPU, or a run
nested in either) can still finish ahead of a queued benchmark, which needs
what that hold keeps.

The `ir-run` queue line shows a holder's pid, age and command name when
available. Matching nonempty `IR_QUIET_OWNER` values identify the same
session. A CPU wait shows the oldest holder and number of occupied slots.

Holding a lock means owning its `owner` file: the holder pid, its owner
token (below), and a nonce. The record is written whole beside the lock dir
and hard-linked in, so exactly one caller's `ln` wins. A dead holder's lock
is transferred, not removed: a contender links a `reap.<nonce>` takeover
marker for the dead record, then swaps its own record into `owner`. A
contender that finds the marker taken by another dead process walks on to
that process's marker, so two reclaimers never both win. Release renames the
lock dir aside and deletes the copy; nothing removes a lock dir in place.
`ir-acquire --info` runs a passive stale-sweep, through the same transfer,
before printing state, and reads the holder's age from the nonce.

The holder also writes single-line `pid`, `winpid` and `acquired_at`
mirrors, so a helper copy older than `owner` (another worktree's branch, a
shell that sourced the file before a pull) still reads a live lock as held.
New code takes over such a copy's lock only when its `pid` holder is dead or
lends it.

On native Windows the owner token is the holder's Windows pid, because MSYS2
bash and Git for Windows bash share the lock root through `TEMP` but not a
pid table, and `kill -0` from one runtime reports every holder in the other
dead. Release and the stale-sweep require the token to match as well as the
pid, and the per-holder ledger under `.held/` is keyed `<pid>.<winpid>`
there, so two holders sharing a pid number never release each other's locks.

Locks are not re-entrant. The wrapped command inherits
`IR_ACQUIRE_HOLDER_PID` / `IR_ACQUIRE_HELD_VERB`, and a nested `ir-run` whose
verb the ancestor still holds runs inside that hold instead of queueing on it.
On native Windows it also inherits `IR_ACQUIRE_HOLDER_WINPID`, which must
match the owner token on the lock: the other runtime's holder can carry the
same pid number.

A `gpu` or `benchmark` hold can lend its gpu lock to a child run
(`IREngine.handOff`). The wrapped command gets `IR_RUN_LOCK_TOKEN` and
`IR_ACQUIRE_TOOL`; `ir-acquire --lease-release <token>` frees the lock and
`ir-acquire --lease-reacquire <token>` waits for it and restamps it to the
original holder. Only the process a lock is stamped for may remove it, so both
verbs first take the lock over from the holder through a takeover marker, and
restamping it is a reacquire's last write to it. A verb whose holder dies before
the `pid` mirror names the verb leaves the lock alone, because an older helper
copy may be replacing it. A release that cannot move a mirror while the holder
lives gives the lock back and fails, so the holder keeps its lease and may try
again. A release that failed with the lock still the holder's exits 78. After any
other failure, a signal's or a killed process's status included, the holder must
stop using the GPU and exit, as after a failed reacquire. The lease record lives
under `leases/<token>/`, and the holder's exit trap drops it. Contract:
[`docs/design/engine-hand-off.md`](../../docs/design/engine-hand-off.md).

The benchmark quiet window is **off by default**: `[quiet] guard = "off"` in
`concurrency.toml`, resolved like every other key (env `IR_QUIET_GUARD` →
host.toml → `concurrency.toml`; only `on` and `off` are valid, anything else
makes `ir-acquire benchmark` exit 2 before it takes a lock). With the guard
off, `ir-acquire benchmark` takes the same cpu, gpu and perf locks, raises no
window, writes `UNGUARDED` to `IR_QUIET_REPORT_FILE`, and `ir-run` prints
`QUIET=unguarded`. A leased session's unguarded benchmark still parks its
lease while it queues, so another call's window does not read it as busy. That
parker ends with the call, with a SIGKILLed `ir-acquire`, or with the lease it
started under; a new lease on the same tag does not keep it alive.

One run is guarded with `ir-acquire --quiet-guard benchmark -- <cmd>`, or with
`IR_QUIET_GUARD=on` prefixed to the one command whose launcher builds the
`ir-acquire benchmark` call itself (`IR_QUIET_GUARD=on ir-run … --auto-profile
N`). The window lives only in that call's record, so it ends with the call (after
the stamped linger) on any exit, a signal or SIGKILL included. On a fleet host,
who may enable it and what counts as evidence follow
[`VALIDATION-PERF.md` § Timing captures](../../docs/agents/VALIDATION-PERF.md#timing-captures).

A guarded `ir-acquire benchmark` raises a quiet window under the lock root. Every
dispatched fleet session holds a lease; the dispatcher stops launching, tool
hooks and queued lock users park, and the benchmark waits until every live
lease has a quiet process tree. Exit 75 means the drain deadline expired and
the command did not run. The benchmark takes its CPU budget before draining,
then takes GPU and perf after the barrier. The barrier's held phase covers
that post-barrier lock wait as well as command execution, so snapshotted
leases must remain parked throughout both. Where a hold stops runtimes, one
window holds at a time: a benchmark that reaches its barrier inside another's
hold goes on draining until that hold is released, and is refused if its drain
deadline comes first. The deadline and the switch are read again as the hold
begins, after any wait for the lock that serializes holds: a barrier that gets
there past its deadline is refused, one that finds the switch off ends as a run
under the switch does, past its deadline or not, and neither leaves a runtime
stopped. The switch takes no lock, so it is read once more after the record
reads held and after the last stop: turned off in between, it has every stop
undone at once. A barrier that has seen the switch off ends there and does not
ask again, so a switch turned back on a moment later stops nothing twice. Every
refusal, a spent budget's and one beside another window's hold included, reads
the switch last, once its causes are known: off, the call runs unguarded.
The barrier retries an incomplete lease or parker scan until the original
drain deadline, and a look for other windows' holds before that scan in which
its own record could not be read. It refuses immediately if it cannot read that
record as the drain starts or inside the hold lock.
Only exit 0 admits a guarded command. Exit 77 means the switch is off.
Any other unexpected status is printed and treated as refusal (exit 75)
before the command starts. A finding written while a window record cannot
be read counts against that window only from the start of its hold.

Where neither hold stops one (native Windows, or
`hold_runtimes = "off"`), two benchmarks with a CPU slot each pass the barrier
together and queue on the exclusive locks after it. Exit 76
means the hold does not certify the measurement: activity resumed inside it, or
one of the other conditions below failed. `ir-run` reports these as
`RESULT=HOST-NOT-QUIET` / `RESULT=CONTAMINATED` and prints
`QUIET=guarded|unguarded|breach|refused` for every benchmark run.

### Quiet-window guarantee

`GUARDED` requires one live sampler per snapshot lease to span the barrier
through release. No lease may be created or dropped, the cap and budget must
hold, and the switch must stay on. A lease created while the barrier begins the
hold either sends the barrier back to its drain or counts as created inside it.
The finish finds a lease created inside the hold by itself, from
`last-lease.json`, so one whose creation could not tell the window still counts.
The session parker, `ir-acquire --quiet-session <tag> <holder-pid>`, runs for
the whole dispatch.
Call parks hold individual calls in a tool hook, a deferred
`ir-acquire`, the wrapper at launch or a queued benchmark.

A lease can have helpers from more than one version of `lib/quiet_window.py`.
The session parker keeps the helper it loaded at launch until the dispatch
ends, while each held call loads a fresh helper. A tool invoked by its path
in a checkout uses that checkout's copy. This includes
`scripts/perf/stage_capture.py`, `scripts/perf/sun_depth_slab_capture.py`,
and the checkout's `scripts/fleet/fleet-run` or `scripts/fleet/fleet-build`.
Tools on `PATH` use the main clone's copy. An older checkout can therefore
supply a helper even after the last dispatch using that version has ended.

Changes to files that quiet-window helpers share follow four rules.

1. The process the evidence describes writes it before publishing its first
   public state and removes it last. Other cleanup processes can ignore it.
2. Keep the meaning of any filename matched by an older helper's scan.
   Give a new file a name outside all existing scans.
3. When a record lacks a new field, read it by the old rule. Preserve the
   record when that field's absence is the only reason to remove it.
4. Compare each pairing of old and new helpers against the old helper alone
   on the same events. The pairing may hide no additional work. List any
   uncovered pairings on the issue for the change. The park-accounting
   rollout records its limits in the [plan correction on issue #6871](https://github.com/jakildev/IrredenEngine/issues/6871#issuecomment-8191246544).

During the hold, every sample must be below `settle_cpu` with one exception.
A measured busy sample qualifies if its interval overlaps **[600, 612) seconds
after runtime launch** for a positive duration. Touching either endpoint is
insufficient. This interval occurs once per launch, including a resumed
runtime. Pre-launch waits do not count. Re-parking and later holds do not
restart the clock. Missing or invalid launch evidence and sampler errors
never qualify.

Each qualifying observation preserves coverage and appears as
`<tag> exempt <cores> <from>-<to>` after the verdict, even on a breach.
Adjacent samples and multiple parkers can all observe the same burst.
The exception can hide unrelated work in the tree during that interval.
It adds no dispatch delay for young sessions and leaves the 600-second
drain limit and settling rules unchanged.

- A lease passes the barrier when every live row it has reads parked and one of
  two things shows that it waits: a call park holds one of its calls, or its
  session parker has measured the tree below `settle_cpu` for at least
  `[quiet] settle_quiet_seconds` (default 120, env `IR_QUIET_SETTLE_QUIET`)
  without a break. The second is for a session that waits and issues no call, on
  hosted CI for example. The count starts at the request, because the parker
  does not sample while no window is open. It can cost a hold: when something
  that was already running in that session wakes and works, the hold ends exit 76
  with the lease named. While a window is open, `ir-acquire --quiet-status`
  reads leases by the same rule. The barrier asks for more: every live row must
  also cover the time up to the start of this window's drain, or up to the end
  of another window's hold that this one has to wait for, whichever is later.
  Each hold names itself in `last-hold.json` as it begins, and the barrier
  compares that inside the lock: a hold that began and ended between two polls
  counts too. A session parker must then publish one sample more, since its
  first row past that time can carry counters read before it. Until then
  earlier work, such as the CPU of the previous window's benchmark, which is
  counted when that command is collected, can be in a sample that no row shows
  yet. A parker that publishes no such sample, or a coverage stamp that is no
  time, refuses the window at its deadline, and the refusal names the lease and
  the parker's pid.
- A session parker outlives a read that fails. It ends when its lease is gone
  or carries another id, or when its dispatch ends, and tries anything it could
  not read, or read damaged, again at the next poll. A dispatch whose process it
  cannot read has not ended: that is a failed poll. While the fault lasts its
  row reads busy and its coverage stays at the last good sample. One failed poll
  inside a hold is bridged: the retry interval is sampled too, and the hold
  stays covered when it and the next good poll's sample are quiet. The CPU used
  between any two of its samples is judged as a sample of its own, so a slow
  read hides no work. A second failure in a row, a failed
  read that hung for longer than one sample, or a window both requested and held
  during the miss leaves `<tag> uncovered`; the dispatch's next hold is covered
  again. A dispatch whose session parker has ended all the same gets no other:
  `fleet-health` warns with its pane and the time.
- A park that is killed and re-entered with nothing run between leaves the hold
  `GUARDED`. Other busy samples cause `BREACH` with
  `<tag> busy <cores> <from>-<to>`. A lease without continuous coverage
  also reads `<tag> uncovered`. A lease with no session
  parker is covered only by a call park that spans the hold.
- `fleet-quiet-wait --park-seconds N` ends a hook's park after N seconds. If
  the window is still open it refuses the call with the `PreToolUse` deny
  document; the same call issued again waits again. Both runtimes run a call
  whose hook reaches its registered timeout, so each registration passes a bound
  at least 60 s below it: 540 of 600 for Codex, 900 of 1,500 for Claude Code.
  A deferred `ir-acquire` has no bound, since its call is already running.
- `fleet-dispatch-wrap` starts no runtime until its lease is registered. A
  creation that fails is tried again every 2 s, and the pane waits, its target
  claimed. From the third failure on it keeps an alert,
  `~/.fleet/alerts/quiet-lease-<worktree>`, until one lands. A host with no
  `ir-acquire` launches without a lease.
- A lease may name its *runtime*, the process whose own work no hook gates:
  `ir-acquire --quiet-lease <tag> runtime <pid>`. A model runtime takes a turn
  whenever a call it waits on returns or a hook's park ends, and that turn can
  read busy. On macOS and Linux, the barrier stops each named runtime and
  its running commands (`SIGSTOP`), checking for children after each parent
  stops. The requesting session, measurement and live parkers keep running.
  A GPU or perf owner in the tree gets time to release its lock during drain.
  If protection fails or runs out of time, the barrier unwinds its stops and
  refuses the launch. It leaves a process already stopped by someone else alone.
  Release sends `SIGCONT`. Wall clocks keep advancing, so a command can time
  out immediately on return and an external watchdog can fire during the hold.
  No timeout is extended. Before each signal, the barrier records the lease,
  PID and start stamp in the lease for a runtime or in `quiet/stops/` for a
  descendant. It names no window: one window holds at a time, and
  every recorded stop is that window's. Its finish continues each runtime and
  reports each loss, a stop that an earlier window left pending included. No
  sweep undoes a stop while a window holds. Once none does, because the owner
  released it, was killed, or passed the cap, every sweep of the leases on the
  host (a status call, a park, a benchmark's barrier, any session's parker)
  continues what is still stopped, with the switch on or off. So do the lease's
  session parker when it ends, and every removal of the lease: a drop, the sweep
  of a dead holder's lease, a new lease on the tag. A reader that may not signal
  or read the runtime, as one in a sandbox or under another user may not, leaves
  the stop where it is for the next reader that can; when the lease itself is
  going, or has named another runtime since, the stop moves to `quiet/stops/`,
  which every finish and sweep also reads. A benchmark whose own session's
  runtime is still stopped does not begin its hold: its barrier continues the
  runtime, or waits for a reader that can and is refused at its deadline. That
  holds for a stop kept under `quiet/stops/` with the session's tag too. Once a
  later lease has the tag, such a stop is left out only when the benchmark's
  whole line of parent processes can be read and the stop names none of them; a
  table with a row missing proves nothing, and a list of kept stops that cannot
  be read refuses the barrier. A finish releases stops only while its own record
  still holds: one whose owner ended while it waited for coverage finds its
  record swept, releases nothing, and ends `BREACH` with `- owner-gone`. A
  window whose owner ended holds until its record is removed, so no window is
  admitted while that removal fails. A record that is there and cannot be read
  counts as a window that holds: no sweep continues a runtime and no barrier
  begins a hold beside it, and the barrier's refusal names it. A lease,
  record, stop, event or parker row, and a process' start time, counts as read
  only once two reads in a row agree, and so do a listing and a file that is not
  there. So one damaged or absent read retires no window, drops no stop and
  changes no report. A refusal that
  cannot read its record, or that leaves a recorded stop unsettled, leaves the
  record where it is, for the sweep after its owner's end. A stop that cannot
  be examined counts as there: it is kept when its lease is removed. A finish that
  cannot read its own record releases nothing and ends `BREACH` with
  `- record-unread`; its stops wait for a finish run again, or for the sweep
  that follows the owner's end. The record reads released only once its hold
  was closed: a finish that left a recorded stop it could not read ends
  `BREACH` with `- stops-unsettled` and leaves the record held too.
  One that could not read every event or exempt sample written to its window
  ends `BREACH` with `- events-unread`. One whose sweeps of the leases failed
  until its wait for coverage ended adds `- leases-unread`, and one that could
  not mark its record released adds `- release-unwritten`: a record it cannot
  read again at that point is not one that was swept. One that cannot read the
  host's switch adds `- switch-unread`. No read or write
  that fails keeps a finish from its report; one that cannot write the report
  itself exits 76 and prints `- report-unwritten`. A finish writes a runtime's
  loss to its window before it removes the stop, so one cut short there still
  names it when run again. A runtime, or a command below it, that died while
  stopped, collected by its parent or not, ends the hold `BREACH` with
  `<tag> runtime-gone`. Every stop's process is read before the first one is
  continued, so a command that its session ends at the release is no loss. `[quiet]
  hold_runtimes = "off"` (env `IR_QUIET_HOLD_RUNTIMES`) leaves every runtime
  running and only sampled, as native Windows always does. `fleet_codex.py`
  names the `codex exec` process; a Claude Code session names none.
- A call that no hook gates and that stays under `settle_cpu` is not reported.
- A row counts only while its writer lives, by pid and start stamp. The CPU of a
  park that ended by itself is not charged to its lease; a killed park's is not
  either, because it never reaches the tree.

A caller that reads only a profile report's counts, never its timing (the
occlusion fire verifier), runs `ir-run --counts-only <exe> --auto-profile N`.
That launch takes `gpu` in place of `benchmark`: it still serializes with other
GPU users and parks behind a live window, but raises none, so a busy host can
neither refuse nor contaminate it and the dispatcher never waits on it. Its
timing is therefore unguarded, and it always prints `QUIET=unguarded` (never
`refused` or `breach`) with a line saying so, even under an outer hold; the
perf readers already reject that token. `--counts-only` without
`--auto-profile` exits 2 and launches nothing.

A blocking `gpu` / `perf` acquisition retains its consumed contention budget
while parked behind a window, but the park itself does not consume that
budget. A benchmark batch can therefore extend wall-clock queue time beyond
`IR_QUEUE_TIMEOUT`; once it ends, contention resumes against the remaining
budget. With no live window, the same bound and `RESULT=LOCK-FAILED` behavior
apply. CPU acquisition also excludes quiet deferral from its timeout. A
nonblocking request never parks: a live window or a contended lock makes it
fail immediately without leaving a parker. A parker failure fails a blocking
acquisition rather than granting it, since a failed park never proves the
window closed.

Guarded windows share a **budget of closed dispatch**: `[quiet] budget_seconds`
(1,800) in any `budget_period_seconds` (7,200), resolved like the other keys
(env `IR_QUIET_BUDGET`, `IR_QUIET_BUDGET_PERIOD`).

- What is spent is the time the dispatcher's gate was closed (`waiting`,
  `draining`, `held`, `linger`), whoever raised the window. Overlapping windows
  count once, a refused drain counts, and time under the `--quiet-disable`
  switch does not. An unguarded benchmark neither spends the budget nor reads it.
- A requester whose `IR_QUIET_OWNER` names a live lease is refused when none is
  left: exit 75, `REFUSED` with the cause `- budget`, no lock, no window, and one
  stderr line marked `QUIET-BUDGET` with the seconds until some frees. Seconds
  free as they leave the period. An absent or dead requester lease is exempt.
  If the named lease or its liveness cannot be read, the request is refused
  before a window opens. Other leases and their parkers do not decide eligibility.
- A leased requester's window ends when its budget does, at a time fixed when it
  is admitted: the gate opens and parked sessions resume. A call that has not
  reached the hold by then exits 75 as above; a hold still running reads `BREACH`
  with the cause `- budget`, exit 76. The command is not stopped.
- The ledger is one file per window under `quiet/ledger/` in the lock root,
  removed once it is older than the period. A reboot that clears the lock root
  resets the budget.
- A request's budget is read inside the lock `--quiet-enable` holds while it
  removes the switch, so a request admitted as the switch goes on counts the
  whole time it was off. Every host has that lock, native Windows included.
  `--quiet-status` counts outside it: read inside an enable, it counts the time
  only up to the enable's first ledger write. It needs no write access to the
  lock root: where its sweep cannot take the lock, it still reports the window
  and leaves every stop and every dead holder's lease to a reader that can.

`ir-acquire --quiet-report <file> benchmark -- <cmd>` writes the verdict to a
file, as env `IR_QUIET_REPORT_FILE` does: `GUARDED`, `UNGUARDED`, `REFUSED` or
`BREACH`, then one line per cause or exempt sample. A batch keeps its
`quiet.report` at the top of its directory. Each hold has one directory. The
command may create that directory itself. A refusal does not create it, so the
same command can be issued again.

The `[quiet]` values in `concurrency.toml` are stamped on each request so all
readers sharing the lock root agree. `ir-acquire --quiet-disable [reason]`
writes the host-wide kill switch: every later run is unguarded, `--quiet-guard`
included, and a flip during a hold breaches it. That holds when the switch is on
again by the finish: `--quiet-enable` writes `- disabled` to every window that
holds before it removes the switch, and a sweep that lets a stopped runtime go
under the switch writes it first. Where a holding window cannot be told,
`--quiet-enable` exits 1 and leaves the switch off. The switch lives under the
lock root, so a reboot clears it. `--quiet-enable` removes the switch; benchmarks
then follow `[quiet] guard` and `--quiet-guard`. `--quiet-status [--json]`
reports the window state and `guard=on|off|invalid`, what an unflagged
benchmark from the same environment would get (`off` under the switch). In every
state it also gives the budget: `budget_spent=<n>s budget_left=<n>s` on the line,
and `budget_seconds`, `budget_period_seconds`, `budget_spent_seconds` and
`budget_left_seconds` in the JSON.
On native Windows a lease's process tree is the Win32 creator links overlaid
with each runtime's own process table (`<runtime>/usr/bin/ps.exe` for the
lease holder's runtime and the parker's). An MSYS `exec` leaves the new image
under a Windows creator that has already exited, and only the runtime's table
still links it to its shell. A table that cannot be read counts as activity.
The guarantee excludes interactive processes without leases, fleet daemons,
non-fleet work, double-forked descendants, the measurement harness, and the
CPU a native-Windows process spends in a sample interval it exits during,
because Windows process time never absorbs an exited child.

## Signals

The EXIT trap releases every held lock. INT, TERM and HUP end `ir-acquire`
with 130, 143 and 129: a requester still queued never runs its command, and
the no-command hold (`ir-acquire gpu`) exits as soon as the signal lands.
Signals are not forwarded to the wrapped command. A signal that arrives while
a foreground child runs (the command, a retry sleep) takes effect when that
child returns, so a process-group signal or a kill of the command itself is
what stops a running command.

## Acquire-late, release-early

`ir-acquire` wraps a single command and releases on its exit. Don't keep
a perf or GPU lock open across "drafting a PR comment" or "deciding what
to do next" — reclaim per measurement. Letting the wrapping process exit
is the cleanest way to release.

The `optimize` skill, render demos with `--auto-profile`, and
`ir-perf-grid` (sub-task 3) all use `ir-acquire benchmark` to take
`(budget-1)` CPU slots + GPU + perf in one shot for the measurement
window, then release.

## Examples

```sh
# Print the host fingerprint.
ir-host-probe
ir-host-probe --slug                  # just "linux-x86_64-ryzen-7950x-rtx-4080"

# Show what's currently held.
ir-acquire --info

# Take 4 CPU slots for a build.
ir-acquire cpu 4 -- cmake --build build -j4

# Lock the GPU exclusively for a screenshot capture.
ir-acquire gpu -- ./build/IRShapeDebug --auto-screenshot 10

# Heavy-measurement mode — cpu(budget-1) + gpu + perf, all serialized.
ir-acquire benchmark -- ./build/IRPerfGrid --auto-profile 300

# Fail fast on contention instead of waiting.
ir-acquire --nonblock gpu -- ./tool
```

## Tests

```sh
scripts/fleet/tests/test_ir_acquire_concurrency.sh     # lock primitives, PID-death recovery
scripts/fleet/tests/test_ir_host_probe_calibration.sh  # probe JSON + determinism, ir_ref_bench schema
test/tools/normalization_test.sh   # comparator: normalize, fingerprint, gate decisions
scripts/fleet/tests/test_ir_build_record.sh             # build records against real cmake and make
scripts/fleet/tests/test_ir_build_hidden_edits.sh       # edits make alone would miss reach the executable
scripts/fleet/tests/test_ir_build_tree_history.sh       # the same after a failed, raw or unknown earlier build
scripts/fleet/tests/test_ir_build_ninja_tree.sh         # a Ninja tree: refused by name, no Makefile-only retry
scripts/fleet/tests/test_ir_build_outside_outputs.sh    # outputs outside the build directory are left alone
python3 scripts/fleet/tests/test_ir_build_record_stamp.py  # the host's make remakes an output made old
scripts/fleet/tests/test_ir_run_counts_only.sh          # --counts-only: gpu held, no quiet window
scripts/fleet/tests/test_ir_run_exit_code.sh            # self-terminating launch exit verdicts
scripts/fleet/tests/test_quiet_budget.sh                # guarded windows' dispatch budget, --quiet-report
```

The moved suites isolate their own cache, lock-root, quiet-window and display
state, so `bash scripts/fleet/tests/run_all.sh --only test_ir_` is safe from a
fleet pane.

The lock races themselves (two reclaimers, an unstamped creator, the stale
sweep, helper copies of two versions on one lock root) run under FIFO
barriers in `scripts/fleet/tests/test_ir_lock_transfer.sh`, which CI runs
through `bash scripts/fleet/tests/run_all.sh`.

### Interrupted Makefile builds

Foreground, detached and direct `ir-build` calls require Python 3 for the
writer lock. If it cannot start, the build stops before modifying outputs.
All three paths share the build directory's
`.ir-build.lock`. Leave that file in place even when idle. Only success removes
`.ir-build.in-progress`. After a failure or interruption, the next build
(including a regeneration retry) removes generated static libraries listed
by CMake inside the build tree, including LuaJIT. If a LuaJIT source override
puts `libluajit.a` outside the tree, recovery reports it and leaves it to
the owning tree. Make reuses object files and rebuilds archives as needed.
An unsafe or unreadable output list stops recovery. The separate
memberless archive check still runs on configured trees. Raw build commands
do not participate in locking or mark interrupted writes.
