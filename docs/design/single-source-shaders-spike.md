# Single-source shaders: spike report

The spike that `docs/design/single-source-shaders.md` § "The decision the
spike must answer" asks for. Four programs, one per Metal runtime contract,
were each produced by both candidate routes and read four ways. This page
reports the readings and names the row of the design's "Spike result" table
they select. The route is the owner's decision; nothing here chooses it.

Only this page merges. The generator, the prelude, the generated Metal and
the reshaped kernels live on an unmerged branch:

| | |
|---|---|
| scratch branch | `spike/5472-single-source-shaders`, head `e11f99926b8ed7666372feca78ec9c16ecd78bf6` |
| base of both branches | `4153b2e12`: master `2ed93c669` plus the Metal capture in `docs/perf/single-source-shaders/2ed93c669/` |
| glslang | tag `vulkan-sdk-1.4.363.0`, commit `e1b562a8bed273a02f30b59b66a5d499793cede5` |
| SPIRV-Cross | tag `vulkan-sdk-1.4.363.0`, commit `f11ba9f0b21ba8fc15153d50a2a1ae31ab1cf8f7` |
| host | Apple M4 Max, 14 cores, 36 GB, macOS 27.2.1 (26B131), slug `darwin-arm64-m4-max-m4-max` (the capture's host) |
| Metal compile defaults | `newLibrary(source, nil)` compiles as MSL 4.0 (`__METAL_VERSION__` 400) with fast math on (`MTLCompileOptions.mathMode` fast, `__FAST_MATH__` defined) and `preserveInvariance` off |
| measured | 2026-12-09 and 2026-12-10, `macos-debug` preset |

The host has no offline Metal compiler (`xcrun --find metal` fails), so every
compile reading is the runtime compiler the engine itself calls.

## The two routes as built

**Route (c), generated MSL.** A scratch C++ tool, `glsl2msl`, with its own
CMake build that fetches glslang and SPIRV-Cross at the tags above. It parses
one GLSL stage with glslang (OpenGL client 450, SPIR-V 1.0, no SPIR-V
optimizer), resolves `#include` by the engine's rule, and drives the
SPIRV-Cross `CompilerMSL` API to emit one Metal file with MSL 3.0 as the
target language. The cell is that file in place of the hand-written one.

**Route (b), shared body.** The Metal entry declaration stays hand-written.
It includes a prelude, `metal/ir_glsl_dialect.metal` (107 lines), declares a
context struct whose members carry the GLSL global names, and `#include`s the
GLSL body *inside* that struct. The body's functions become member functions
and see every resource as a bare name; the entry builds the context and calls
`context.main()`. The cell is that entry file, the prelude and the GLSL files
it now shares.

## Readings

`base` is the hand-written Metal at `4153b2e12`. Every cell was built into
`IRPerfGrid` by `fleet-build` and run through the engine.

| Program | Route | Metal compiles | Render regression | Frame time, 4% bound | Cold compile (base) |
|---|---|---|---|---|---|
| `c_per_axis_cell_compact` | (c) | yes | 63 of 63 PASS | inside (−2.47%), rotated scene | 43.9 ms (40.7) |
| `c_per_axis_cell_compact` | (b) | yes | 63 of 63 PASS | inside (+1.84%), rotated scene | 77.4 ms (40.7) |
| `c_voxel_to_trixel_stage_1` | (c) | yes, after one fix | 63 of 63 PASS | outside in `sdef` (+4.47%), inside in `sdef2` (−2.38%) | 207.0 ms (137.7) |
| `c_voxel_to_trixel_stage_1` | (b) | yes, after one fix | 63 of 63 PASS | inside in `sdef` (+3.04%), outside in `sdef2` (−4.68%) | 138.4 ms (137.7) |
| `c_light_overflow_faces` | (c) | yes | 63 of 63 PASS | inside (−1.70%), rotated scene | 372.0 ms (306.6) |
| `c_light_overflow_faces` | (b) | yes, after two fixes | 63 of 63 PASS | inside (−2.02%), rotated scene | 348.6 ms (306.6) |
| `v_`/`f_framebuffer_to_screen` | (c) | yes | 63 of 63 PASS | outside in `sdef` (−4.04%) and `sdef2` (−4.50%) | 54.3 ms (53.3) |
| `v_`/`f_framebuffer_to_screen` | (b) | yes, after one fix | 63 of 63 PASS | inside in `sdef` (−3.26%) and `sdef2` (−3.92%) | 92.8 ms (53.3) |

How each column was read:

- **Metal compiles.** The engine aborts on a Metal compile error
  (`Metal shader compile failed for '<file>'`, exit 134) and asserts when a
  compute pipeline state cannot be built, so a clean run is a compile and a
  pipeline build. No cell reached the plan's limit of three distinct fixes; a
  fix here is one change of approach after a compiler rejection, and each is
  described under the route below. Outside the engine, a probe compiled each
  cell and reflected its pipeline: every cell binds the same buffer and
  texture indices as the hand-written kernel. The route (c) stage-1 kernel
  also reads texture 1, the distance image whose width it takes; its Render
  regression result shows the engine binds that image there.
- **Render regression.** `python3 scripts/render-verify.py --target IRPerfGrid`,
  nine passes of seven shots. The base is 63 of 63 PASS, and so is every
  cell. No row moved and no reference was re-blessed.
- **Frame time.** The capture's three-run rule: the worst frame `avg` cell
  of the cell's run against its base, in a session whose base repeat held
  the 4% bound. A negative figure is the cell running faster. Sessions, run
  directories and the per-cell detail are under [§ Frame time](#frame-time).
- **Cold compile.** Median of five `newLibrary` calls on the include-resolved
  source, each call salted with a unique unused constant so none is served
  from a cache; hand-written base in brackets. Read under
  [§ Cold compile](#cold-compile).

## Which run created each program

The design left open whether `IRPerfGrid` creates all four. It does, and its
Render regression manifest dispatches all four. Both were checked with
controls rather than by reading the code.

| Program | Created by | Control that proves dispatch | Rows the control moved |
|---|---|---|---|
| `c_per_axis_cell_compact` | every `IRPerfGrid` run | kernel returns at once | 36 of 63: `zoom1_rot`, `zoom4_rot`, `zoom4_pan`, `zoom4_rot_pan` in all nine passes |
| `c_voxel_to_trixel_stage_1` | every `IRPerfGrid` run | visible-voxel body returns at once | 63 of 63 |
| `c_light_overflow_faces` | every `IRPerfGrid` run | kernel writes one constant colour | 6 of 63: `cycle_zoom1_rot`, `cycle_zoom4_rot`, `cycle_zoom4_rot_pan` in the `static_cycle` and `static_cycle_dynamic` passes |
| `framebuffer_to_screen` | every `IRPerfGrid` run | route (c) bundle generated without the texture-coordinate flip | 63 of 63 |

Creation was read with an `#error` in each Metal file in turn: the first pass
of Render regression
(`IRPerfGrid --auto-screenshot 10 --mode voxel_set --no-overlay --wave-amplitude 0 --subdivision-mode none --no-occlusion-cull`)
dies with `Metal shader compile failed` for each of the four. Programs
compile when their system is created; a compute pipeline state is built at
its first dispatch.

Both controls on the per-axis kernels leave the shots before the first
rotation untouched. The default perf matrix never rotates the camera, so it
exercises stage 1 and the raster bundle only. The frame-time runs for the
other two programs therefore use the pose of the tracked rotated shots
([§ Frame time](#frame-time)).

## Route (c): what the contract needed from the generator

The generator reproduces each contract, but not from GLSL alone. Each item
is something SPIRV-Cross does not know and the tool or the GLSL had to say.

- **Entry name.** The SPIR-V entry point is renamed to the file stem.
- **Buffer and texture indices.** SPIRV-Cross keys its binding table by
  stage, set and binding. OpenGL has four binding namespaces (uniform
  blocks, storage blocks, sampler units, image units) that overlap, so the
  tool first rewrites every resource to a private binding and then maps:
  block binding N to buffer N, sampler unit N to texture N, image unit N to
  texture N.
- **Thread-group size.** The C++ table stays in charge; GLSL `local_size`
  only feeds `gl_WorkGroupSize`. Stage 1 is tuned apart on Metal, `(2,3,32)`
  against `(2,3,8)`, and its lane packing differs with it. Generated from
  unmodified GLSL the kernel compiles with the OpenGL shape. The cell adds
  `#ifdef IR_TARGET_METAL` to three GLSL files (29 changed lines), with the
  tool defining the macro.
- **Image atomics.** Below MSL 3.1 SPIRV-Cross emulates `imageAtomicMin` on
  an `atomic_int` buffer indexed `y * width + x`, which is the engine's
  scratch layout, at the buffer index the tool names (16). Two joints hold
  this together. SPIRV-Cross also emits a function constant for the row
  alignment, and the engine's `newFunction(name)` cannot build a pipeline
  from a function that has one (`cannot be used to build a pipeline state.
  Use newFunctionWithName:constantValues:`); the tool folds the constant to
  its default by editing the generated text. That was this cell's one fix.
  And from MSL 3.1 up SPIRV-Cross emits native texture atomics instead,
  which drops the scratch-and-resolve contract, so the tool is pinned to MSL
  3.0 output while the runtime compiles it as 4.0. The native path was not
  measured.
- **Slot remap.** `--image 4=10 --image 5=11 --image 6=12` sends the three
  per-axis images to textures 10 to 12 while sampler units 3 and 5 keep
  their numbers. The bind site is unchanged.
- **In-shader samplers.** Each sampler unit is given a filter and address
  mode on the command line and becomes a `constexpr sampler`. Without that
  SPIRV-Cross declares sampler-state arguments the engine never binds.
- **Buffer length.** `sunDepthBuf.length()` makes SPIRV-Cross ask for a
  buffer-size buffer at index 25, which the engine occupies. The cell
  replaces the three call sites with a macro that is `.length()` on OpenGL
  and the capacity-word arithmetic of the hand-written twin on Metal (16
  changed lines in three files).
- **Raster adapters.** `--flip-y` supplies the clip-`y` negation. Nothing
  supplies the texture-coordinate flip: the bundle generated from unmodified
  GLSL fails 63 of 63, and the cell adds a five-line `#ifdef` to the vertex
  GLSL. The two stages are generated separately and concatenated into the
  one file, and the vertex stage's `[[stage_in]]` attributes 0 and 1 match
  the C++ vertex descriptor.

So route (c) leaves no hand-written Metal for these four programs, at the
price of per-program generator arguments, Metal conditionals in five GLSL
files, and two joints against SPIRV-Cross behaviour that a version bump can
move. `route_c/generate.sh --check` on the scratch branch reproduces all
five generated files byte for byte from the arguments it lists.

## Route (b): what the entry file and the GLSL needed

The context struct was enough for resources in all four programs. Metal
accepts member functions, a member named `main`, member templates, default
member initializers and reference members into the `constant` and `device`
address spaces, so a uniform-block field reaches the body as
`constant T &name`.

Macros were needed in two places only: `IR_OUT(T)` and `IR_INOUT(T)` for
`out` and `inout` parameters, which have no spelling both compilers accept
(one site in stage 1), and the buffer-length macro route (c) also needs.

What the GLSL side changed:

- Each kernel file splits into a wrapper holding the version line and the
  resource declarations, and a `_body.glsl` both compilers read.
- Resource declarations inside shared includes are fenced with
  `#ifndef IR_METAL_CONTEXT`.
- One vertex-shader local was renamed: `ivec2 textureSize = textureSize(...)`
  is legal GLSL and not legal C++. That was the raster cell's one fix.

What the Metal side keeps by hand:

| Program | Entry file | Twins it no longer includes |
|---|---|---|
| `c_per_axis_cell_compact` | 23 lines (hand-written kernel: 40) | none; the kernel was one file |
| `c_voxel_to_trixel_stage_1` | 169 lines (was 15) | `metal/c_voxel_to_trixel_stage_1_body.metal` and `metal/ir_voxel_face_select.metal`, 975 lines; four twins (1,507 lines) stay |
| `c_light_overflow_faces` | 245 lines (was 168, body included) | six files, 680 lines: `metal/ir_sun_shadow_sample.metal`, `metal/ir_sun_geometry_storage.metal`, `metal/ir_per_axis_shadow.metal`, `metal/ir_world_lighting.metal`, `metal/ir_surface_light_volume.metal`, `metal/ir_surface_material.metal`; 13 twins (2,560 lines) stay |
| `framebuffer_to_screen` | 74 lines (hand-written bundle: 39) | none; the bundle was one file |

The entry files are longer than their bodies suggest because every
uniform-block field is spelled twice, as a reference member and in the
context's initializer list (28 frame-data and 11 fog fields in stage 1), and
because structs the body uses in declarations are copied in by hand.

Two things did not work, and shaped the result:

- **The whole include closure inside the struct.** Tried first on the
  overflow kernel and rejected by the compiler: a member constant is not a
  constant expression in a `case` label, and resource-free helpers use `out`
  parameters and struct constructors throughout. The second approach
  compiled: resource-free includes stay Metal twins at global scope, and
  only the includes that touch a resource move into the struct. Those twins
  are the ones the design's first slice shares by other means. The cell
  marks their GLSL files as already included with a `#if 0` block, which
  leans on the engine's include resolver ignoring preprocessor conditionals
  and is not a mechanism to keep.
- **The stage-1 body on first compile** lacked four names the Metal side
  must supply (a struct declared in a fenced include, the `out` spelling,
  the component-wise comparison functions, the fog block's struct). One
  round of additions fixed all four.

Includes that differ on purpose (`ir_constants`, `ir_voxel_dispatch`) stay
Metal twins under (b), so the thread-group tuning needs no GLSL conditional.

The OpenGL side could not be run on this host. As a stand-in, every GLSL file
a cell edits was translated by glslang with and without the edit, with the
Metal macro undefined: the output is identical for every file except the
vertex stage, which differs by the renamed local only.

## Cold compile

Median of five `newLibrary` calls, milliseconds, taken back to back under
the GPU lock. The first call of each five runs 23 to 32 ms over the rest.

| Program | base | (c) | (b) |
|---|---|---|---|
| `c_per_axis_cell_compact` | 40.7 | 43.9 | 77.4 |
| `c_voxel_to_trixel_stage_1` | 137.7 | 207.0 | 138.4 |
| `c_light_overflow_faces` | 306.6 | 372.0 | 348.6 |
| `framebuffer_to_screen` | 53.3 | 54.3 | 92.8 |

- Route (c) costs 1 to 3 ms on the two small programs and 65 to 69 ms on the
  two large ones (+50% on stage 1, +21% on the overflow kernel), although
  its resolved source is smaller (stage 1: 50,786 bytes in one file against
  117,149 in seven). The cause was not investigated; the SPIR-V is
  unoptimized.
- Route (b) costs 37 to 42 ms on each program except stage 1. The first
  prelude cost 60 to 114 ms on every program, because two of its structs
  were not templates and each completed a texture class nobody sampled. A
  texture type a translation unit completes costs about 40 ms: an empty
  kernel compiles in 2.1 ms, in 86.9 ms after including that prelude, and in
  8.9 ms after including the one measured here, whose sampler helpers are
  all templates. What remains on the small programs was not traced.
- `newLibrary` is the front end only. The pipeline-state build that follows
  is cached by Metal across runs: the probe saw 0.9 to 1.8 ms on programs it
  had built before and 248.8 ms on one it had not. That cost is in neither
  column.

## Frame time

The rule is the capture's (`docs/perf/single-source-shaders/2ed93c669/README.md`
§ "How a later head is read against this"): base, base again, then the head,
back to back; the reading counts only when every frame `avg` cell of the
repeat is within 4% of the base, and then every cell of the head must be
too. Every run is one `ir-perf-grid` matrix of 12 cells, 300 frames each,
with all 12 cells `RESULT=CLEAN`.

Three departures from the rule as written, all recorded on the scratch
branch beside the run directories:

- **One base pair serves the cells that share a matrix.** A session is
  base, base again, then each cell in turn. Each reading still names three
  run directories.
- **Runs the quiet-window guard rejected were re-run.** `ir-perf-grid`
  exited 76 on 13 of the 40 attempts the sessions made, each naming another
  fleet session active on the host. A rejected run is set aside before any
  reading is taken and re-run under a new label, up to three attempts.
- **Two programs are read on a rotated scene.** `--yaw 0.35`, the pose of
  the tracked rotated shots, is added to every matrix cell for the compact
  and overflow kernels. The base runs there sample both: `perAxisCellCompact`
  in every cell, and `lightingOverflow` over up to 38,886 overflow entries.
  The scene of the `static_cycle` pass (`--wave-freeze --static-cycle` as
  well) was tried first for the overflow kernel. Its own base-to-repeat
  moved 7.90% and 9.95% in two sessions, so nothing is read from it.

Base runs are a clean tree at the scratch branch's `2dcf77035`, which
differs from `4153b2e12` under `spike/` and by a pass-through flag in
`scripts/perf/perf_grid_matrix.sh` only. Cell runs record `git_dirty` true
because a cell is an overlay copied over that tree.

Sessions in the order they ran. Run directories are named `2dcf77035-<label>`
for a base and `2dcf77035-dirty-<label>` for a cell.

| Session | Scene | Base | Base repeat | Repeat worst | Cell runs |
|---|---|---|---|---|---|
| `sdef` | default | `sdef-base-try3` | `sdef-base2` | 2.71%, counts | `sdef-c-stage1`, `sdef-b-stage1-try2`, `sdef-c-raster`, `sdef-b-raster-try2` |
| `srot` | rotated | none: three attempts rejected | | | |
| `srsc` | static cycle | `srsc-base` | `srsc-base2` | 7.90%, not measured | `srsc-b-overflow`; the (c) run was rejected three times |
| `sdef2` | default | `sdef2-base` | `sdef2-base2` | 3.65%, counts | `sdef2-c-stage1-try2`, `sdef2-b-stage1`, `sdef2-c-raster-try2`, `sdef2-b-raster` |
| `srot2` | rotated | `srot2-base` | `srot2-base2` | 3.09%, counts | `srot2-c-compact`, `srot2-b-compact` |
| `srsc2` | static cycle | `srsc2-base` | `srsc2-base2-try2` | 9.95%, not measured | `srsc2-c-overflow`, `srsc2-b-overflow` |
| `srot3` | rotated | `srot3-base` | `srot3-base2` | 2.02%, counts | `srot3-c-overflow`, `srot3-b-overflow` |

Worst frame `avg` cell of each head against its base, and the GPU stage
time of the program's own stage summed over the 12 cells (base / repeat /
head, ms; the bound does not cover it):

| Cell | Session | Worst frame `avg` cell | Verdict | Stage time |
|---|---|---|---|---|
| stage 1 (c) | `sdef` | `zoom=1,sub_mode=full` 10.97 → 11.46 (+4.47%) | outside | `voxelStage1` 7.79 / 7.53 / 7.81 |
| stage 1 (c) | `sdef2` | `zoom=1,sub_mode=position_only` 11.33 → 11.06 (−2.38%) | inside | `voxelStage1` 7.89 / 7.80 / 7.80 |
| stage 1 (b) | `sdef` | `zoom=1,sub_mode=none` 10.85 → 11.18 (+3.04%) | inside | `voxelStage1` 7.79 / 7.53 / 8.01 |
| stage 1 (b) | `sdef2` | `zoom=1,sub_mode=position_only` 11.33 → 10.80 (−4.68%) | outside | `voxelStage1` 7.89 / 7.80 / 8.35 |
| raster (c) | `sdef` | `zoom=2,sub_mode=none` 11.15 → 10.70 (−4.04%) | outside | `fbToScreen` 0.60 / 0.62 / 0.63 |
| raster (c) | `sdef2` | `zoom=1,sub_mode=position_only` 11.33 → 10.82 (−4.50%) | outside | `fbToScreen` 0.62 / 0.67 / 0.64 |
| raster (b) | `sdef` | `zoom=1,sub_mode=position_only` 11.05 → 10.69 (−3.26%) | inside | `fbToScreen` 0.60 / 0.62 / 0.63 |
| raster (b) | `sdef2` | `zoom=1,sub_mode=none` 11.23 → 10.79 (−3.92%) | inside | `fbToScreen` 0.62 / 0.67 / 0.65 |
| compact (c) | `srot2` | `zoom=8,sub_mode=position_only` 12.93 → 12.61 (−2.47%) | inside | `perAxisCellCompact` 1.274 / 1.273 / 1.282 |
| compact (b) | `srot2` | `zoom=2,sub_mode=none` 13.59 → 13.84 (+1.84%) | inside | `perAxisCellCompact` 1.274 / 1.273 / 1.285 |
| overflow (c) | `srot3` | `zoom=8,sub_mode=none` 12.97 → 12.75 (−1.70%) | inside | `lightingOverflow` 0.503 / 0.502 / 0.519 |
| overflow (b) | `srot3` | `zoom=4,sub_mode=full` 14.37 → 14.08 (−2.02%) | inside | `lightingOverflow` 0.503 / 0.502 / 0.505 |
| overflow (b) | `srsc` | not graded | not measured | |
| overflow (c), (b) | `srsc2` | not graded | not measured | |

`sdef` is the first default session. `sdef2` repeats it because `sdef` put
two cells outside the bound, and is reported whole. No session that produced
a run is left out of this page.

What the sessions show:

- On the rotated scene all four cells are inside the bound. Their own
  sub-stage times sit within 1% of the base, except the route (c) overflow
  kernel at +3%.
- On the default scene, by the rule as written, four of the eight head runs
  are outside the bound. Three of those four are the head running *faster*
  than the base, and no head is outside in the same cell twice.
- Every excursion is in a `zoom=1` or `zoom=2` cell, where the frame is
  paced at 120 Hz and the program's own stage is 0.05 to 0.3 ms of an 11 ms
  frame. The same cells carry the largest base-to-repeat differences
  (2.71% and 3.65%).
- The stage time of the route (c) cells is level with the base in both
  default sessions. Stage 1 under route (b) reads 3% to 6% over the base in
  both. The capture saw the same-commit GPU frame envelope move by up to
  22%, so that is a direction to check at migration, not a finding.

The capture's rule reads one session. This page grades a cell read in two
counted sessions as inside only when it is inside in both, because no rule
lets a later session overwrite an earlier one that counted. On that reading
route (c) fails stage 1 (`sdef`, +4.47%) and the raster bundle (both
sessions), and route (b) fails stage 1 (`sdef2`, −4.68%). The closing lines
select rows on that reading.

The same sessions also bear on the gate itself, which the owner may want to
weigh. A 4% bound taken from one base pair was crossed in half of the eight
default-scene head runs. No excursion repeated in the same cell, three of the
four are the head running faster, and route (c)'s own stage time is level
with the base in every one. Applied per kernel at migration, as the design
places it, a gate read this way would refuse about every second kernel on
readings like these.

## Limits

- The OpenGL side of every GLSL edit is unbuilt and unrun; the glslang
  comparison above is the only evidence it is unchanged.
- Route (c) was measured without a SPIR-V optimizer and at MSL 3.0 output
  only. Native texture atomics (MSL 3.1 and up) were not tried.
- Route (b)'s `#if 0` include marking and its hand-copied structs are
  spike scaffolding. A real slice would need the resolver, or a generated
  header, to carry them.
- Four programs stand for the whole shader set. The contracts were chosen
  to be the hard ones, but a kernel with a construct none of these four
  uses can still fail either route.
- Frame `avg` is paced, so it is blind to a kernel change that stays under
  the frame interval; the stage times are the only signal there and are not
  bounded.

## Reproducing a cell

On the scratch branch, from `spike/single-source-shaders/`:

| Step | Command |
|---|---|
| build the generator | `cmake -S route_c -B <dir> -DCMAKE_BUILD_TYPE=Release`, then `cmake --build <dir>` |
| regenerate or check route (c) | `route_c/generate.sh [--check]` |
| apply a cell, or restore the tree | `apply.sh <cell>`, `apply.sh base` |
| Render regression on a cell | `check-cell.sh <cell>` |
| compile outside the engine, reflect bindings | `probe-cell.sh <cell> <file.metal> --entry <name>` |
| cold compile, all cells | `coldcompile.sh` |
| frame-time session | `perf-session.sh <tag> <default\|rotated\|rotated-static-cycle> <cell>:<stage>...` |

Cells are `c-compact`, `b-compact`, `c-stage1`, `b-stage1`, `c-overflow`,
`b-overflow`, `c-raster`, `b-raster`; the controls are `control-break-*`,
`control-dispatch-*` and `c-raster-unmodified`. The recorded outputs are in
`runs/` there: the Render regression tally of every cell and control, both
cold-compile passes, the host defaults, and every frame-time run directory
with its evaluation.

## What the readings select

One line per contract, each naming the row of the design's "Spike result"
table that the readings select, with frame time graded by the gate as
written ([§ Frame time](#frame-time)). Offered to the owner as a
recommendation.

- **Kernel with no scratch** (entry name, buffer indices, thread-group size
  from the C++ table): both routes compile, hold 63 of 63 and sit inside the
  bound. With the image-atomic contract failing on speed for both routes,
  this selects **"Only the kernel without scratch and the slot-remap kernel
  hold"**.
- **Image-atomic kernel on the hot path** (scratch-and-resolve store path):
  both routes compile, keep the scratch contract and hold 63 of 63, but each
  is outside the bound in one of the two counted default sessions: route (c)
  4.47% slower in `sdef`, route (b) 4.68% faster in `sdef2`. Neither holds at
  hand-written speed, so "(c) fails on atomics or speed, (b) holds" is not
  selected either. Selects **"Only the kernel without scratch and the
  slot-remap kernel hold"**: the 16 scratch kernels stay hand-written on
  Metal. Route (c) also holds here only through two joints (the folded
  function constant and the MSL 3.0 pin) and at +69 ms of cold compile.
- **Slot remap** (`c_light_overflow_faces`): both routes hold, route (c) with
  three image arguments and two sampler arguments on its command line.
  Selects **"Only the kernel without scratch and the slot-remap kernel
  hold"**. The row "A route fails the slot-remap kernel" is not selected, so
  no list of same-unit kernels is owed.
- **Raster bundle**: both routes compile and hold 63 of 63, route (c) with
  one Metal conditional in the vertex GLSL for the texture-coordinate flip.
  Route (c) is outside the bound in both counted default sessions (−4.04%,
  −4.50%) and route (b) is inside in both. For route (c) this selects **"A
  route holds on compute and fails the raster bundle"**: route (c) covers
  compute only, and the 29 raster bundles stay twinned until a separate
  raster decision. Route (b) holds the raster bundle.

On the gate as written, no route holds on all four, so the row "(c) holds on
all four" is not selected. Both routes hold the kernel without scratch and
the slot-remap kernel, neither holds the image-atomic kernel at hand-written
speed, and only route (b) holds the raster bundle.

The two rows above rest on four frame-time excursions, each a single
default-scene session in a `zoom=1` or `zoom=2` cell. If the owner replaces
the gate and reads those excursions as noise, every contract would select
"(c) holds on all four". Route (b), which also compiled and held 63 of 63 on
all four, would then be the fallback. Replacing the gate is the owner's
call, and this page does not make it.
