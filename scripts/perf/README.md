# scripts/perf — perf matrix, comparison, and the perf gate

## Explicit capacity envelope

`capacity_envelope.py` executes the checked-in
`capacity_envelope.json` specification into one platform-specific output root.
It composes the million, rotation, surface-lighting, and private-canvas controls
without merging Metal and OpenGL results. Hardware, backend, power/thermal state,
Release build, resolution, populations, visibility, canvas area, subdivision,
shadows, and overflow budgets stay explicit. Use `--dry-run` to inspect the exact
commands before reserving a quiet host. Timed results do not replace the separate
prepass-rejection, receiver-shadow, and crowded-overflow oracles.

The benchmark quiet guard is off by default (`[quiet] guard`,
[`engine/tools/README.md`](../../engine/tools/README.md)), so a bare
`ir-acquire benchmark` or `ir-run --auto-profile` reports `QUIET=unguarded`.
`capacity_envelope.py` and `repeat_profile.py`'s shape scenes accept only
`QUIET=guarded` runs. Capture ownership and evidence rules are in
[`VALIDATION-PERF.md` § Timing captures](../../docs/agents/VALIDATION-PERF.md#timing-captures).
A hand-wrapped command uses `ir-acquire --quiet-guard benchmark -- …`.
`--quiet-guard` on `repeat_profile.py`, `stage_capture.py`, `ir-perf-grid` or any
driver here that launches `repeat_profile.py` does the same without a prefix, for
the launches that tool makes and nothing else; a run or hold that then reads
unguarded is a failing exit. The verdict is in every record: `runs[].quiet` in a
`repeat_profile.py` manifest, `guard.outcome` in `stage_capture.py`'s
`report.json`, and `quiet.report` at the top of an `ir-perf-grid` matrix or of a
hand-wrapped batch (`ir-acquire --quiet-report <dir>/quiet.report`). Inside a
hand-wrapped hold each run reads `unknown` and the hold's record speaks for it.

The [current qualification](../../docs/perf/capacity-envelope/README.md) records
the measured Metal shortfall and the still-unqualified Windows/OpenGL row.

`perf_grid_matrix.sh` drives `IRPerfGrid` across a matrix of cells and writes
`save_files/perf/<sha>[-<label>]/` (one `<cell>.txt` profile report per cell
plus `manifest.json`). `ir-perf-grid` (`engine/tools/bin/`) is the entry point:
it holds `ir-acquire benchmark` around the whole matrix, captures an
`ir_ref_bench` reading, and splices a `calibration` block — `ref_ms` and the
`ir-host-probe` fingerprint (`host_slug`) — into the manifest.
`compare_perf_runs.py` diffs two runs; `check_regression.py` is the gate.

## Portable committed captures

Runtime logs and generated presets keep real paths while a capture is running.
Before committing a capture or evidence directory, normalize its text files:

```bash
python3 scripts/portable_paths.py --in-place <capture-or-evidence-directory>
git add <capture-or-evidence-directory>
python3 scripts/lint_home_paths.py
```

After normalization, regenerate any manifest hashes and byte counts that cover
rewritten files before staging them.

Paths inside the producing checkout become `<worktree>/<relative path>`;
other home-relative paths become `<home>/<relative path>`. Binary and compressed
artifacts are left unchanged. `repeat_profile.py` makes its serialized manifest
portable directly; tools whose commands, logs, or presets must stay executable
during capture use this commit-normalization boundary. The lint scans Git-tracked
files, so stage new capture files before running it. A missing normalization path
is an error, and directories named `.git` are never rewritten.

`--demo-arg <arg>` (repeatable) appends its values, in order, to every
matrix-mode cell's demo arguments and records them in the manifest as
`demo_args`; `--presets` and `--threading-baseline` reject it. The default scene
never rotates the camera, so a per-axis kernel is idle in it: a reading for one
needs `--demo-arg --yaw --demo-arg 0.35` on both runs. Runs whose manifests
carry different `demo_args` lists (order included; a manifest without the key
ran none) are never graded against each other: `compare_perf_runs.py` and
`check_regression.py` print both lists and grade no cell, and
`--baseline-history` rejects such a capture as `different demo arguments`.

## Surface-lighting scene controls

```bash
ir-acquire --quiet-guard benchmark -- python3 scripts/perf/surface_lighting_controls.py --output /tmp/surface-lighting-controls
```

The fog-free `IRCanvasStress` matrix compares cardinal and continuous-yaw GRID
receivers at zoom 1/4 with 0/8/16 coincident distant source casters. Shadows-off
and unlit pairs keep the geometry and camera fixed. By default every case enables
the `IR_PERAXIS_SURFACE_LIGHTING=1` experiment, recorded in its manifest.
The eight-caster pair also runs at subdivision 4 at both zooms.
Completed `cardinalSurfaceFb`
or `perAxisSurfaceFb` GPU samples are required in every lit report; unlit controls
must have neither. This certifies the selected draw path, not pixel coverage or
shadow correctness. The independent receiver-polygon and crowded-overlap
diagnostics own those checks.
The usual `IRPerfGrid` fog pipeline disables surface lighting, so its perf gate
does not qualify these paths. `--fog-reveal <radius>` instead fogs the main canvas
outside an analytic disc about the origin: every arm must then complete
`fogToTrixel` samples, and a surface-off cardinal arm must keep the compute
`trixelToFb` route. `--no-stage-timing` is the instrumentation control: it records
wall-frame timing with GPU stage timestamps off and skips the route checks, so
pair it with a timed matrix of the same arms.

Use `--adoption-matrix` to compare all four explicit surface-lighting 0/1 ×
visibility-prepass 0/1 arms. Repeated `--case` arguments select a bounded subset,
for example `--case per-axis-zoom1-overlap0 --case per-axis-zoom1-overlap16`.
Every arm overrides ambient values of both switches and disables visibility
statistics to keep diagnostic readbacks outside the timed window. The manifest
must match the requested arm; all other rendering environment, power-source and
runtime artifact identities must agree across the matrix. Missing rounds fail.
Surface-off intermediate-yaw arms require completed compute lighting and scatter
samples; surface-on arms require continuous surface samples without compute
relighting. Cardinal receiving remains active for either surface-switch value.
The combined surface timer does not independently prove prepass execution:
capture its `VISIBILITY-PROBE` counters in a separate untimed stats-enabled run,
alongside inactive surface-off and prepass-off controls.

`--scene grid-overlap` instead selects frozen `maingrid,gridspin,floor` GRID
receivers under explicit oblique sunlight. Its eight cases span yaw 0/0.6,
zoom 1/4 and base subdivisions 1/4; `--adoption-matrix` expands these to 32 arms.
For a bounded comparison, select `--case per-axis-zoom4-receivers-subdiv1`.
Case names belong to their scene; mismatched selections fail before launching.
The default `shadowbox` scene retains its original 20 cases.
The [untimed GRID controls](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/grid-receiver-prepass/README.md)
show real fragment rejection with identical prepass-off/on images. Identical
images and counters across the two subdivision settings limit that fixture's
ability to characterize subdivision scaling; they do not qualify throughput.

Results retain runtime fingerprints, pose/overflow witnesses and
forward/reverse rounds through `repeat_profile.py` and `profile_matrix.py`.
Each run uses `--profile-frames 360` (override with the driver's `--frames`)
and exits without screenshots. The runner rejects incomplete frame series,
incorrect pose sample counts and capture flags combined with this mode.
Visual evidence must be captured separately, outside the timed window.
Metal offscreen pacing stays on: a frame finishing before its refresh-interval
deadline sleeps to it, a late frame does not, and the sleep is the report's
`offscreenPacing` CPU phase row ([offscreen-pacing-late-frame.md](../../docs/perf/offscreen-pacing-late-frame.md)).
The outer benchmark wrapper's successful quiet verdict is required even when
all individual reports validate. A quiet breach invalidates throughput claims.
The matrix reports full-frame tails and sampled GPU invocation means separately.
Its overflow column is the per-axis raster overflow witness, not sun-face tile
completeness. Cull counts are averages over canvas samples, not unique scene
entity totals; adding private canvases can lower that average.
It does not certify million-entity throughput or treat a fast incomplete shadow
query as correct. Use a new output directory and a configured, freshly built
`IRCanvasStress`.

## Native finite-shadow query probe

On macOS:

```bash
IR_QUIET_REPORT_FILE=/tmp/sun-query-probe.quiet ir-acquire --quiet-guard benchmark -- python3 scripts/perf/sun_query_probe.py --output /tmp/sun-query-probe
```

This measures the production cascade sampler against
complete 64-entry inline and 256-entry spill lists. Five controlled cases
separate envelope misses, footprint misses, behind-receiver faces, and first/
last blockers. Every receiver's shadow result is checked; a separate diagnostic
dispatch checks every visit/miss/blocker counter. Timed shaders disable counters.

The reported time is the GPU span of an eight-dispatch command buffer divided
by eight, including dispatch ordering. Exhausted queries also execute empty-map
fallback. These are specialized, coherent single-tile samples: fixed normal,
basis, scale, throw and receiver kind permit compiler simplification. They do
not measure index construction, rasterization, cache diversity or frame rate.
Use them to select hypotheses, then qualify changes in native demo workloads.
Warmup runs for at least three seconds and two full fixture rounds; all rounds
alternate forward/reverse case order. `--warmup-seconds` adjusts the duration.
Inspect sample order for drift even when the quiet-window check passes. Output
retains every sample, expanded shader/launcher source and hashes; the directory
must be empty. Portable fixture and corruption controls live in
`scripts/tests/test_sun_query_probe.py`. Preserve the wrapper exit status and
quiet report alongside results: the wrapper checks coverage after the probe
exits. Only a zero wrapper exit with `GUARDED` qualifies quiet-host evidence;
a results file alone does not.

For native correctness without performance measurement, use `ir-acquire gpu --
python3 scripts/perf/sun_query_probe.py --validate-only --output
/tmp/sun-query-validation`. This checks both shader variants and all ten cells,
but records no timing samples and makes no quiet-host claim.

## Finite-shadow hierarchy probe

`sun_hierarchy_probe.py` validates GPU construction and traversal over captured
finite-quad pools. `--spatial` adds GPU Morton ordering through the shared
per-axis sorter; `--measure` times construction and reference-free queries
separately and requires `ir-acquire benchmark`. The
[experiment and replay instructions](../../docs/perf/sun-spatial-hierarchy/README.md)
describe the controls, batching and limits. This diagnostic does not change
production shadow routing or qualify frame throughput.

`--query-side 257 --repeat-queries 1` submits 66,049 distinct positions rather
than repeating the default 17×17 grid. Both sample the closed sun-UV square
[-12, 12] at depth 2; this remains a planar synthetic workload, not captured
screen receivers. The report records the side length, distinct count and repeat
count. Side lengths are 2..513, repetitions are 1..1024, and the combined query
count is capped at 1,048,576. Compare ordered/unsorted variants with identical
grids and retain quiet-window qualification; a denser grid alone proves no gain.

## Sun record-loss stability

`sun_record_loss_stability.py capture <fixture> --launches N --raw <dir>`
launches a fixture through `fleet-run` and keeps one `--sun-face-index-probe`
CSV per shot. `compare` then counts the lost-tile sets that differ between
captures, within a run and across launches, and the exact-RGB pixels that
differ inside the receiver crop. `canvas-frozen` reading one distinct set and
zero changed pixels is the gate for deterministic record admission. The
[fixtures, results and replay](../../docs/perf/sun-record-loss-stability/README.md)
describe the scene and its limits. It is a capture-frame tool, because the
probe stalls the GPU, and it does no timing.

## Verdicts are per fingerprint

`check_regression.py <baseline_root> <head_dir>` resolves
`<baseline_root>/<head host_slug>/`. A same-slug tip baseline gates (raw
deltas, or load-normalized when the head's `ref_ms` is at least
`LOAD_FACTOR_TRUST_NORMALIZED` times the baseline's). History mode normally
grades a class-matched capture raw. On a host listed in
`CLASS_MATCH_SCALE_FROM`, a head at or above the listed calibration ratio
instead grades only frame `avg` on `head mean × capture ref_ms / head ref_ms`;
p99, GPU-stage, and CPU-system marks stay raw. A different slug or no baseline
is informational and exits 0. A perf verdict therefore says nothing about a
host whose slug has no baseline.

Each cell is graded only against a capture of the same workload. The target
records its resolved scene as `Workload: <scene and key=value settings>` in the
cell report. When both reports carry that line and its value differs, the
comparison lists both values and leaves the cell ungraded for regressions and
`perf:improved`. If either report predates the line, the cell is graded as
before.

The `perf:improved` verdict is narrower than regression grading. Only a
graded frame `avg` cell contributes, and it must clear the improvement
threshold both raw and after multiplying the head by the capture-to-head
calibration ratio. That ratio can only withhold the label and applies on every
host class; `p99`, GPU-stage, and CPU-system marks remain informational.

On the PR path the improvement must also be attributable to the PR. The run
measures the merge ref, so the head carries every master commit between the
capture's master `k` and the merge's first parent `m`.
`check_regression.py --attribution-base m --attribution-trunk origin/<default>`
writes no improved cells for the first of these that holds:

1. **attribution unavailable**: HEAD is not a two-parent merge, or `m`, `k` or
   the trunk does not resolve to one commit;
2. **stacked**: `m` is not on the trunk, so the run measured a base branch's
   unmerged changes;
3. **capture ahead**: `k` is not an ancestor of `m`;
4. **master improved**: some capture in the history (any slug) and its
   class-matched predecessor form a step whose master range meets `k..m` and
   whose frame `avg` improves on every common cell, raw and calibrated.

The host note's `- attribution:` line names the reason and, for a master step,
its slug, both masters and the per-cell deltas. A master improvement that no
capture had measured when the run read the history is still credited to the
PR.

`replay_attribution.py` re-grades a rule change over the gate's own PR
comments. It fetches the class-matched comments in a `--since`/`--until`
window, resolves each merge ref's first parent through the API, and runs
`resolve_attribution` against the `perf-baseline` history as each run could
see it (captures committed at or before the comment). It prints the reason
totals for every row and for the rows whose frame `avg` would have earned the
label; `--stale-master` / `--stale-after` tally a known set of stale captures.
Run it from a checkout with `origin/master` and `origin/perf-baseline` fetched.

| Host class | `CLASS_MATCH_SCALE_FROM` | Evidence and limit |
|---|---:|---|
| `linux-x86_64-xeon-platinum-8573c-unknown` | 1.10 | Seven PR heads at or above the threshold, on six changes against two captures: scaling puts all 14 frame-average cells inside the 10% gate. The median residual is -1.5% at zoom 1 and -3.4% at zoom 4, so a zoom-4 regression on a runner near 1.17× needs about 13.5% to fail. |

A host class with no entry is graded raw. A class gains an entry only from its
own heads at or above the proposed threshold when every scaled frame-average
delta lands inside `--regress-pct`; evidence from another SKU is not enough.
The table deliberately has no `epyc-7763-64` entry: its 159-head corpus reaches
only a 1.082 ratio and shows no frame-time signal over that measured range.

Baselines live on the `perf-baseline` branch under
`docs/perf/baseline_latest/<slug>/` (`manifest.json`, `host.json`, one
`<cell>.txt` per cell). List them with
`git ls-tree origin/perf-baseline docs/perf/baseline_latest/`. There are two
sources:

- **Hosted Linux runners** (`linux-x86_64-*`): `perf-gate.yml` writes these on
  every master push that touches the gated paths. It preserves the 4-cell
  `--quick --target both` matrix at 60 frames (`IRPerfGrid` first, then
  `IRLuaPerfGrid`, each at zoom 1 and 4), then merges a supplemental capture:
  C++/CODEGEN/EVAL at grid 16 and EVAL at grid 64. The EVAL executable is
  `IRLuaPerfGridEval`; its bounded frame count lives in `ci_gate.py`.
- **The Windows ship host** (`windows-x86_64-ryzen-9-5950x-rtx-3060-ti`: Ryzen
  9 5950X, RTX 3060 Ti, MSYS2 mingw64, `windows-debug`): seeded by hand with
  the procedure below, using the default 12-cell matrix at 300 frames. No CI
  runner has this fingerprint, so only a run on that machine compares against
  it.

## Read GPU stage rows as exclusive time

The `--- GPU stage timing ---` section carries two figures per stage.
`Avg(ms)` / `Min(ms)` / `Max(ms)` / `Samples` are exclusive time, the time the
stage's own encoders were executing: the stage's cost. `Window(ms)` runs from
the stage's first encoder start to its last encoder end and includes other
stages' work. `WindowOnly` counts invocations that resolved a window only (a
stage with more encoders than its sample capacity); a row marked `window-only`
has no cost figure. The `Exclusive sum:` line puts the sum of the exclusive rows
beside the mean `commandBufferSpans`. The reading rules are in
[`docs/design/gpu-stage-timing-cost-model.md`](../../docs/design/gpu-stage-timing-cost-model.md#reading-rules).

`parse_report` reads `gpu_stages[*].avg_ms` as the stage cost in both report
generations. A report with a `Format: exclusive+window` line gives exclusive
time, `window_ms` and `window_only`, and sets `gpu_stage_format` to
`exclusive+window`. An older report has no `Format:` line: its rows are windows,
`gpu_stage_format` is `window`, and the window fields are `None`. Window-only
rows are kept in `gpu_window_only_stages`, out of `gpu_stages`.
`compare_perf_runs.py` prints the stage deltas of a cell whose two reports
differ in format without regression or improvement marks. `repeat_profile.py`
and `profile_matrix.py` label older-format stage rows `(window)`.
`repeat_profile.py` also summarizes the exclusive sum. Executor:
`python3 scripts/perf/test_profile_parser.py`.

## Interleaved stage capture

A PR's speed reading is one capture under the ownership and evidence contract
in [`VALIDATION-PERF.md` § Timing captures](../../docs/agents/VALIDATION-PERF.md#timing-captures).
A plan's speed criterion names the configurations that dispatch the changed
code. `stage_capture.py` runs a base and a head checkout over those
configurations, interleaved, inside one `ir-acquire benchmark` hold, and reads
the GPU stage table per cell:

```
python3 scripts/perf/stage_capture.py \
  --base ~/src/IrredenEngine/.claude/worktrees/base-tree \
  --head ~/src/IrredenEngine/.claude/worktrees/head-tree \
  --config default \
  --config sdf --demo-arg --mode --demo-arg sdf \
  --config sdf-yaw --demo-arg --mode --demo-arg sdf --demo-arg --yaw --demo-arg 0.35 \
  --config census --demo-arg --yaw --demo-arg 0.35 \
      --render-env IR_PERAXIS_OVERFLOW_CENSUS=1
```

A configuration outside `IRPerfGrid` names its executable and the rows the
capture is for:

```
python3 scripts/perf/stage_capture.py \
  --base ~/src/IrredenEngine/.claude/worktrees/base-tree \
  --head ~/src/IrredenEngine/.claude/worktrees/head-tree \
  --rounds 6 \
  --config canvas-image --target IRShapeDebug --stage canvasDraw \
      --demo-arg --canvas-image-sample --demo-arg --canvas-image-pan \
  --config particles --target IRGpuParticles --stage updateGpuParticles \
      --demo-arg --particles --demo-arg 1048576 \
  --config world-placed --target IRCanvasStress --stage bakeSunShadowMap \
      --demo-arg --zoom --demo-arg 1 --demo-arg --no-auto-rotate \
      --demo-arg --no-spin --demo-arg --legacy-depth-shadows \
      --demo-arg --only --demo-arg canary
```

- **Checkouts.** Each is a built Debug checkout with its tree at
  `<checkout>/build`; nothing is built. Both may name the same checkout, an
  A/A control the report flags. Every run uses this checkout's
  `perf_grid_matrix.sh --quick` (zoom 1 and 4) from the side's checkout with
  `IRREDEN_BUILD_DIR` set to the side's tree; a run whose cell log names
  another tree fails. `IRPerfGrid` is the default target and keeps this
  matrix unchanged. Any other `--target` runs one cell through `fleet-run
  <target> --auto-profile <frames>` with stage timing enabled. A target is
  resolved through its reference manifest and is not built by this tool.
- **Configurations.** `--config <name>` opens one; `--target`, repeatable
  `--stage`, `--demo-arg` and `--render-env` flags after it are its own.
  `--demo-arg` takes the next token verbatim. A render variable reaches a run
  only through `--render-env`: the `repeat_profile.py` list is cleared from the
  inherited environment. The census configuration reads back every frame, so
  compare its base only with its head. A non-grid target's timing preset is
  composed over any `--config-preset` in its demo args, so the caller's preset
  remains in force while `gpu_stage_timing` is enabled.
- **Order.** `--rounds` (default 4) and `--frames` (default 600) apply to
  every configuration. Rounds are the outer loop; within a round each
  configuration runs as a pair, base first in odd rounds and head first in
  even ones.
- **Rerun.** `--rerun <name>=<rounds>`, added to the same command, runs only
  that configuration at that round count, in a hold and directory of its own.
  It settles one odd cell without repeating the capture.
- **Guard and deadline.** `--quiet-guard` raises the quiet window for the
  capture's one hold; without it the hold gets what any unflagged
  `ir-acquire benchmark` call gets (`ir-acquire --quiet-status` shows it). A
  flagged hold that reads `UNGUARDED` exits 1 with its report written. A pair
  does not start when the slowest pair so far would end past the deadline: the
  held record's `barrier_at + max_seconds`, or its `budget_ends_at` when the
  host's budget of closed dispatch runs out earlier, or `max_seconds`
  (`IR_QUIET_MAX`, `host.toml`, `concurrency.toml`) from the first run when
  there is no held record, less 20 s. Exit 75 (refused, nothing ran: the host
  stayed busy or the budget is spent) and 76 (breached, report still written)
  pass through.
- **Refusal.** The tool exits 3, naming the files, when the base, the head
  or its own checkout has a tracked file marked assume-unchanged or
  skip-worktree. A side is dirty when it has a tracked change, staged or not.
- **Reading.** Per configuration and cell: the steady frame time, the
  `commandBufferSpans` mean, and each exclusive stage row's base and head
  medians, change and base spread. A stage reads **moved** slower (faster)
  only when every head round is above (below) every base round in every cell
  where both sides have its row; a verdict needs 4 rounds a side in each such
  cell, else `too few rounds`, and states how many cells it rests on. A stage
  on one side only, a cell whose `Workload:` lines differ and a cell whose
  stage formats differ get no verdict and are listed. A `--stage` row missing
  on base, head or both makes the capture incomplete (exit 1), including when
  every other row is present. A mover that runs with
  a whole-frame shift across unchanged stages is host drift: settle it with a
  rerun, and record both reports when it persists.
- **Output.** `save_files/perf/stage-capture/<stamp>[-rerun-<name>]/` (or
  `--out`) holds `report.md`, which posts verbatim, `report.json`, and each
  run's manifest, cell reports and logs under `runs/<config>/r<k>-<side>/`.
  The header names each checkout's commit and dirty state (the tool's
  included), the guard outcome, every configuration, the rounds completed,
  the wall time, and every failed run and missing cell report (a cell whose
  `fleet-run` exited nonzero counts as missing, even with a report written).
  Any of those, or a budget stop, exits 1.

On macOS the tool holds `caffeinate -d -i` for the capture, since a display
that sleeps mid-hold stalls offscreen runs. Executor:
`python3 scripts/perf/test_stage_capture.py`.

## Read input-to-present latency

The `--- Input latency ---` section times each rendered frame on one clock from
the input it used to its end. `End event` names the end: `gpu-complete` (on
Metal the GPU end of the frame's last command buffer, on OpenGL the GPU
timestamp of the frame's own submission fence) or `not measured` (a device that
times no frame end), which writes no other row. Rows cover the steady frames of the `Steady frame time` line;
`samples` counts those whose end arrived.

- `input_to_present_ms` runs from the frame's last OS-event poll. Polls happen
  once per due fixed update, so a frame with no due update keeps an earlier
  poll and reads up to a frame longer: at a 120 Hz frame rate and 60 Hz updates
  the per-frame series alternates.
- `cursor_to_present_ms` runs from RENDER's cursor sample,
  `frame_start_to_submit_ms` from the frame's loop-iteration start to its last
  commit (its CPU time), `submit_to_present_ms` from that commit (its GPU time).
- `Frames in flight at frame start` is the most submitted frames still
  unfinished when a frame began; 0 under Metal's blocking present, at most
  the `max_frames_in_flight` world config key (default 1) on OpenGL.
- The last line bounds the clock mapping: how long after the GPU end the CPU
  saw it, and the error of moving the GPU's host time onto the steady clock.

The `--- Input to present (ms, in order; - = no end) ---` series follows the
update-tick series. The `input_latency_test_delay_ms` world config key
busy-waits between a frame's last poll and RENDER; `configs/perf/input-latency-delay-20ms.lua`
is IRShapeDebug's positive control. `parse_report` exposes the section as
`input_latency` (`None` without it; `measured` false for `not measured`), and
`repeat_profile.py` adds each row's per-run mean and p99 plus a per-run
coverage table. Baseline and noise bound:
[`docs/perf/input-latency/`](../../docs/perf/input-latency/README.md). Executor:
`python3 scripts/perf/test_profile_parser.py` and
`fleet-run IrredenEngineTest --gtest_filter='InputLatency*'`.

## Read where a frame's time went

The `--- Frame decomposition ---` section splits the mean recorded frame into
`INPUT`, `UPDATE` and `RENDER` system CPU, `GPU`, `Pacing` and `Remainder`, each
in ms per frame and as a share of the `Frame time` mean, with a closing `Frame`
row the others add up to at the printed precision. Every divisor is the recorded
frame count (the `Frame time` line's frames, not the steady count). A system row
is a pipeline's summed `Total(ms)` over those frames. `GPU` is the mean
`commandBufferSpans`; the envelope also counts the gaps between submissions in
which the CPU runs systems, so it double counts. `Pacing` is the offscreen
pacer's sleep (the `offscreenPacing` CPU phase row, 0 when absent).

`Remainder` is the frame mean minus the other rows. On Metal it is `present()`
committing and waiting for the frame's command buffer outside any system's
timer (about 3.5 ms at the million control). A negative remainder means the
terms overlap and is printed as it is. Where there is no whole-frame GPU timer
(OpenGL, `Coverage: supported=0`) or no valid GPU frame, the `GPU` row reads
`unavailable` and the remainder is marked `includes GPU time`.

`parse_report` exposes the section as `frame_split` (`None` for a report
without it, never zeros; `ms` and `percent` keyed by row label, `gpu_unavailable`,
`remainder_includes_gpu`). `repeat_profile.py` adds a `frame split <term>` row
per term to `summary.md`. Executor: `python3 scripts/perf/test_profile_parser.py`
and `python3 scripts/perf/test_repeat_profile.py`.

## Read the static-resident witnesses

A report's per-system table ends with a `Walked` column beside `Entities`.
`Entities` is the rows in the archetype nodes a system matched; `Walked` is
the rows it iterated. They differ for a gated system (the fog subject systems,
`GATE_VOXEL_SETS_BY_LOD`), which matches settled static residents and walks
them only when a world-scoped input changed
([`static-residents.md`](../../docs/design/static-residents.md)). The parser
reads `walked` as `None` from a report that predates the column.

The `--- Static residents ---` section carries the populations and the
transition step's counters at report time, the largest promotion and drain in
milliseconds, and the voxel-pool work of every rendered frame in the window:
bytes submitted to the position buffer and cull-bound slots rebuilt, each as
a total, the largest single frame, and the frames that did any. `Cull bounds
camera/full rebuild` is the part of those slots a sweep of the whole cache
rebuilt (the camera reached a cardinal yaw, the chunk count changed, or the
first build); a yaw sweep therefore shows such frames on any scene. A sweep
also covers the chunks a write left pending, so no subtraction gives the
write-driven work. `Cull writes` is that record: the position and alpha write
notifications the cull caches received, counted where they are produced, and
the frames that received any.
`compare_perf_runs.parse_report(...).static_residents` exposes them. The
transition step itself is the `staticDrain` row of `--- CPU phase timing ---`:
average and maximum per call inside the window, and the calls.

`IRPerfGrid` fixtures: `--wave-freeze` creates every cell static;
`--no-static` is the all-dynamic twin of the same command;
`--moving-fraction F` keeps every `1/F`-th cell dynamic under the live wave;
`--static-cycle` thaws, moves and refreezes every hundredth cell;
`--recolor-every-update` recolors every set each update. Under `--wave-freeze`
the profile window opens only once every static cell has settled and, with
static cells, no position range is queued, neither cull cache has a pending
chunk and the light occlusion grid has no stale world box, so every frame a
report covers is a settled frame. The `--static-cycle` capture holds its first
shot to the same list. A fixture that never meets it exits 3.

## Split a system row with `IR_PROFILE_SCOPE`

The `--- CPU phase timing ---` section of every cell's report lists the fixed
phases, then one row per `IR_PROFILE_SCOPE(name)` recorded on the main thread
during the profiled window (avg per invocation, max, sample count), sorted by
name. `--auto-profile` turns the histogram on itself (`World::enableFrameTiming`),
so the rows appear with `--no-overlay` and in any creation. To split a system
row on the gate, add a scope inside its `beginTick` / `tick` / `endTick` and read
the new row in the perf-gate artifact. Rows are informational: neither
`compare_perf_runs.py` nor `check_regression.py` gates on them. Scopes recorded
from worker threads are unsupported. The scope timer exists in every build type,
Release included; only the run-time histogram switch gates it.
Executor: `fleet-run IRPerfGrid --auto-profile 120 --no-overlay` with a
temporary scope, then `grep -A30 'CPU phase timing' save_files/profile_report.txt`.

## Repeat-profile an `IRShapeDebug` comparison

`repeat_profile.py --target IRShapeDebug --output <dir> --repeats N -- <args>`
runs the fixed-pose SDF comparison, or the default scene, N times and writes `summary.md`: each
metric's mean and min–max over the per-run means, and a one-sided 95% upper bound
on that mean (mean + t(0.95, N−1) · sd / √N; `n/a` at one repeat). Only these ShapeDebug
profile arguments are accepted; any other flag fails with `unsupported ShapeDebug
profile argument`:

Use `--release` to select the worktree's `build-release` tree. A repeated
`--render-env NAME=VALUE` sets and records approved render experiment variables
without an environment prefix, which keeps display-backed Codex runs eligible
for their narrow launcher permission.

- required: `--auto-profile <frames>`, `--yaw`, `--zoom`,
  `--sdf-voxel-scene off|direct|baked`, `--config-preset configs/perf/sdf-on.lua|sdf-off.lua|input-latency-delay-20ms.lua`.
  `off` is the default scene and takes none of the SDF workload controls below.
- optional workload: `--sdf-voxel-pose rest|root|parented`,
  `--sdf-voxel-presentation grid|detached|revoxelized`,
  `--sdf-voxel-density 1|2`, `--sdf-voxel-copies 1|4|16`,
  `--sdf-voxel-overlap`, `--sdf-voxel-motion`
- optional lighting: `--sdf-voxel-blockers`, `--no-local-lights`, `--no-ao`,
  `--no-shadows`
- optional fixture: `--glitch-test <mode>` (`standard-off`, `off`, `tear`, `hold`,
  `split`, `bars`, `cells`, `depth-tear`, `depth-hold`, `hold-divisor`, `all`).
  The mode is recorded in the manifest's `configuration_sha256` block, so runs of
  different fixtures never compare.

Executor: `python3 scripts/perf/repeat_profile.py --target IRShapeDebug --output <dir>
--repeats 2 -- --glitch-test all --auto-profile 60 --yaw 0 --zoom 4
--sdf-voxel-scene direct --config-preset configs/perf/sdf-on.lua`; the summary then
carries a `GPU framebufferGlitch` row.

`sdf_controls.py` owns the paired matrices. Its default `qualification` suite
varies density, population, overlap, root/parent motion, GRID/rigid/revoxelized
presentation and isolated local light, each with GPU stage timing on and off.
Use `--suite baseline` for the retained 16-case yaw/shadow reproduction, and
repeat `--case <name>` to run a bounded subset. Pass `--release` to select the
worktree's supported Release tree directly. OpenGL has no whole-frame GPU timer,
so a timing-off case there carries no GPU measurement and is rejected by
default. Run the timing-off cases as their own matrix with
`--allow-unsupported-gpu-frame`, which `sdf_controls.py` refuses unless every
selected case is timing-off. The runner then accepts a run whose report
witnesses `Coverage: supported=0`, and records `gpu_measured: false`. GPU cost
on OpenGL comes from the timing-on matrix. The manifest's `host_power` reads
`pmset` on macOS and `GetSystemPowerStatus` on Windows.
Every accepted ShapeDebug SDF run
must carry exactly one Release-compatible `SDF-OCCUPANCY` log witness (a
default-scene run carries none and needs none); the
runner retains its bake time, slot/occupied counts, dense-record bytes, exact
bake scratch and process samples in the manifest. It also requires one
`SDF-RESIDENCY` witness after the measured frames. `sdf_controls.py` writes a
`memory-summary.md` that keeps those exact payload figures separate from process
RSS and GPU observations. Metal reports the process's current driver allocation;
OpenGL reports device-wide capacity and availability only when
`GL_NVX_gpu_memory_info` is present, not process-owned residency.

## What a red Perf Gate means

**Which pull requests are graded.** `ci_scope.py` reads the diff from the merge
commit's first parent and grades the head when it changes either set below.
Markdown never counts, and a diff that cannot be read, a push and a dispatch are
always graded. Every other head prints the rule that
applied and ends green with no build, matrix, comment or label change.

| Set | Holds |
|---|---|
| Build inputs | `engine/`, `creations/`, `cmake/`, the root `CMakeLists.txt` and `CMakePresets.json`, and any `CMakeLists.txt` or `*.cmake` elsewhere, since the configure step reads the whole tree's |
| `CAPTURE_INPUTS` | the workflow, the scripts it runs, and what those import or source |

A capture tool that only the controls import, such as `collider_controls.py`, is
in neither. After each graded pull-request build, `build_input_census.py` lists
every repository file the configure step, the compiler and the staging recipes
read, and fails the job when one is not a build input. `test_ci_scope.py`
derives the Python import closure and fails when a member is not listed; a
helper that a shell script starts to use is added to `SHELL_INPUTS` by hand.

**What turns the check red.** A comparison with the stored capture is a reading
against another machine, so three steps lead to a red. `check_regression.py`
grades each one with the same thresholds and load rules, on the frame mean.

1. The head against the stored capture. No cell over the threshold: green, and
   nothing more is measured.
2. On the same runner, `ci_pair.py --confirm` builds and measures the merge's
   first parent, then the head a second time, on all eight cells. No cell of
   that pair over the threshold: **not confirmed**, green.
3. `ci_pair.py --reproduce` measures base and head once more. The regression is
   **confirmed** for a cell over the threshold in both pairs, and one such cell
   turns the check red. Otherwise it was **not reproduced**, green.

Step 3 exists because two measurements of one program on one runner can differ
by more than the threshold: some runs of a cell hold a stretch of slower frames,
and it can fall on one side of a pair only. The first head matrix is in neither
pair, because it alone pays the cold shader cache. Each side of a pair is a fresh
build, so it settles its binaries first ("The slow block in a hosted first
launch" below), which also warms the shader cache.

The comment carries the table of each comparison made and names the outcome. A
head whose stored comparison was red earns no `perf:improved`. A pair that
cannot be measured (no first parent, a failed build, a missing cell, two builds
of one commit that differ) fails the step as an infrastructure error and posts
no comment.

Each pair's repeat spread shows how far its head measurement sits from the one
before it. The full reports are in the run's `perf-run-<run-id>` artifact, under
`paired/` and `paired-again/`.

**Compiler cache.** Pull-request and diagnostic builds restore the
`ccache-prefab-header-compile` entry `engine-tests.yml` saves on `master`, and
save nothing. A `master` push and a seeding dispatch build without it.

## Same-runner Linux diagnostic

When a historical CI comparison cannot isolate a change, dispatch `Perf Gate`
on the candidate branch with `diagnostic_base` set to the full base commit SHA:

```bash
gh workflow run perf-gate.yml --ref <candidate-branch> -f diagnostic_base=<base-sha>
```

A nonempty `diagnostic_base` disables the baseline writer. The job captures
the four-cell head/base/head quick matrices on one hosted runner, rebuilding each ref and
refreshing runtime assets before measurement. `perf-run-<run-id>` retains all
raw reports plus `paired/` comparisons and full commit, binary and shader
fingerprints. Both total and steady frame means are reported; comparisons are
informational and do not override the PR gate. Repeated head runs expose drift,
but one base run is not a statistical performance guarantee. Hosted Mesa results
do not establish performance on hardware OpenGL or Metal.

`ci_pair.py` only switches refs in a clean GitHub-hosted checkout and restores
the original head on failure. It is not a local-worktree profiling command.
An empty diagnostic input retains the existing baseline-publishing behavior.

## The slow block in a hosted first launch

On a hosted runner the first launch of a freshly linked executable carries 6 to
13 s of frames about 1.3 times slower than the rest, from a runner process that
takes one hardware thread. So the gate gives every binary it has just linked an
untimed launch of at least 35 s before the first timed cell: `ci_gate.py matrix`
for the head and each baseline capture, `ci_pair.py` for each rebuilt side. The
job log has a `perf-gate: settled` line for each one. The head's launches use a
throwaway shader cache, so its first timed cell still pays the cold shader
compile. `slow_block_census.py` counts the launches that carry a block:

```bash
python3 scripts/perf/slow_block_census.py save_files/perf/<run>
python3 scripts/perf/slow_block_census.py --history origin/perf-baseline
```

Captures from before the gate settled its binaries carry the block, so read a
hosted per-cell delta against one of them beside this count. Cause and control:
[`docs/perf/hosted-launch-block.md`](../../docs/perf/hosted-launch-block.md).

## Windows ship-host baseline

A human or the architect runs this on the ship host when cued. A fleet worker
never refreshes the baseline.

**Refresh when:**

- a merged PR labelled `perf:improved`, after that head's `perf-gate` run has
  concluded, touches `engine/render/` or the GL backend;
- the NVIDIA driver is updated. The fingerprint does not change, but shader
  compile and dispatch behaviour do;
- `engine/math/` changes. `ir-perf-grid` recalibrates `ir_ref_bench` then,
  and the old baseline's `ref_ms` no longer matches the new calibration.

**Exclusivity.** `ir-perf-grid` holds `ir-acquire benchmark` (CPU budget−1,
gpu, perf) for the whole matrix, and each cell's `fleet-run` runs inside that
hold, so queued fleet builds and demo runs wait behind it. That is not
enough on the ship host, which is also an interactive desktop. With the
satellite fleet live and desktop apps open, four back-to-back runs of one
master SHA spread 10–43% per cell (median 25%), which is wider than the
10% gate. One run read load factor 1.01 at its start and still ran every
cell 10–40% slow: `ref_ms` is sampled once, before the first cell, and does
not see load that arrives mid-matrix (the per-cell load gate below does, for
CPU load). So: `fleet-down`, close GPU- and
CPU-heavy desktop apps, and publish only a run that passes the self-check
below.

**`load_ref_ms`.** Each cell's manifest entry carries `ir_ref_bench`
readings taken inside the hold: `before`, the median of three back-to-back
samples just ahead of the cell's run (the samples, in order, are
`before_samples`), and `after`, one sample as soon as the run returns.

- `after` is not a load reading. It is sampled the moment the run returns,
  when the cell's own process can still be tearing down, so a high value
  there says nothing about the host. No consumer may grade on it.
- `before` is the only bracket reading the load gate uses. Its second signal
  reads the cell reports, not the brackets.

**Load gate.** `check_regression.py` has two signals that a cell ran on a
loaded or slowed host, both on measured host classes only. The bracket signal
classifies every cell of both the head and the baseline manifest from its
`before` reading. The lockstep signal, below, reads only a cell that would
otherwise grade as regressed. The bracket signal's classes:

| Host class | Slug glob(s) in `LOAD_GATE_THRESHOLDS` | Threshold `T` | Quiet corpus |
|---|---|---|---|
| GitHub-hosted runners (no GPU) | `linux-x86_64-epyc-*-unknown`, `linux-x86_64-xeon-*-unknown` | 1.10 | every bracketed capture on `perf-baseline` through 2026-10-11: 26 captures, 52 cells, `Q_max` 1.0488 |

The Windows ship host (`windows-x86_64-ryzen-9-5950x-rtx-3060-ti`) gets its
entry once three quiet default-matrix runs, taken with the fleet down, give
it a corpus.

- A cell's factor is its `before` divided by the run floor, the smallest of
  the manifest's `calibration.ref_ms` and every cell's `before`. The start
  reading is taken outside the hold, so load already present there cannot
  hide itself by raising the floor.
- A cell is load-flagged when its factor is at or above `T`. A flagged cell,
  on either side, is informational: it is left out of regression grading, the
  stderr verdict lists it, the comparison gains a "load-flagged cells"
  section with its reading, floor, factor and threshold, and its rows carry no
  ⚠ or ↓. Exit 1 still means an unflagged cell regressed.
- A slug that no glob matches is never classified and grades exactly as it
  would without brackets. That covers every macOS host, where a single
  `before` sample read up to 1.14× on a quiet host and only 1.16× under full
  CPU saturation, and a Linux fleet host whose GPU probe reads `unknown`.
  No `darwin-*` or `macos-*` entry is ever added.
- A cell with a missing, non-positive or malformed `before` is graded as
  without brackets; legacy and unbracketed manifests are untouched.
- `T = max(1.05, 1 + 2 × (Q_max − 1))`, rounded up to 0.01, where `Q_max` is
  the largest `before` factor in the class's quiet corpus. The 1.05 floor is
  half the 10% regression threshold. A class whose rule yields more than
  `LOAD_FACTOR_TRUST_NORMALIZED` (1.20) gets no entry.
- Not detected: GPU-only contention (on macOS it slowed cells 11% with every
  endpoint at or under 1.009×), load that starts and ends inside one cell,
  and load constant across the whole run, which raises the floor with every
  reading and is the run-level load factor's case. The hosted entry rests on
  a quiet corpus alone: nothing has measured `before` rising under a
  noisy-neighbour load on a hosted runner, so the bracket claims no detection
  there. It is safe because a gate that does not fire grades exactly as
  without it, and the quiet corpus bounds false flags.
- `--strict-load` makes any load-flagged cell, by either signal, a
  measurement error: exit 2, the flagged cells on stderr, no table and no
  verdict.

**Lockstep signal.** A hosted runner can slow the whole multi-threaded process
while the single-thread `before` bench stays flat. Every UPDATE system then
slows together, so the gate reads three of them. `L` is the smallest of their
three head-to-baseline ratios of `Avg(ms)`, on the scale the frame is graded
on. A regressed cell is load-flagged when all of these hold:

- Its slug matches `LOAD_GATE_THRESHOLDS` and its exact id is in
  `LOCKSTEP_CELLS`:

  | Cells | Systems read |
  |---|---|
  | `target=IRPerfGrid,zoom={1,4},sub_mode=full,sub_base=1` | `PropagateTransform`, `PeriodicIdle`, `ModifierDecay` |
  | `target=IRLuaPerfGrid,zoom={1,4},sub_mode=full,sub_base=1` | `PropagateTransform`, `LuaWaveStateToOffset`, `LuaWaveTick` |

- Both reports carry each system exactly once under UPDATE with a positive
  average. Renaming one, or moving it to another pipeline, turns the signal
  off for that cell, and the cell grades as if the signal did not exist.
- `L` is at least `LOCKSTEP_THRESHOLD`, 1.05.
- The frame ratio divided by `L` is under the regression threshold, so the
  signal never excuses more slowdown than the systems show.
- The pull request's own diff (`--attribution-base`, the merge commit's first
  parent, to HEAD) holds no non-markdown file the systems or the run are built
  from: the rule's `paths` in `LOCKSTEP_CELLS`. A change to those can slow the
  systems by itself, and the gate cannot tell that from a slow runner, so the
  cell stays red and the comment names the path. A diff that is absent, empty
  or unreadable withholds the same way, so a local run without
  `--attribution-base` never uses the signal.

The threshold is `max(1.05, quiet p99 rounded up to 0.01)`. Its corpus is
`perf-baseline` at `a81f6fdfa`: each hosted capture as a head against the
capture `resolve_class_matched_baseline` picks for it, changed-workload cells
dropped, which gives 320 paired captures and 894 cells. Quiet means a frame
average within 3% of the baseline's.

| Set | Cells | `L` p95 | `L` p99 | `L` max | `L` ≥ 1.05 |
|---|---:|---:|---:|---:|---:|
| Quiet | 576 | 1.014 | 1.044 | 1.086 | 3 |
| All | 894 | 1.048 | 1.102 | 1.170 | 40 |
| Frame average +10% or more | 35 | 1.145 | 1.170 | 1.170 | 18 |

The bracket's `Q_max` rule would give 1.18 here, above the slowdown the signal
exists to catch.

Remaining risk: a real regression outside the rule's paths, measured on a
slowed runner, is excused when it fits under the frame check above. `L`
reached 1.05 in 40 of 894 cells (4.5%). Not detected: a slowed baseline, which
reads as an improvement, and noise in render stages while the UPDATE systems
stay flat.

**Wall time** on the ship host: about 220 s per matrix run (12 cells at
~18 s each, plus the calibration probe). A seed plus its self-check is
under 8 minutes.

Steps (every path is relative to a clean, detached checkout of the measured
`origin/master` SHA, never a feature branch or dirty tree — the manifest
records `git_sha` and `git_dirty`):

```bash
git worktree add --detach <scratch>/master origin/master
cd <scratch>/master
cmake --preset windows-debug
ir-build --target ir_ref_bench && ir-build --target IRPerfGrid
ir-host-probe --refresh           # the cached fingerprint never expires on its own
ir-perf-grid --label baseline     # → save_files/perf/<sha>-baseline/
ir-perf-grid --label selfcheck    # same SHA, immediately after
mkdir -p <scratch>/seed && cp -r save_files/perf/<sha>-baseline <scratch>/seed/<slug>
python3 scripts/perf/check_regression.py --strict-load <scratch>/seed save_files/perf/<sha>-selfcheck
```

`--strict-load` keeps a loaded self-check from passing by having its cells
excused: an exit 2 there names the cells that ran under load in either run.

Publish only when that self-check exits 0, every cell's `status` in both
manifests is `ok`, and the load factor is below
`LOAD_FACTOR_TRUST_NORMALIZED` (1.20). The load factor is
`calibration.ref_ms` divided by the calibrated median in
`~/.cache/irreden/calibration/<slug>.json`. A failing self-check means the
host was not quiet. Find the load and re-run both matrices. Never pick a
passing pair out of several runs.

Commit the run to `perf-baseline` in the CI writer's layout. That is the
"Update baseline on the perf-baseline branch" step of `perf-gate.yml`:
copy the run minus `*.log` and `.cell_marker`, and write the manifest's
`calibration.host_fingerprint` as `host.json`:

```bash
RUN=save_files/perf/<sha>-baseline
SLUG=windows-x86_64-ryzen-9-5950x-rtx-3060-ti
git fetch origin perf-baseline
git worktree add --detach <scratch>/pb origin/perf-baseline
mkdir -p <scratch>/pb/docs/perf/baseline_latest/$SLUG
cp "$RUN"/manifest.json "$RUN"/*.txt <scratch>/pb/docs/perf/baseline_latest/$SLUG/
python3 -c 'import json,sys; m=json.load(open(sys.argv[1])); json.dump(m["calibration"]["host_fingerprint"], open(sys.argv[2],"w"), indent=2, sort_keys=True)' \
    "$RUN/manifest.json" <scratch>/pb/docs/perf/baseline_latest/$SLUG/host.json
git -C <scratch>/pb add -A docs/perf/baseline_latest/$SLUG
git -C <scratch>/pb commit -m "perf: seed Windows ship-host baseline ($SLUG) <date>@<sha>" \
    -m "Driver <NVIDIA version>; ref_ms <ref_ms>; load factor <lf>."
git -C <scratch>/pb push origin HEAD:refs/heads/perf-baseline   # never --force
```

The branch is the audit trail and is append-only. If the push is refused,
fetch, re-create the worktree on the new tip, and repeat the copy.

## Compare a PR head on the ship host

```bash
git worktree add --detach <scratch>/pr <pr-head-sha>      # build it as above
cd <scratch>/pr && ir-perf-grid --label pr<N>
mkdir -p <scratch>/base
git archive origin/perf-baseline docs/perf/baseline_latest | tar -x -C <scratch>/base
python3 scripts/perf/check_regression.py \
    <scratch>/base/docs/perf/baseline_latest save_files/perf/<sha>-pr<N>
```

Exit 0 with a per-cell table means no cell regressed past `--regress-pct`
(default 10). Exit 1 names the regressed cells. The informational
"seeding new baseline" or "host mismatch" banner means the head's slug did
not match, so nothing was compared. Run the head the same way as the
baseline: same preset, same default matrix, same quiet fleet.

## Time the build itself

`build_time.py` times how long one commit takes to build, scenario by scenario,
in a scratch worktree. The readings, the scenarios and the steps for adding a
comparison are in [`build-time.md`](../../docs/perf/build-time.md).
