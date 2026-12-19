# GPU stage timing: reading contract + dispatch cost model

Source of truth for (1) what the GPU STAGES timers actually measure and how
to read the table without misattributing cost, and (2) the measured GPU
dispatch cost model that perf plans must build on. Written after two
independent perf plans (#2256 → PR #2271, #2258 → PR #2266) were refuted by
measurement mid-implementation for the same two reasons: modeling
"dispatched-but-early-returning invocations" as reclaimable cost, and
reading bundled/unwired timer rows as if they were per-dispatch
measurements.

Consumers: anyone planning a `fleet:needs-plan` perf issue against the
render pipeline, the `optimize` skill flow, and reviewers of dispatch-shape
changes (occupied-only lists, indirect dispatch, subdivision caps).

## Observer lifetime

The active SystemManager owns stage observers. Registration looks up that
manager's existing observer; no cached observer pointer survives a clear or
manager teardown. Observer destruction releases successful timestamp allocations
through the device that created them, while World shutdown still clears observers
before releasing the graphics context.

Tagging the same system with the same registry entry preserves handles and pending
samples. Changing its stage releases and resets that system's ring: already
recorded totals remain in the old accumulator, while unpublished samples are
discarded rather than attributed to the new stage. Registration performs no GPU
waits and adds no lookup to the per-frame timing brackets.

## 1. What the timers measure

- **Surface-lighting draws have separate rows.** `cardinalSurfaceFb` measures a
  single-canvas gather with cardinal fragment lighting enabled, including a
  combined shape/cardinal program when shapes are present. `perAxisSurfaceFb`
  measures the per-axis scatter/overflow draw group with fragment lighting.
  These replace, rather than nest inside, `trixelToFb` and `perAxisScatter` for
  those invocations. The original rows measure draws without the corresponding
  surface-lighting route. Completed samples witness the route, not fragment
  counts or shadow-query hits. Historical unsplit rows are not directly
  comparable. These optional rows have no assigned frame-budget share.

- **One measurement per tagged `SystemId`, bracketing the whole tick.**
  `IRRender::tagGpuStage(systemId, "<name>")` registers a system against a
  row of `gpuStageRegistry()` (`engine/prefabs/irreden/render/
  gpu_stage_timing.hpp`); `GpuStageTimingObserver` writes a START timestamp
  before the tick and an END after it
  (`gpu_stage_timing_observer.hpp`).
- **Demo-specific rows are ordinary stage rows.** `canvasDraw` brackets the
  canvas draw system, including image composites, and `updateGpuParticles`
  brackets the particle update dispatch. They let the interleaved capture read
  kernels whose dispatching demos are outside `IRPerfGrid`; each row still
  measures the complete tagged system tick, not one kernel in isolation.
- **The GUI composite and framebuffer text passes have rows.** `guiToScreen`
  brackets `GUI_CANVAS_TO_SCREEN` and `screenTextToFb` brackets
  `SCREEN_TEXT_TO_FRAMEBUFFER`. `GpuStageRegistry.EveryTaggedStageNameHasARegistryRow`
  fails when a `tagGpuStage` literal under `engine/` has no row, so a new tag
  and its registry row land together.
- **Each row reports two figures: exclusive time, the stage's cost, and its
  window.** Exclusive time is the time during which the stage's own encoders
  were executing on the GPU. The window runs from the stage's first encoder
  start to its last encoder end. The GPU runs other stages' encoders inside that
  window, so a window is not a cost: on Metal at the million 45-degree control,
  `computeVoxelAoPerAxis` measured 0.04 ms exclusive inside a 17.3 ms window
  (#4948). The report's `Avg(ms)` / `Min(ms)` / `Max(ms)` / `Samples` columns
  are exclusive; `Window(ms)` is the window, and `WindowOnly` counts invocations
  that resolved a window only. One line under the table gives the sum of the
  exclusive rows beside the mean `commandBufferSpans`, so missing or
  double-counted time shows in every report. A `Format: exclusive+window` line
  identifies the layout; a report without it predates exclusive time, and its
  single figure is the window.
- **The samples are genuine GPU-timeline times, not CPU encode times.** On
  Metal each stage owns one `MTL::CounterSampleBuffer` of
  `kTimestampEncoderPairCapacity` start/end pairs
  (`engine/render/src/metal/metal_render_impl.cpp`). Every encoder of the stage
  (compute, blit and render pass) samples its own pair, and
  `resolveGpuEncoderIntervals` (`gpu_encoder_intervals.hpp`) reports the length
  of the union of those intervals as exclusive time. Consecutive draws to one
  target share a render pass, and a timing boundary ends the open pass, so a
  draw-heavy stage holds one encoder per run of draws, not one per draw. Encoders beyond the
  capacity share the last pair, which still bounds the window but not the union:
  that invocation is window-only, and a row whose every invocation is
  window-only is marked `window-only` with no cost figure. An encoder whose
  pair holds no sample newer than the previous invocation never ran on the GPU
  (Metal writes nothing for an empty encoder) and is skipped. The device caps
  the number of sample buffers, so stages grow their own buffer rather than
  taking more. OpenGL writes a `GL_TIMESTAMP` query at stage start and end;
  that pair resolves after every earlier command, so it reports the same value
  as both figures. OpenGL uses three pairs in flight; Metal uses one because
  presentation currently waits for the frame to complete.
  Polling gates Metal readback on the owning command buffer's completion and
  rejects zero, reversed or stale boundaries: a pair with one such sample
  discards the whole invocation rather than reading a partial union. A
  completed invalid sample frees its slot without entering statistics. Empty
  scopes have no GPU duration. The overlay and the Lua pass-timing calls show
  the most recent resolved exclusive sample (a window-only invocation leaves
  them unchanged), and per-stage
  accumulators build the shutdown avg/min/max (#1738). A `finish()`-bracket
  legacy path exists for devices without timestamp support
  (`legacyFinishTiming_`).
- **Reserved rows have no writer:** `shapePass0`, `shapePass1`, `shapeSunCast` and
  `shapeCompact`. Their public fields remain for compatibility; zero samples
  mean unwired, not zero-cost. Historical `shapePass1` reports measured the
  complete shape-system bundle.
- **`canvasClear` / `voxelCompact` / `voxelStage1` /
  `voxelCardinalOcclusion` / `voxelStage2` are
  intra-tick sub-rows (#2280).** `VOXEL_TO_TRIXEL_STAGE_1` is no longer tagged
  for the per-system observer; its per-canvas tick brackets each dispatch group
  with a `GpuSubStageScope`, so `voxelStage1` now measures the stage-1 dispatch
  ONLY, `voxelCardinalOcclusion` measures the resolve, current-frame Hi-Z build,
  chunk cull and second compact, and the other rows carry the clear / first
  compact / stage-2 costs. (CPU
  `voxelStage1` stays the whole tick — an `IR_PROFILE_SCOPE` replaces the
  observer's CPU bracket.)
- **`voxelCardinalElect` measures the single-canvas winner-election dispatch**
  and its trailing storage barrier. It runs only when equal-depth ownership
  requires election, after the `voxelStage1` scope closes and before
  `voxelStage2` opens. Winner allocation, sentinel clearing and binding setup
  precede this scope and are excluded. The per-axis election remains inside
  `voxelPerAxisFinalize`; it never contributes to this row. The single-canvas
  route includes eligible detached canvases, so samples are per invocation,
  not whole-frame totals. Reports without this row do not establish a zero
  election cost.
- **`voxelSunFaces` measures finite voxel casting** inside the voxel producer,
  with its own CPU scope and non-nested GPU substage scope. It is not included
  in GPU `voxelStage1` or `bakeSunShadowMap`. Samples are per canvas invocation,
  not a sum over all canvases in a frame.
- **SDF rows are non-nested dispatch scopes:** `shapeOwnerClear` covers
  scratch preparation/clear (Metal samples the blit, excluding CPU allocation); `shapeDepth` covers pass zero; `shapeOwnerElect`
  covers equal-depth owner election and the occluded x-ray candidate's; `shapePublish` covers color/identity
  publication. Casting has separate `shapeCastClear`, `shapeCastBoxes`,
  `shapeCastFallback`, `shapeCastResolve` and `shapeCastBake` rows for the
  depth clear, finite-box dispatch, non-box depth raster, atomic scratch
  resolve and depth-map bake, respectively. `shapeSunCast` is an unwritten
  compatibility row; historical values bundled those operations. Dispatch scopes include their trailing barriers; the
  owner-clear barrier precedes its blit. OpenGL query intervals can include
  idle gaps during CPU preparation. They exclude canvas
  initialization clears, descriptor upload/CPU tiling, and gaps between scopes.
  `SHAPES_TO_TRIXEL` has no per-system GPU tag: Metal supports one active
  attachment and would corrupt nested timing. CPU `shapeEncode` spans its
  end hook, independently of GPU timing. Legacy finish timing produces no
  substage samples. Do not compare a single sub-row to the historical bundle.
- **`bakeSunShadowMap` can be zero with finite casting active.** Finite geometry
  is authored by the producer stages; this row then only publishes frame data.
  Cascade clearing is at the first producer’s begin hook, outside the voxel
  per-canvas scopes.

Full-frame Metal measurements use completed command-buffer timestamps independently
of stage attachment slots; see [GPU frame accounting](../perf/gpu-frame-accounting.md).
Envelope and summed buffer spans include stalls, and are not GPU busy time.

### Synchronized attribution control

`scripts/perf/timing_controls.py` compares normal counters against the existing
`config.gpu_stage_timing_legacy` mode at fixed low-density, dense cardinal and
dense rotated poses. Run it through `ir-acquire benchmark`; it alternates case
order, retains both complete Lua presets, and checks unchanged runtime artifacts,
power source and render environment through the shared profiling runner.

The synchronized mode calls `finish()` before the measured interval, then measures
CPU wall time around system encoding and a second `finish()`. It excludes the
initial drain, includes encoding/submission/wait costs, disables GPU substage
sampling, and changes scheduling throughout the frame. Its whole-frame and stage
numbers are diagnostic controls, not performance improvements or exclusive GPU
busy time. The script requires sampled whole-system light timing in both modes
and sampled `voxelCompact` timing only in counter mode, rejecting a silently
ineffective preset or unavailable counter path.

A large counter span that shrinks in synchronized mode warrants a dependency and
timestamp-boundary investigation. That comparison alone cannot distinguish
resource stalls, overlapping execution or erroneous boundary attribution. Retain
raw timestamps and producer boundaries before choosing a timer or scheduling fix.

### Reading rules

1. **Rank stages by the exclusive column, never by `Window(ms)`.** A window
   contains other stages' work. When the exclusive sum departs from
   `commandBufferSpans`, the gap is time no row measured (gaps, untagged work,
   rows sampling one of several canvases) or concurrency both rows counted:
   two stages whose encoders share the GPU each count the shared time.
   A report without a `Format:` line carries windows only; compare it with an
   exclusive report stage by stage only after re-measuring.
2. A **0.000 row** may be unwired, have no completed valid GPU samples, or
   contain durations rounded by the report. Check the sample count and scope
   before interpreting it as free work. A `window-only` row has no cost figure
   at all.
3. A **historical bundle row** (`shapePass1`) cannot attribute cost to a sub-dispatch.
   The voxel path is no longer a bundle: since #2280, `voxelStage1` /
   `voxelCompact` / `canvasClear` / `voxelStage2` are per-dispatch GPU rows,
   so "stage-1's raster is the cost" IS answerable from `voxelStage1` alone
   (it measured ~65 ms of the ~140 ms at zoom 16 — see §2).
4. Rows describe sampled invocations, not necessarily frame totals. Reusing a
   Metal timer within one uncommitted frame cannot read a fresh result; its
   single busy slot skips later invocations. Multi-canvas rows therefore do
   not establish total canvas cost. Do not sum overlapping CPU/GPU scopes.
5. Older Metal reports can include unwritten startup timestamps or stale
   same-frame samples. Re-measure a suspected bottleneck with the validity
   checks before using historical stage values as an optimization baseline.
6. Cull counters separate unique retained candidates from repeated axis entries.
   The ratio includes separate shadow feeders and uses the producing dispatch's
   pool-slot domain. Old reports use different units; see
   [voxel cull work units](../perf/voxel-cull-work-units.md) before comparing them.

## 2. Measured dispatch cost model (Metal/macOS, 2026-07)

Historical findings from specific scenes and probes. They are hypotheses for
current paths, not universal GPU rules; repeat with valid timing and comparable
workload before applying them to a new optimization:

- **Empty early-return invocations are effectively free** at the grid sizes
  the per-axis pipeline dispatches (~10⁵–10⁶ invocations): pre-#2273
  master's `RESOLVE_PER_AXIS_SCREEN_DEPTH` swept the full `3×(2W)(W+H)`
  per-axis grid — mostly empty cells hitting the top-of-kernel sentinel
  return — and read 0.00 ms (PR #2271). Corollary: converting a full-grid
  sweep whose kernel early-returns on empties into an occupied-only /
  indirect dispatch processes the same occupied cells and reclaims
  ~nothing. **Empirically confirmed twice on the same surface:** PR #2271
  predicted it from the timer read and stopped; PR #2273 independently
  built the indirect conversion and its own A/B measured **perf-neutral vs
  master** on Metal.
- **Shader-side early-return cannot reclaim dispatch-grid cost.** The launch
  grid is fixed CPU-side at `dispatchCompute` time; an invocation that
  returns immediately still launched. PR #2266 capped shadow-feeder
  micro-grids via early-return and measured no change in `voxelStage1`.
- **A runtime *uniform* mode-branch in a hot kernel is predicated, not
  skipped** — its instructions decode on every invocation even when the
  branch is never taken, so it taxes the kernel at all inputs. #2325 Step B
  v1 selected visible-vs-feeder via a `feederPass` uniform inside the shared
  stage-1 kernel and regressed zoom8 `voxelStage1` +16 %; a disarm probe
  (gate off, dispatch skipped) held the taxed number, proving the cost was
  shader-side predication of the strided divides, not dispatch overhead.
  Prefer a **compile-time `#if` specialization** from one shared source body:
  two thin wrappers `#define` the mode and `#include` the body, and each
  Metal variant registers in `threadgroupSizeForFunctionName` +
  `functionUsesImageAtomicScratch`. Specializing measured the tax away
  (zoom8 `voxelStage1` 5.97 → 5.33 ms, zoom16 win retained). See
  `docs/design/voxel-feeder-split.md` §"#2258 Step B".
- **The stage-1 raster body is not where the high-zoom cost lives — but the
  stage-1 *dispatch* still carries ~half of it.** Forcing *every* voxel to a
  single 1×1 micro-tap (a 256× per-invocation body reduction at zoom 16) left
  the whole-tick number unchanged within noise (~140–150 ms, IRPerfGrid wave
  scene, shadows on) — the raster BODY is not the cost. The #2280 sub-scopes
  then attributed the bundle (Metal, IRPerfGrid wave, shadows on): at zoom 16
  `voxelStage1` ~65 ms + `voxelStage2` ~76 ms carry essentially all of it,
  with `voxelCompact` ~0.06 ms and `canvasClear` ~0.01 ms negligible; at
  zoom 8, ~24 / ~28 / ~0.7 / ~0.1 ms. So the high-zoom cost is the stage-1 +
  stage-2 *dispatch-grid* cost (fixed CPU-side, body-independent), split
  roughly evenly — NOT compact, clear, or launch overhead.
- The per-axis yaw GPU delta (#2256) is therefore **occupied-cell-bound**,
  not invocation-count-bound. #2256 closed via #2273 with the delta
  unrecovered; its per-stage attribution uses the existing per-system
  timers (plan on #2281).
- **A pass drawing the default screen target scales with the output scale
  squared.** It shades the game-resolution pixel count times
  `outputScale²`, so on a 2x HiDPI host it costs several times its 1x
  figure. Budget such a pass at 1x output, as the cost it adds over the base
  composite it replaces; measured pair and method in
  [`glitch-pass.md` §Cost](glitch-pass.md#cost).

## 3. Rules for perf plans

1. **Attribute before re-architecting.** A plan that changes dispatch shape
   (occupied-only lists, indirect dispatch, caps, pass collapses) must cite
   a measurement showing the targeted cost exists *in the targeted
   sub-stage* — per-system rows for single-purpose systems, #2280 scopes
   for bundles. "The sweep is mostly empty, so it must be the cost" is the
   exact premise measurement has now refuted twice.
2. **Never model early-return invocations as reclaimable** without a probe.
   Cheap decisive probes that need no new infrastructure: read the
   per-system row of an equivalent-shaped sweep (the #2271 method); force a
   uniform body reduction and diff the row (the #2266 method); settled
   `--auto-profile` tables at two poses and diff per stage.
3. **State the noise bound.** The IRPerfGrid wave scene is run-to-run
   nondeterministic; single-run deltas inside ~±10 ms at the 140 ms scale
   are not findings. Rank stages by *deltas across poses/configs*, repeat
   runs, and prefer a quiet host when quoting absolute ms. A criterion for a
   GPU stage row must first measure that row's spread in its verified state,
   then set its tolerance per row and lane rather than borrowing another
   row's floor. For at least five interleaved base/head pairs, a row passes
   when either (i) its head mean is within the lane's ratio limit of the base
   mean or within the lane's absolute floor, or (ii) the one-sided 95% lower
   confidence bound of its paired mean delta, `mean - t(0.95, n - 1) * sd /
   sqrt(n)`, is within that limit. The fallback also requires a point ratio no
   greater than 1.15x, and the frame rows must pass (i); it does not let a
   whole-frame regression pass on stage-row variance. The committed
   `comparison.json` is the evidence: its `base_runs` and `head_runs`, paired
   by interleaving order, provide the inputs for the calculation.

   PR #4381's Metal evidence in
   `docs/perf/fog-ceiling-retention/metal-amended/` and its
   `replication-identity/` block records why the floor is row-specific:
   paired standard deviation is 47 to 59 microseconds for `voxelCompact`, 5
   to 8 for `voxelStage1`, 1 to 4 for `voxelStage2` and
   `voxelCardinalElect`, under 1 for `fogToTrixel`, and 90 to 350 for the
   frame rows. These are between-run spreads over 300-frame
   `--auto-profile` windows on the same Metal host and session, not
   per-frame spread.

## 4. Migration status / open items

- **#2280** — LANDED: intra-tick sub-stage GPU scopes (`GpuSubStageScope`,
  `gpu_substage_timing.hpp`) wire the `voxelCompact` / `canvasClear` /
  `voxelStage2` rows and narrow `voxelStage1` to stage-1-only, on both
  backends. `VOXEL_TO_TRIXEL_STAGE_1` is untagged from the per-system observer
  (the sub-scopes reuse the freed attachment slot; Metal's clear blit is timed
  via a timestamp-aware `createBlitEncoder`). The rotating path now also has
  separate store, overflow, finalize, lighting, fog and scatter subscopes;
  the registry documents their current producer boundaries.
- **#2258** — unblocked by #2280; the lever keys on the attribution table
  (stage-1 + stage-2 dispatch-grid cost, ~evenly split) posted there.
- **#2281** — per-stage cardinal-vs-yaw delta table with existing timers
  (successor to #2256, which closed via the perf-neutral #2273); the lever
  decision is a design gate after the table exists.

## 5. What to verify when touching the timers

- Timing-only changes must be render-byte-identical with timing enabled and
  disabled.
- Disabling GPU timing skips timestamp operations. Tagged observers still look
  up their stage and may collect CPU time independently; disabled substage scopes
  return before acquiring a timer.
- After wiring sub-stage scopes, compare with the former bundle at a static
  pose on both backends. Record excluded commands and inter-encoder gaps:
  the sum need not equal the old envelope, and the difference is not by
  itself evidence of an optimization. Use a single canvas for attribution.
- Any change to which system writes a registry row updates the registry
  comment in `gpu_stage_timing.hpp` AND §1 of this doc — the registry
  comment is what stops the next misreading.
