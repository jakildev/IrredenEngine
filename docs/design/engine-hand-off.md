# Engine hand-off — suspend, run a child, resume

`IREngine.handOff` lets a running creation hand the machine to a second run of
an engine executable and come back when it exits. An editor's "take" button is
the motivating caller: write the configuration, launch the same executable in
its take mode (its own window layout, resolution and recording), and resume the
editor afterwards. Lua surface summary: [`engine/script/CLAUDE.md`](../../engine/script/CLAUDE.md)
§"Engine service bindings".

## The call

```lua
local r = IREngine.handOff{
    argv = { "IRMyCreation", "--auto-record", "600" },
    resume = true,
    releaseMidi = true,
}
-- r.ok, r.supported, r.exitCode, r.verdict, r.error, r.midiLost
```

- `argv` is a non-empty dense array of strings: the child's `ir-run`
  arguments, executable name first. Each element reaches the child as one
  argument; nothing is joined into a shell command.
- `resume` defaults to `true`; `false` raises. Replacing the parent for good
  is a different lifecycle, not an alternate meaning of this call.
- `releaseMidi` defaults to `false`. When true, the parent stops its MIDI
  clock, closes every MIDI endpoint for the child, and restores each endpoint
  into its existing logical handle before returning. `midiLost` is the dense
  list of endpoint names that did not return.
- `argv[1]` is a target name, not an `ir-run` option. The wrapper receives
  `--` immediately before it. When C++ configured a tool root, the child build
  tree is fixed at `<toolRoot>/build`; Lua cannot choose another directory.
- A non-table argument, a missing / empty / sparse / non-string `argv`, an
  element holding a NUL byte (the OS would truncate it), a non-boolean
  `resume`, and a call off the main thread all raise before anything is
  drained or released. The C++ `runHandOff` refuses a NUL byte the same way.
- `ok` is true only when the child started and exited 0. A spawn failure or a
  non-zero exit returns `supported = true`, `ok = false`, the reading in
  `error` / `exitCode`, and the parent resumes.
- C++ callers use `IREngine::handOff(HandOffRequest)` (`ir_engine.hpp`).
- A hand-off raises while a tool spawned through `IREngine.spawnTool` is still
  running. The tool must exit or be killed before the hand-off; refusal occurs
  before the GPU drain and before any child process starts.
- With a configured tool root, hand-off requests
  `<toolRoot>/build/ir-run-results/<target>.last.json`; `r.verdict` is the
  parsed `RESULT=` class, or nil when no result file was written. When that
  file says the dynamic loader stopped the child, `r.error` is
  `missing library <file name>`; a lease that could not be reacquired still
  wins. Without a
  tool root, the child inherits `IRREDEN_BUILD_DIR` and no result file is
  requested.

## The sequence

`runHandOff` (`engine/world/src/hand_off.cpp`) runs a fixed order:

1. validate the request and the wrapper capability;
2. drain the GPU — `RenderDevice::finish()` (`glFinish`; Metal commits and
   waits on the frame command buffer);
3. when requested, stop the MIDI clock, send All Notes Off, and close MIDI
   inputs and outputs;
4. release the `ir-run` gpu lease when this run holds one;
5. with a tool root, launch `ir-run --build-dir <toolRoot>/build --result-file
   <path> -- <argv...>`; without one, launch `ir-run -- <argv...>`; then
   block in the OS wait (`posix_spawn` +
   `waitpid`, or `CreateProcessW` + `WaitForSingleObject`), stdio inherited so
   the child's `ir-run: RESULT=` line lands in the parent's log;
6. reacquire the lease;
7. restore MIDI endpoints, then re-baseline the clock
   (`TimeManager::resumeAfterSuspend`) and return.

MIDI restoration is scope-bound and runs exactly once after closure even when
lease release, child start, child exit, or lease reacquisition fails. A clock
stopped by the bracket stays stopped.

Drain precedes release on every path: a release followed by a drain would let
the child link shaders while the parent still has GPU work queued, the
cross-process driver stall the gpu lock exists to prevent
([`.claude/rules/engine-process-launches.md`](../../.claude/rules/engine-process-launches.md)).

The call is synchronous on the main thread, so no update or render runs while
it blocks; the parent keeps its window and GL / Metal context, and the last
presented frame stays on screen. Input aimed at the parent during the wait is
queued by the OS and delivered when the loop resumes.

**Lease lost.** If the reacquire fails (its queue timeout, or the owning
`ir-acquire` died), or the release fails with any status but 78, the parent must
not render without the lock: `World` records the loss, `runMainLoopFrame` runs no
further update or render, and `gameLoop` leaves through `end()`.

**Clock.** Without the re-baseline the whole hand-off interval would arrive
as UPDATE lag (a clamped catch-up burst) and as one RENDER delta. The resume
drops pending catch-up ticks to the one in flight and restarts both marks.

## The wrapper side

`ir-run` exports what the engine needs; without it the call is inert:

