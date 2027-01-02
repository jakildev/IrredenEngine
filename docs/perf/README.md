# docs/perf — perf measurement workflow

This directory holds:

- the **measurement scripts** index for the perf demos (`scripts/perf/`)
- **committed baselines** for major perf phases (e.g. `metal_perf_grid_baseline.md`)
- **per-PR diffs** when an optimization PR captures before/after data

The day-to-day flow is run a matrix on master, run the same matrix on
your dirty tree, diff the two — all three steps are scripts. No GUI
profiler, no per-cell stopwatch.

## The scripts

| Script                                | What it does                                                                       |
|---------------------------------------|------------------------------------------------------------------------------------|
| `engine/tools/bin/ir-perf-grid`       | Canonical perf-matrix runner — wraps `perf_grid_matrix.sh` in `ir-acquire benchmark` and splices `ref_ms` + host fingerprint into `manifest.json`. Calibrates on demand via `ir_ref_bench`. |
| `scripts/perf/perf_grid_matrix.sh`    | The matrix loop — `IRPerfGrid`, `IRLuaPerfGrid`, or the hosted C++/CODEGEN/EVAL comparison across grid and zoom cells. Called via `ir-perf-grid` for CI/perf gating; raw call is fine for ad-hoc local diffs. |
| `scripts/perf/perf_summary.py`        | One-screen markdown summary of a single run                                        |
| `scripts/perf/compare_perf_runs.py`   | Diff two runs as a markdown table for the PR body. Fingerprint-aware: `resolve_baseline` picks `<baseline-root>/<slug>/` for the head's SKU, falling back to a legacy flat root; `resolve_class_matched_baseline` picks the head's calibration class out of a per-capture history root. The root is an argument — in CI it comes from the `perf-baseline` branch, locally it is any directory you pass. |
| `scripts/perf/ci_compare_step.sh`      | The perf gate's PR-path step, extracted from the workflow so it is testable outside Actions. |
| `scripts/perf/ci_scope.py`            | Decides whether a pull request is graded at all, from its changed files. |
| `scripts/perf/build_input_census.py`  | Lists the repository files the gate's build read and fails when `ci_scope.py` does not count one as a build input. |
| `scripts/perf/ci_pair.py`             | Measures base and head again on the same runner: `--confirm` for a red pull request, `--reproduce` when that pair is red too, no argument for the manual diagnostic. |
| `scripts/perf/ci_label_step.sh`        | Keeps `perf:improved` synchronized with the current PR head's verdict. |
| `scripts/perf/tests/test_baseline_layouts.py` | Executed control for baseline resolution + the gate's exit mapping. Runs in Fleet Tests. |
| `scripts/perf/tests/test_baseline_writer.sh` | Executed control for the `perf-baseline` branch writer and the PR-path reader, driving the shipped workflow step bodies against a local bare origin. Same fleet suite. |
| `scripts/perf/check_regression.py`    | CI gate — fingerprint-aware regression check. Same fingerprint → gates; different fingerprint or no baseline → informational. `--baseline-history` gates against the class-matched capture instead of the tip. |
| `scripts/perf/lua_cpp_parity.py`      | Lua-vs-C++ overhead table from a `--target both` run                               |
| `scripts/perf/slow_block_census.py`  | Counts the launches whose frame series carries a block of slower frames, over run directories or the whole `perf-baseline` history (`--history`). Cause: [`hosted-launch-block.md`](hosted-launch-block.md) |
| `scripts/perf/million_controls.py`    | The million control as one interleaved matrix: build tree × stage profiling and present mode × pose, through `repeat_profile.py` |
| `scripts/perf/build_time.py`          | Times the engine build itself, scenario by scenario, in a scratch worktree. Results: [`build-time.md`](build-time.md) |
| `scripts/perf/instruction_count.py`   | Counts retired instructions of fixed-work CPU executables on macOS, and re-checks the decision of that trial. Design: [`instruction-count-tier.md`](../design/instruction-count-tier.md) |

All Python scripts are stdlib-only and run from anywhere in the repo. The
matrix script writes `save_files/perf/<git-sha>[-<label>]/` so multiple
runs coexist without overwriting each other.

## Fingerprinted baselines

CI baselines live on the dedicated **`perf-baseline`** branch, under
`docs/perf/baseline_latest/<host-slug>/` (one subdirectory per host SKU
that has produced a baseline). Each subdir contains:

- `manifest.json` — the canonical baseline run manifest (with
  `calibration` block written by `ir-perf-grid`)
- `host.json` — sidecar with the full `ir-host-probe` output that
  produced the slug
- one `<cell-id>.txt` per matrix cell

Read one without checking the branch out:

```bash
git fetch origin perf-baseline
git ls-tree -r --name-only FETCH_HEAD -- docs/perf/baseline_latest
git show FETCH_HEAD:docs/perf/baseline_latest/<slug>/manifest.json
```

The branch is append-only history — never force-pushed — so a baseline's
provenance stays diffable. `master` carries no CI baselines: it is
protected ("changes must be made through a pull request"), so no workflow
can commit one there (#2817).

The CI gate at `.github/workflows/perf-gate.yml` reads the head run's
slug from `manifest.json.calibration.host_slug` and looks up the
matching baseline. Cross-host runs report informational only.

One slug can cover runner instances of different speeds: the hosted
`epyc-9v74-80` runners split into a fast class (`ref_ms` ~90) and a slow
one (~116) that no `host.json` field tells apart, and the grid runs ~1.45×
slower on the slow class (#3924). So the PR path does not gate against the
branch tip. The reader also materializes every past capture as
`<history>/<slug>/<perf-baseline commit>/`, and the gate picks the most
recent one in the head's class (see the pass/fail rules below).

**Coverage is per-SKU, and the hosted runner pool is heterogeneous.**
Measured over 39 baseline-producing runs (#2817): `epyc-7763` 49%,
`epyc-9v74` 31%, `xeon-platinum-8573c` 18%, `xeon-6973p-c` 3%. A run
whose SKU has no baseline is informational, not a failure — which is why
every PR run echoes `perf-gate: head host_slug=<slug>` in its log and in
the PR comment. Seed a missing SKU on demand:

```bash
gh workflow run perf-gate.yml --ref master     # repeat; SKU assignment is random
```

Expect the first comparisons against a fresh baseline to be noisy — a
baseline is a single `--quick` matrix run, so run-to-run variance can
read as a delta. Tuning `--regress-pct` once several SKUs have history
is deliberate follow-up, not part of the gate's contract today.

## Canonical ritual: before/after a perf change

```bash
# 1. Capture baseline on master before you start.
git checkout master
git pull
scripts/perf/perf_grid_matrix.sh --label baseline

# 2. Switch to your feature branch and run the same matrix.
git checkout claude/my-optimization
scripts/perf/perf_grid_matrix.sh --label head

# 3. Diff. The output is markdown — paste it into the PR body.
scripts/perf/compare_perf_runs.py \
    save_files/perf/<master-sha>-baseline \
    save_files/perf/<head-sha>-head
```

If you only want a quick read on the current state:

```bash
scripts/perf/perf_grid_matrix.sh --quick
scripts/perf/perf_summary.py save_files/perf/<sha>
```

## Matrix size knobs

| Flag       | Cells | Typical use                                  |
|------------|-------|----------------------------------------------|
| `--quick`  | 2     | Smoke test, ~30s total                       |
| (default)  | 12    | Routine PR comparison, ~3 min                |
| `--full`   | 30    | Deep audit, ~10 min                          |

Customize what to vary by editing the matrix arrays at the top of
`perf_grid_matrix.sh` — keep the defaults narrow so PR runs stay fast.

## Repeat a targeted CPU/GPU profile

The [rotation/subdivision audit](rotation-subdivision-audit.md) records the
native timing validity checks, measured matrix and proposed optimization work.

`python3 scripts/perf/repeat_profile.py --output save_files/perf/my-run --
--auto-profile 300 --grid-size 64 --yaw 0.785398` runs the same `IRPerfGrid`
configuration three times through the fleet benchmark lock. It retains fresh
reports, full logs, source state, executable hash and mean/run-range summaries; it fails on a
missing GPU measurement instead of reporting zero cost. Use `--target
IRCanvasStress` before `--` for rotating/attached canvas workloads, with that
demo’s `--auto-profile --auto-screenshot N` exit controls. Canvas stress enables
both CPU and GPU timing for auto-profile.

On Metal these runs are offscreen-paced to the display's refresh interval: an
early frame sleeps to its deadline, a late one does not, and the sleep is the
`offscreenPacing` CPU phase row. Metal wall-frame times taken from 2026-10-04
until that rule changed include one interval on every over-interval frame:
[offscreen-pacing-late-frame.md](offscreen-pacing-late-frame.md).

For the matched SDF authoring comparison, use `--target IRShapeDebug --
--sdf-voxel-scene direct --auto-profile 300 --yaw 0.785398163 --zoom 4
--config-preset configs/perf/sdf-on.lua --sdf-voxel-blockers --no-ao`.
Change only `direct` to `baked` for the other representation. The bounded
adapter accepts fixed yaw and snapped zoom 1/2/4/8/16, with optional blockers,
AO/shadow disabling and offscreen mode. It rejects duplicate flags, live
rotation, screenshot/recording and other scene overrides. Automatic profiling
disables ShapeDebug's culling minimap. Capture beauty images in separate runs.

Pair `sdf-on.lua` with `sdf-off.lua` to measure instrumentation overhead. Off
disables easy_profiler and GPU stage timestamps; frame/system wall timers and
full-frame GPU timestamps remain active. The `IR_PROFILE_SCOPE` CPU histogram
records under `--auto-profile` in both arms and in every build type. Release
compiles the easy_profiler macros out in both arms. The runner fingerprints the
staged base config and selected preset, requires unchanged configuration,
`QUIET=guarded`, a fresh clean report, complete finite frame samples, a steady
window, the requested pose/count/zoom, zero overflow drops and sampled rotated
coverage. GPU stage samples must agree with the chosen timing preset. The
fixture sets ORIGIN pivot mode in source; the report verifies absence of an
explicit focus but does not independently witness ORIGIN mode. CPU profiler
enablement is configuration evidence, not an independently witnessed gate.
This first adapter measures four subjects, not a density scaling qualification.
Separate startup baking/storage from warm frame cost and run both backends
before choosing a representation default.

`python3 scripts/perf/sdf_controls.py --output save_files/perf/sdf-comparison`
runs three alternating-order rounds of the 16 direct/baked × yaw 0/45 × shadows
on/off × timing on/off cases. AO is disabled and voxel blockers remain present.
It reuses the shared matrix runner and summaries, rejects runtime artifact or
configuration drift, and retains each raw report. `--zoom` selects one snapped
scale per matrix. Keep its Debug four-subject results separate from Release,
startup, memory and large-population qualification.

For a fixed CanvasStress camera, use `--sweep-frames 2 480` with
`--auto-screenshot 6`. The runner requires finite yaw samples, unchanged yaw
and all-frame zoom bounds; `--yaw` also fixes the expected angle when supplied.
It rejects a mid-run zoom excursion even if the endpoints match. Actual zoom
can be quantized, so the guard compares rendered scales rather than requiring
the requested fractional zoom. Reports without zoom bounds cannot certify this
lane. Historical IRPerfGrid reports remain readable with endpoint-only checks;
new bounds are checked when present, and malformed bounds fail validation.
Active yaw/pan sweeps, `--full-rotate` and the default screenshot suite remain
moving captures outside the static guard. Translation and pitch/roll are not
witnessed by this check.
The [static-camera smoke report](static-camera-profile/README.md) retains a native
accepted run and describes the deterministic rejection controls.

`--legacy-depth-shadows` on either demo provides the point-caster comparison.
Use the same pose, population and flags in both arms. GPU values are encoder
intervals, not exclusive costs that can always be summed into frame time; see
[the timing contract](../design/gpu-stage-timing-cost-model.md).

The summary carries frame mean, p95 and p99 over all frames, the same three
over the steady frames (the report's `Steady frame time` line, first quarter
excluded) and a tail pooled over every run's steady frames, the full-frame GPU
rows, every GPU stage row the runs share, fixed updates per rendered frame, and
each run's witnessed yaw and per-axis overflow peak and drops. Pose and drops
come from the report's `Run witness` section, which every build type writes,
so a Release run is checked like a Debug one. Dropped overflow entries fail
every run; missing or mismatched poses fail the predictable IRPerfGrid and
static CanvasStress lanes described above. The manifest records the
power source (`host_power`), `host_cpus`, the build tree and its
`CMAKE_BUILD_TYPE`, and per run the start time, battery charge and one-minute
load average and quiet-window result. A reference table requires every run to
be `RESULT=CLEAN` with `QUIET=guarded`; read the reported load range as the
remaining host condition before believing it.

`IRREDEN_BUILD_DIR` selects the tree, as it does for `fleet-build` and
`fleet-run`. The `*-release` configure presets build into `build-release/`
beside the Debug tree:

```bash
cmake --preset macos-release            # or linux-release / windows-release
IRREDEN_BUILD_DIR="$PWD/build-release" fleet-build --target IRPerfGrid
```

Parser regression check: `python3 scripts/perf/test_profile_parser.py`.
Current GPU reports include avg/min/max/sample count; old avg/max reports
remain readable. A row with no writer or no executed work is not proof of a
free feature.

## The million controls

`scripts/perf/million_controls.py` is the objective's headline fixture as one
command: 100³ single-voxel entities in a 128³ pool, zoom 4, FULL subdivision,
frozen wave, at yaw 0°, 45° and a full-turn sweep, with stage profiling on and
off, in every tree named with `--tree` (at least one is required). On macOS a
third arm, `million-profiling-off-blocking.lua`, repeats the profiling-off cases
under Metal's blocking present. Cases run interleaved (forward on odd rounds,
reverse on even) because grouped arms on one host drift by more than the
differences they test; the summary prints per-round means so the drift stays
visible, and the run stops if a binary, the shaders, the runtime scripts or the
power source change under it.

```bash
cmake --preset macos-release      # once; or linux-release / windows-release
fleet-build --target IRPerfGrid
IRREDEN_BUILD_DIR="$PWD/build-release" fleet-build --target IRPerfGrid
python3 scripts/perf/million_controls.py --tree build --tree build-release \
    --output save_files/perf/million-controls
```

[million-controls.md](million-controls.md) holds the reference table later
optimization PRs diff against, with the host conditions it was taken under.

## Config presets

Named, version-controlled test configs live in
`creations/demos/perf_grid/configs/perf/`. Each is a Lua file containing
engine `config` and demo `perf_grid` tables as needed:

```lua
-- configs/perf/zoom8_full_sub4.lua
config = {
    subdivision_mode = "full",   -- "none" | "position" | "position_only" | "full"
    voxel_render_subdivisions = 4,
}

perf_grid = {
    zoom = 8,
    -- Any field from the demo's perf_grid config table is valid here:
    -- mode, grid_size, spacing, wave_amplitude, wave_period_seconds, wave_offscreen
}
```

Apply a preset at the CLI:

```bash
fleet-run IRPerfGrid --config-preset configs/perf/zoom8_full_sub4.lua
```

Priority order (highest wins): CLI flags > preset > `config.lua` defaults.

Sweep a preset directory with the matrix script:

```bash
scripts/perf/perf_grid_matrix.sh \
    --presets creations/demos/perf_grid/configs/perf \
    --label my-branch
```

Relative paths for `--presets` are resolved from the engine root.

### Shipped presets

| File | Description |
|---|---|
| `zoom1_none_base1.lua` | Minimal — no subdivision, zoom=1; fast smoke cell |
| `zoom4_full_base1.lua` | Moderate — zoom=4, full subdivision, base=1 |
| `zoom8_full_sub4.lua` | Heavy — zoom=8, full subdivision, base=4 |
| `zoom16_full_base1.lua` | Extreme zoom / cull-audit at zoom=16 |
| `million.lua` | The million control: 100³ single-voxel entities, `config.voxel_pool_edge = 128`, zoom=4, full subdivision, base=1, stage profiling on |
| `million-profiling-off.lua` | The same scene with `profiling_enabled` and `gpu_stage_timing` off — the arm the 60 fps criterion is read from |
| `million-profiling-off-blocking.lua` | The profiling-off scene with `config.metal_frame_overlap = false`, Metal's blocking present |

A preset may carry a `config` table. `World` overlays its keys on
`config.lua`'s, and the engine's pre-init pass reads it too, so
`voxel_pool_edge` sizes the pool from the preset.

## CLI flags the scripts depend on

`IRPerfGrid`, `IRLuaPerfGrid`, and `IRLuaPerfGridEval` accept these flags
(used by the matrix script). All of these can also be set inside a preset
file (except `--auto-profile`, `--yaw` and `--config-preset` itself) — the
demo-owned ones under the preset's `perf_grid` table and engine-common
overrides under its `config` table:

- `--auto-profile <N>` — collect N frames of timing then exit; writes
  `save_files/profile_report.txt`.
- `--config-preset <path>` — load a Lua preset file (relative to the
  exe directory, or absolute). Applied after `config.lua`, before CLI flags.
- `--zoom <F>` — initial camera zoom (snapped to power of 2 in
  `[kTrixelCanvasZoomMin, kTrixelCanvasZoomMax]`).
- `--subdivision-mode <none|position|position_only|full>` — engine-common; overrides the
  world-config default for the run.
- `--base-subdivisions <N>` — overrides `voxel_render_subdivisions`
  (clamped 1..16 by the render manager).
- `--mode <voxel_set|sdf>` (IRPerfGrid only) — voxel-pool vs SDF-only
  geometry.
- `--grid-size <N>` — overrides the demo's default grid size.
- `--worker-threads <N>` — engine-common (every target has it); overrides
  `worker_thread_count`. `-1` auto, `0` inline-serial (no pool — every
  `IRJob` dispatch on the calling thread), `N` an N-worker pool. The axis
  `--threading-baseline` sweeps; `0` is the serial floor, since a one-worker
  pool still has two executors (enkiTS pumps tasks on the waiting thread).
- `--yaw <radians>` (IRPerfGrid only) — initial camera Z-yaw. The profile
  report witnesses the yaw of the first and last rendered frame and the yaw
  travelled between them, and `repeat_profile.py` fails a static-pose run
  whose witness disagrees. Tables
  committed before the unit fix labelled a 0.785° pose as 45°:
  [perf-grid-yaw-unit.md](perf-grid-yaw-unit.md).
- `--yaw-step <radians>` (IRPerfGrid only) — yaw advance per rendered frame;
  frame N renders at `--yaw + (N − 1) × step`, the same poses in every run.
  `repeat_profile.py` checks the first and last pose and the travelled arc
  from the witness, and the flag pins the yaw pivot at the grid centre, because
  with the default pivot the part of the world a yaw shows depends on how the
  run began: [continuous-yaw-sweep.md](continuous-yaw-sweep.md). It cannot be
  combined with `--auto-screenshot`, whose shot table sets the yaw too.
- `--yaw-first-frame <radians>`, `--capture-frame <N>`, `--default-pivot`
  (IRPerfGrid only) — the pin's control: frame 1 at a pose of its own, one
  screenshot after frame N, and the engine's default pivot under a driven
  yaw. Two first frames give one capture when pinned and two when not. A
  capture puts its readback in that frame's time, so `repeat_profile.py`
  refuses it.
- `--pivot-origin` (IRPerfGrid only) — the same pin for a static `--yaw`, so a
  static pose and a swept one frame the scene alike. `million_controls.py`
  passes it on every arm.
- `--yaw-first-frame <radians>`, `--capture-frame <N>`, `--default-pivot`
  (IRPerfGrid only) — the pin's control: frame 1 at a pose of its own, one
  screenshot after frame N, and the engine's default pivot under a driven
  yaw. Two first frames give one capture when pinned and two when not.

## Voxel cull stats — the "is culling working?" diagnostic

When `gpu_stage_timing` is enabled, compact readback reports unique main-list
candidates (`Visible`), separate shadow candidates (`Feeder`), repeated
per-axis list entries (`AxisEntries`), and the producing dispatch's pool-slot
domain (`Total`, including inactive slots). `Ratio` is
`(Visible + Feeder) / Total`; it is candidate retention, not pixel visibility
or a measurement of Hi-Z rejection alone.

Readback consumes the previous compact dispatch before its shared buffers are
reset, using that producer's route and pool size. It can synchronize with the
GPU, particularly between canvases. Startup and unprofiled dispatches are
excluded; the last pending dispatch is not drained at shutdown.

See [voxel cull work units](voxel-cull-work-units.md) for count semantics,
validation, and the old-report compatibility boundary. Compare matching scenes,
camera poses, subdivision modes, and shadow settings. A controlled culling
on/off pair establishes rejection; screenshots establish that visible geometry
was retained. Neither the candidate ratio nor a single timing run establishes
a frame-time improvement.

## Lua-vs-C++ parity

`IRLuaPerfGrid` mirrors `IRPerfGrid` but drives the scene through the
CODEGEN path instead of hand-written C++ systems. `IRLuaPerfGridEval` uses
the same sources with runtime EVAL dispatch. Comparing them answers: *is the
Lua hot path drifting from the C++ baseline, and what does EVAL cost?*

Run both targets in one pass, then generate the parity table:

```bash
scripts/perf/perf_grid_matrix.sh --target both --label parity
scripts/perf/lua_cpp_parity.py save_files/perf/<sha>-parity
```

The hosted gate also runs `--eval-comparison`, which captures all three
targets at grid 16 plus EVAL at grid 64. After those cells are merged into
the main run, the comparison's `only in head` list includes each new cell's
frame average and p99. Emit its three-way table with:

```bash
scripts/perf/lua_cpp_parity.py save_files/perf/<sha>-ci --eval IRLuaPerfGridEval
```

`lua_cpp_parity.py` prints a markdown table with `ratio = lua_avg /
cpp_avg` and `delta = lua_avg - cpp_avg` per `(zoom, sub_mode,
sub_base)` cell. Cells where the Lua overhead exceeds the threshold
(default 20%) are flagged with ⚠. Paste the output into the PR body
whenever a change touches codegen or the EVAL path. With `--eval`, it prints
the C++, CODEGEN and EVAL averages and both Lua-to-C++ ratios.

Options:

```
lua_cpp_parity.py <run_dir> [--gap-pct N] [--cpp NAME] [--lua NAME] [--eval NAME]
```

- `--gap-pct N` — change the flagging threshold (default 20)
- `--cpp / --lua` — override target names if non-default builds were used
- `--eval` — add the named EVAL target and print a three-way timing table

The matrix script stores each cell under
`target=IRPerfGrid,zoom=…` / `target=IRLuaPerfGrid,zoom=…`, so both
sets live in the same output directory and the parity script can cross-
reference them without a second run directory.

## Committed baselines

When a major phase lands (Phase 1a GPU light volume, T-289 push-at-mutation,
…), commit the matrix output as `docs/perf/baseline_<date>_<phase>.md`
generated via `perf_summary.py`. Subsequent PRs diff against the most
recent baseline. The older free-form file
`docs/perf/metal_perf_grid_baseline.md` remains as historical context.

## CI regression gate

`.github/workflows/perf-gate.yml` wires the matrix into CI:

| Trigger | What it does |
|---------|--------------|
| Push to `master` (perf paths) | Runs the four existing `--quick --target both` cells plus the four-cell EVAL comparison, then appends the result to `docs/perf/baseline_latest/<slug>/` on the `perf-baseline` branch |
| Manual `workflow_dispatch` | Same, on demand — how a missing host SKU gets seeded |
| PR touching perf paths | When the diff holds measured code: runs the same eight cells, fetches the baseline from `perf-baseline`, compares, confirms a red on the same runner, posts a markdown table as a PR comment. Otherwise stops after classification |

The perf paths include the gate's own sources
(`.github/workflows/perf-gate.yml`, `scripts/perf/**`), Lua code generation
(`cmake/lua_codegen/**`), runtime Lua dispatch (`engine/script/**`), and the
Lua perf-grid target (`creations/demos/lua_perf_grid/**`), so changes to any
measured surface exercise the gate. A change of markdown alone does not.
Fleet Tests checks the example command in `scripts/perf/README.md`.

**Pass/fail rules:**

- When a cell's `mean frame avg` regresses by **>10%** against the stored
  capture, base and head are measured back to back on the same runner, and once
  more if a cell of that pair is over 10% too. A cell over it in both pairs
  fails the check. The author must justify or fix before merging. The rule, and
  which pull requests are graded, are in
  [`scripts/perf/README.md`](../../scripts/perf/README.md) "What a red Perf Gate
  means".
- A graded frame `avg` cell earns `perf:improved` only when it improves by
  **>5%** both raw and after applying the head-to-baseline calibration ratio.
  `p99`, GPU-stage, and CPU-system improvements remain informational. Every
  current-head PR run attempts to clear the inherited label immediately after
  checkout and restores it only for that head's passing improvement verdict;
  superseded-head runs leave it alone. Treat the label as meaningful for a
  merged head only after that head's `perf-gate` run has concluded. The
  initial reset tolerates an exhausted GitHub API retry so performance
  measurement can continue; in
  that case the inherited label may remain during the run, but the final sync
  must re-derive it or fail the check loudly.
- The PR run measures the merge ref, so an improvement master gained after the
  capture would read as the PR's own. The improvement is withheld, with the
  reason on the host note's `- attribution:` line, when HEAD is not a
  two-parent merge or an input does not resolve (**attribution
  unavailable**), when the merge's first parent is not on the default branch
  (**stacked**), when the capture's master is not an ancestor of that parent
  (**capture ahead**), or when the `perf-baseline` history holds a master step
  on any slug whose range meets the window and whose frame `avg` improves on
  every cell (**master improved**). A master improvement no capture has
  measured yet is still credited to the PR. Regression grading is unchanged.
- Baseline resolution belongs to `compare_perf_runs.py` alone
  (`resolve_baseline` for the tip, `resolve_class_matched_baseline` for the
  history) — the workflow hands over a baseline *root* and a history root
  and never tests the layout or picks a capture itself. A bash-side layout check is what silently retired the
  gate when T-330 moved the writer to per-slug directories (#2817).
- `check_regression.py` exit ≥ 2 means it could not compare at all. That
  turns the step **red** and posts no comment: an infra failure must not
  read as a perf verdict. This includes a manifest cell whose report is
  missing or does not contain a positive frame-time measurement.
- The matrix itself exits nonzero when any cell produces no report, before a
  push or manual dispatch can replace a measured baseline with an empty one.
  A slug directory filed report-less before that guard existed is purged by
  the writer the next time any SKU files a measured baseline — otherwise the
  exit-2 rule above leaves every PR on that SKU red with no author-side
  remedy.
- The PR gate compares against the most recent capture of the head's slug
  that is **in the head's calibration class**: `ref_ms` strictly within
  1.20× of the head's either way, finished at most 14 days before the head
  started, same `matrix` and `frames`, every cell measured. The comparison
  is raw unless that exact host class has a `CLASS_MATCH_SCALE_FROM` entry and
  its head-to-capture calibration ratio reaches the entry's threshold. That
  path grades frame `avg` as calibration-scaled while p99, GPU-stage, and
  CPU-system marks remain raw. The host note names the rule and the capture
  (perf-baseline commit, master SHA, age, `ref_ms`). With no such capture the gate is informational: exit 0,
  no table, so no `perf:improved`. The next master push on that class files
  one. Normalizing across the class split instead under-corrected it: `ref_ms`
  scales ~1.28× there while the grid scales ~1.45×, which left a neutral PR
  at +12.9 % (#3924).
- Without `--baseline-history` (local runs), normalization weighs the head
  against the **baseline run's own `ref_ms`**, both readings taken on the
  same SKU, so the load factor isolates how contended the machine was.
  `ref_target_ms` (a fixed 50 ms) stays in the manifest and the host note
  as information only: the hosted pool calibrates
  at 59–104 ms, so weighing against the target divided every head by
  0.43–0.85 and no regression below roughly 2× could fire (#3471).
- The PR-path reader takes the seed-new (empty root) path only when
  `git ls-remote --exit-code` confirms `perf-baseline` is absent (exit 2).
  Any other failure to reach the branch — an unreachable remote, a fetch
  that dies after the ref was confirmed present — turns the step **red**
  for the same reason: a baseline that exists but could not be retrieved
  must not read as "nothing to compare against".

`scripts/perf/tests/test_baseline_layouts.py` is the executed control for
all of the above (layout resolution across empty / per-slug / legacy-flat
roots, the exit mapping, and class-matched selection on the #3899 readings), and
`scripts/perf/tests/test_baseline_writer.sh` drives the branch writer and
the PR-path reader against a local bare origin. `test_eval_comparison.sh`
checks the supplemental cell identities, targets, grids, frame count, and
watchdog arguments. `test/tools/normalization_test.sh` covers the calibration
helpers and the gate's decision tree. Fleet Tests runs them independently of the build with
`bash scripts/fleet/tests/run_all.sh --only test_perf_gate_controls.py`.

CI uses 60 frames per original quick-matrix cell (45 post-warmup samples)
with a 300-second watchdog. The matrix measures `IRPerfGrid` first, then
`IRLuaPerfGrid`, at zoom 1 and 4. A supplemental invocation adds the grid-16
C++/CODEGEN/EVAL cells and grid-64 EVAL cell with the bounded frame count in
`scripts/perf/ci_gate.py`. A diagnostic-base dispatch keeps the original four
cells so `ci_pair.py` can build and invoke historical refs that predate the
EVAL target; push and PR gates, and a PR's same-runner pairs, use all
eight cells.
On hosted runner `linux-x86_64-epyc-9v45-96-unknown`, two consecutive probe
runs measured the following frame averages (steady averages in parentheses)
and cell wall times:

| target / zoom | run 1 | run 2 | cell wall |
|---|---:|---:|---:|
| `IRPerfGrid` / 1 | 351.4 ms (273.0) | 277.0 ms (266.6) | 32 s / 21 s |
| `IRPerfGrid` / 4 | 957.4 ms (946.3) | 961.4 ms (953.7) | 61 s / 61 s |
| `IRLuaPerfGrid` / 1 | 280.9 ms (278.5) | 262.8 ms (253.9) | 20 s / 20 s |
| `IRLuaPerfGrid` / 4 | 709.8 ms (700.4) | 708.7 ms (699.0) | 46 s / 46 s |

The four-cell matrices took 2:39 and 2:28, about 66 seconds more than the
two-cell matrix on that runner class. A cell killed by the watchdog writes no
report at all, so the watchdog is sized from the job's headroom rather than
from a frame-time target. The full
run directory, including each cell's `.log`, is uploaded for seven days as
`perf-run-<workflow-run-id>` so a timeout, crash, or display failure can be
diagnosed from the check run.

**Gate script (also usable locally):**

```bash
scripts/perf/check_regression.py <baseline_dir> <head_dir> [--regress-pct N]
# Exit 0: pass. Exit 1: regression detected. Exit 2: usage or measurement error.
```

`check_regression.py` wraps `compare_perf_runs.py` — same args, same
markdown table, but also exits non-zero on regression.

**Host stability note:** GitHub Actions `ubuntu-latest` runners are
shared and can have run-to-run timing jitter of 5–15%. The gate uses
the original `--quick --target both` cells plus the EVAL comparison to cover
all three system-definition paths, and a red has to reproduce on the runner
that read it. If the gate still produces false positives, lower `--regress-pct` conservatively or
migrate to a dedicated self-hosted Linux runner for stability.

**No baseline yet?** The gate posts a "no baseline" comment and exits
clean. A perf-relevant master push or manual dispatch seeds that host on the
`perf-baseline` branch.

## GPU timing implementation note

The current GPU timings use async `GL_TIMESTAMP` / `MTLCounterSample`
queries (see T-310). The original `glFinish()`-style synchronous
bracketing added per-frame overhead — keep `gpu_stage_timing` off in
shipping builds, on during a matrix run.

## Fixed-scene zoom control

`rotation_controls.py --suite zoom` holds a solid 32³ voxel scene, zero wave
amplitude and explicit origin pivot fixed, hides the profiler overlay, and
crosses yaw 0°/45°, zoom 1/4 and subdivision mode none/full (base 1).
It separates zoom-dependent visibility from subdivision work; it is a small
control, not a million-entity throughput qualification. Two rounds reverse
the case order; three are the default.

```bash
python3 scripts/perf/rotation_controls.py --suite zoom --rounds 3 --frames 300 --output /tmp/zoom-control
```

The summary separates all-frame and warmup-excluded wall time from the GPU
envelope. The envelope includes stalls; sampled stage means are not additive
frame totals. Raw reports retain CPU systems, update counts and overflow
witnesses. Use the million controls above for scale and continuous yaw.

Results and the finite shadow-index follow-up: [rotation, zoom and index audit](shadow-index-audit.md).

## Moving-camera density controls

`rotation_controls.py --suite motion` holds 262,144 voxel entities and an
explicit origin pivot fixed while comparing cardinal, diagonal and continuously
yawing views. It crosses a solid block and a frozen per-cell wave with base
subdivisions 1/4 at zoom 1 and base 4 at zoom 4. The wave changes static geometry;
only the camera moves. The sweep samples one turn without duplicating its endpoint.

```bash
python3 scripts/perf/rotation_controls.py --suite motion --rounds 3 --frames 180 --output /tmp/motion-density
```

`budget-summary.md` reports post-warmup p95/p99, frames exceeding 1000/60 ms,
and maximum overflow entries/drops. The usual report retains GPU scopes and
all-frame means. Runtime binary, shaders, scripts, render experiment settings,
and power source must agree across the matrix. Actual requested/effective
subdivisions and overflow pressure still need interpretation from the reports
and logs; a solid block can have no overflow despite its entity count.

The [retained 54-run matrix](motion-density-controls/README.md) separates solid
surface masks from dense overflow pressure and records the remaining rotation
and cardinal high-density budget failures.

## Analytical-box indexing controls

`python3 scripts/perf/box_shadow_controls.py --rounds 3 --output /tmp/box-controls`
sweeps caster span and coincident caster count through the existing repeat runner.
It retains fresh GPU reports and captures; the controls isolate analytical-box
pressure, not million-entity throughput. [Method and results](box-shadow-index-lanes.md).