| Variable | Set by | Meaning |
|---|---|---|
| `IR_RUN_WRAPPER` | `ir-run` | canonical wrapper path the child launches through |
| `IR_RUN_BASH` | `ir-run`, native Windows | the bash that runs the extensionless wrapper |
| `IRREDEN_BUILD_DIR` | `ir-run` | the build tree the child resolves its executable in |
| `IR_RUN_RESULT_FILE` | caller | fallback path for the JSON verdict file |
| `IR_RUN_LOCK_TOKEN`, `IR_ACQUIRE_TOOL` | `ir-acquire gpu` / `benchmark` | the gpu lease and the tool that lends it |

The gpu lock belongs to the `ir-acquire` shell, not to the engine, so the engine
lends it through `ir-acquire --lease-release <token>` and takes it back with
`ir-acquire --lease-reacquire <token>`, each a short-lived control process. The
lease record (`$IR_LOCK_ROOT/leases/<token>/`) names the owner; every transition
re-verifies that owner is alive. The control process holds the lock under its
own pid while it frees it, or waits for its turn, and restamping it to the owner
is the last thing a reacquire does to it, so an owner killed part way never
costs the next holder its lock, also when that holder runs an older copy of the
tool. A release that cannot free the lock for older copies too restamps it to
the owner, and the lease stays held. When it can do neither within three passes,
the lease is lost: current copies can take the lock at once, and older ones when
the owner has exited. A failed release exits 78 only after a check that the live
owner still holds the lock, and only then may the parent render on. Every other
status leaves that open: a signal can stop the release after the lock has left
the owner, and a process killed on Windows ends with 1, like an ordinary failure.
A reacquire that times out without the lock exits 1. Double transitions, an
unknown token and a dead owner are refused without touching the lock, and exit 1
as well. The owner's exit trap takes the same mutex that serializes
the transitions before it drops the lease and releases its locks, so a
transition already past its checks finishes against a live owner and cannot free
a lock a contender took after the owner left. Once released, the parent's
`IR_ACQUIRE_HOLDER_PID` no longer owns `gpu/lock`, so the nested `ir-run` queues
on its own lock instead of riding the inherited hold. `ir-run` passes a token
only to a run its lock covers.

A run with no gpu lease (macOS interactive runs, `IR_RUN_GL_EXCLUSIVE=0`) still
drains and launches through the wrapper. Outside `ir-run` the call logs one
notice and returns `ok = false, supported = false` with no drain, no child, no
lease change.

Every printed result class can also be persisted with `ir-run --result-file
<path>` or `IR_RUN_RESULT_FILE`. The wrapper creates the parent directory and
writes `{ verdict, exe, exit, signal, argv, at }` atomically. The stdout line
remains the compatibility surface for existing consumers. A `CRASH` the dynamic
loader caused adds `reason=missing-library library=<file name>` to the line and
the same two string fields to the file. It is read from the loader's message on
stderr together with its exit status (macOS dyld 134, glibc 127), never from the
status alone. The message must name the launched program, by pid or by name, and
be all it wrote to stderr: the loader stops a program before `main`, so a parent
that launched another program, even one of its own name, has written more. It
must also say the file is absent. Native Windows names no library.

## Constraints

- **Only the gpu lease is lent.** A benchmark parent keeps its cpu and perf
  locks, so a child argv carrying `--auto-profile` is refused before anything
  is released (it would queue on the parent's own locks).
- **Audio stays open; MIDI release is opt-in.** Without `releaseMidi`, the
  parent retains its MIDI ports. With it, logical handles remain reserved and
  restoration matches exact endpoint name plus same-name occurrence. Windows'
  in-box USB-MIDI class driver is single-client for measured devices, while
  vendor drivers may permit multiple clients.
- **Native Windows ghosting.** A window that stops pumping messages for 5 s is
  marked "(Not Responding)" and DWM swaps it for a ghost whose close ends the
  process (`ir-run` reports that as `RESULT=HOST-CLOSED`). The launcher calls
  `DisableProcessWindowsGhosting()` before the wait, so the last frame stays
  and no close prompt appears. macOS shows the beachball over the parent; it is
  cosmetic.
- **Window mode under the fleet.** `fleet-run` marks a run unattended, so
  `ir-run` defaults it to `offscreen` unless `--window-mode normal` follows the
  executable. The child inherits that marker and the parent's
  `IR_WINDOW_MODE`; pass `--window-mode` in the child `argv` to choose its mode.

## Validators

- `ctest --test-dir build -R HandOff` — the controller sequence and failure
  arms with a stub platform (`test/world/hand_off_test.cpp`), the frame seam,
  the Lua binding (`test/script/lua_engine_hand_off_test.cpp`) and the clock
  re-baseline (`test/time/time_manager_hand_off_test.cpp`).
- `bash scripts/fleet/tests/run_all.sh --only ir_run_handoff_lock` — the real
  wrapper lending its lock to one nested `ir-run` and taking it back.
- `bash scripts/fleet/tests/run_all.sh --only ir_run_result_file` — CLEAN,
  CRASH, ALIVE-TIMEOUT and TERM-IGNORED stdout/JSON verdict parity;
  `ir_run_loader_stop` covers the loader reason in both.
- `fleet-run --timeout 120 IRLuaWidgetsDemo --hand-off-fixture auto` — the
  round trip end to end: `LUA_WIDGETS HANDOFF before` and `resumed` print equal
  `frame=` / `tick=` readings, the child's verdict, then the parent's.
