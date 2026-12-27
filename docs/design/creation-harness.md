# Creation harness: what the engine owns so a creation is thin composition

**Status:** design, awaiting the repository owner's decision. Nothing here is
implemented.

A creation is an executable built on the engine: a demo, an editor, the
launcher. Each wires its own pipelines, lit canvas, capture systems and
command line, usually starting from a copy of the nearest demo
(`creations/demos/CLAUDE.md:22`). This document measures what that has
produced, names the pieces the engine should own, and orders the work as
one-PR slices, each with the validator that proves it.

Measured on master `e94ff3913` on 2026-12-08, over the 144 tracked `.cpp` and
`.hpp` files under `creations/` (73,072 lines, 34 creation directories, 52
executables; the Bazel smoke fixture is excluded). Dated line counts, commit
counts and the two cited commits come from git history; every other figure
is read from that tree. Nothing was built or run, and a reading that needs a
build or a run is marked **not run**.

## Recommendation

Give pipeline order, the lit canvas, the frame hook and the capture exit one
engine-owned home each, prove every adoption with a pipeline listing
validator, and hold the result with two ratchets. Do not build a demo
framework.

The finding that shapes the plan is that sharing is not where the lines are.
The five largest entry files grew 7.7x in six months and hold 46% of creation
C++, and more than four fifths of `creations/` is fixture bodies, test harness
and editor logic. The pieces below move about 3,600 lines out of `creations/`
and add about 2,750 of engine code, tests, lints and validators: a net of
roughly 800 lines, about 1% ([§ What the lines buy](#what-the-lines-buy)).
They are worth doing because each gives one contract one owner. The bulk is
addressed by file seams and a size ratchet, not by sharing.

### Engine-owned pieces

| # | Piece | Home | Replaces |
|---|---|---|---|
| A | `IRPrefab::Pipeline::present()` and `voxelUpdate()`: bundles over a data-only stage table | `engine/prefabs/irreden/render/pipeline_suite_registry.hpp` (tables) and one creating header per suite | the present tail hand-listed in 33 files; the five-stage voxel UPDATE chain in 12 |
| B | `IRPrefab::Pipeline::worldRender(with)`: the seven-stage lit core plus optional stages at their table position; it attaches the lit-canvas components itself | `pipeline_suite_world_render.hpp`; the attach in `lighting_canvas.hpp` | 18 lit stage lists; 13 hand attaches |
| C | Lit-canvas check: `LIGHTING_TO_TRIXEL` warns once when it is registered and matches no canvas | the stage | a silent unlit render (five demos today) |
| D | `IRSystem::createFrameSystem(name, fn)`; `IRSystem::insertBefore` / `insertAfter(list, SystemName, id)` | `engine/system` | 95 empty-tick pseudo-systems; 15 `std::find` splices; three anchor components in `engine/video` |
| E | Capture: `--auto-profile` as an engine argument a creation's own declaration can shadow; `IREngine::appendCaptureSystems` | `IRArgs`, `ir_engine.hpp` | 7 declare-and-close blocks; 33 warm-up read-backs; 11 hand-built configs |
| F | `IRPrefab::Widget::inputSystems(kinds)` / `renderSystems(kinds)` | `engine/prefabs/irreden/render/widgets.hpp` | 6 creation copies and the one private to `SettingsMenu` |
| G | Pipeline listing: one log line per pipeline, and `scripts/pipeline-verify.py` | `engine/system`, `scripts/` | comparing two pipelines by reading two files |

How far each bundle reaches today: `present()` resolves with no argument in
19 of the 33 files and takes one to four optional stages in the other 14.
`voxelUpdate()` matches 12 files, and in 5 of them the five stages are one
contiguous run. `worldRender()` resolves with no argument in none of the 18,
so its value is the order, the create-order check and the attach, not a
shorter call site. Tier 2 (named scenes, shared GUI-session scripting, a CMake
helper) is decided after Tier 1.

### Two ratchets

Both follow `scripts/lint_instruction_size.py`: a per-file baseline that
`--update-baseline` may lower and never raise, `--against <ref>` through
`scripts/ratchet_against.py`, and a raise that is a hand edit a reviewer
reads. Both list files with `git ls-files`, so an ignored subtree is unread.

1. **Creation pipeline ratchet.** A tracked `creations/**` file may not gain a
   raw `createSystem<IRSystem::X>()` whose `X` has a row in a suite table, or
   an empty-tick pseudo-system. A new file starts at zero; Lua is outside it.
2. **Creation size ratchet.** A class cap of 1,000 lines for a creation source
   file, with shrink-only budgets for oversized files and their creation
   directories and a 10-line warning band for those budgets. The entry
   files split by the seam work now fit within the hard 2,000-line cap for
   every tracked `main*.cpp`. The temporary directory allowance has ended.

Neither lands first. A ratchet a worker cannot satisfy produces budget raises
and copied helpers, so each waits for the seam that makes compliance possible
(slices 7 and 13 in [§ Migration order](#migration-order)).

### First slice

One PR, sharing no file with a pull request open at the snapshot:

1. `SystemManager` logs `PIPELINE <EVENT>: NAME#id ...` once per event. Ids
   are monotonic (`engine/system/include/irreden/system/system_manager.hpp:372`),
   so they give create order.
2. `scripts/pipeline-verify.py` records a target's listing and compares a
   later run against it, under `--auto-screenshot 10` (capture) and
   `--exit-after-frames 10` (interactive). It reports `IDENTICAL` (names,
   order and create rank), `CREATE-ORDER` (each moved rank printed) or `FAIL`.
   Its suite plants a swapped pair, a dropped stage and a moved rank.
3. The lit-canvas check (piece C).
4. The stage tables, and `present()` / `voxelUpdate()` with no options yet.
   `creations/demos/analytic_oracle/main.cpp` adopts both and
   `creations/demos/lua_perf_grid/main_lua.cpp` adopts `present()`. Both
   create these stages in table order today, so the listing must read
   `IDENTICAL`, which proves the registration unchanged without pixels.

| Validator | Reading that proves it |
|---|---|
| Build | `fleet-build --target IRAnalyticOracle`, `--target IRLuaPerfGrid` and `--target IRSceneReset` green on `macos-debug` |
| Pipeline listing (new row in `VALIDATION-RENDER.md`) | `python3 scripts/pipeline-verify.py --target IRAnalyticOracle` and `--target IRLuaPerfGrid` print `IDENTICAL` for UPDATE, INPUT and RENDER in both configurations against the listing recorded at the PR's first commit; `--target IRSceneReset` shows the lit-canvas warning once and `--target IRAnalyticOracle` shows none |
| Pipeline listing, own suite | `bash scripts/tests/run_all.sh` reports `PASS  test_pipeline_verify.py` with a non-zero test count |
| Render regression | `python3 scripts/render-verify.py --target IRLuaPerfGrid` reports 2/2 PASS at match 100.0, max delta 0; `--target IRAnalyticOracle` passes its structural row |
| Perf gate | `perf-gate.yml` green, `IRLuaPerfGrid` cells inside the gate |
| Header conventions | `cmake -DPROJECT_ROOT=$PWD -P cmake/run_header_checks_standalone.cmake` clean for the three new headers |
| Format, Whitespace, Python lint | clean on the branch's changed lines and on `scripts/` |
| Instruction size, Instruction refs, Fleet tool tests | pass with the new validator row, its name on the index's area line (`bash scripts/fleet/tests/run_all.sh --only validation_index`) and a pointer in `creations/demos/CLAUDE.md` |
| Open-PR overlap | `fleet-pr-overlap --base master` prints a clean `VERDICT:` |

It adds nothing to `test/CMakeLists.txt`, which two open pull requests hold,
and leaves `engine/prefabs/irreden/render/CLAUDE.md` and
`engine/world/src/world.cpp` alone. If nothing after it is approved, the
listing, the validator and the lit-canvas check still stand on their own.

## Evidence

### Five entry files grew 7.7x in six months

| File | 2026-06-01 | 2026-08-01 | 2026-10-01 | 2026-11-01 | Snapshot | Commits since 2026-09-01 |
|---|---:|---:|---:|---:|---:|---:|
| `creations/editors/voxel_editor/main.cpp` | 2,288 | 3,784 | 4,738 | 7,807 | 13,196 | 69 |
| `creations/demos/shape_debug/main.cpp` | 948 | 2,717 | 4,159 | 6,094 | 7,545 | 68 |
| `creations/demos/fog_demo/main.cpp` | none | 1,072 | 2,921 | 5,832 | 5,951 | 37 |
| `creations/demos/canvas_stress/main.cpp` | 454 | 1,922 | 2,846 | 4,359 | 4,514 | 60 |
| `creations/demos/perf_grid/main.cpp` | 713 | 1,425 | 2,124 | 2,230 | 2,551 | 35 |
| **Sum** | 4,403 | 10,920 | 16,788 | 26,322 | 33,757 | |

Dated cells move by under 90 lines with the choice of boundary commit. The
editor's file gained about 5,400 lines after 2026-11-01. The rule meant to
stop this has no executor: "If a demo is growing its own architecture, split
it" (`creations/demos/CLAUDE.md:41-43`).

### Where the lines are

| Part of `creations/` | Lines | Share |
|---|---:|---:|
| Entry files (53 `main*.cpp`): includes, `main()`, pipeline registration functions, command registration, argument declare and read | about 12,300 | 17% |
| Entry files: scene construction | about 6,000 | 8% |
| Entry files: probes, fixtures, scripted-session checks, edit tools, tables | about 27,600 | 38% |
| Voxel editor outside `main.cpp` (71 files; 11,390 lines in 16 of them are scripted-session harness) | 21,224 | 29% |
| Other non-entry files (shape_debug fixtures, the lighting family header, the font maker) | 5,860 | 8% |

The entry-file rows classify functions by name and are approximate. The first
row is mostly not boilerplate either: 1,623 of its lines are the editor's
`initSystems` (27 inline panel controllers) and 526 are `fog_demo`'s `main()`
(flag validation). The repeated blocks below are all that sharing can reach.
One piece already works and is the model: all 331 flag declarations (288
distinct) go through `IRArgs`, with no `strcmp` loop (`engine/CLAUDE.md:21-66`).

### Repeated blocks

| Block | Copies | How the copies vary | Engine facility today |
|---|---|---|---|
| Present tail (`TRIXEL_TO_FRAMEBUFFER`, `FRAMEBUFFER_TO_SCREEN`, `GUI_CANVAS_TO_SCREEN`) | 33 files | 19 identical; `SPRITE_TO_SCREEN` added in 9, `ENTITY_CANVAS_TO_FRAMEBUFFER` in 5, `DEBUG_OVERLAY` in 4, `SCREEN_TEXT` in 1 | none |
| Voxel UPDATE chain (`LOD_UPDATE`, `PROPAGATE_TRANSFORM`, `UPDATE_VOXEL_SET_CHILDREN`, `REBUILD_GRID_VOXELS`, `REBUILD_GRID_VOXELS_IMPLICIT`) | 12 files carry all five; 27 the transform pair | contiguous in 5 of the 12; the rest splice fog reveal or a driver inside; `GATE_VOXEL_SETS_BY_LOD` in 2 | none |
| Lit world list (`BUILD_LIGHT_OCCLUSION_GRID` to `LIGHTING_TO_TRIXEL`) | 18 files | 7 stages in all 18; 8 optional stages in subsets | none |
| Main-canvas lighting attach (`C_CanvasAOTexture`, `C_CanvasSunShadow`, `C_CanvasLightVolume`, `C_TrixelCanvasRenderBehavior`) | 13 files | whether the behaviour component is set here or by `Fog::attachToCanvas` | helpers for detached canvases and for fog only |
| Widget INPUT and RENDER chains | 6 files and `settings_menu.hpp` | which widget kinds | `SettingsMenu::inputSystems()`, private to the menu |
| Empty-tick "frame hook" pseudo-system | 95 in 14 files | the filter is arbitrary: `C_Name` 29, `C_GuiElement` 25, `C_Camera` 24, `C_VoxelSetNew` 8, others 9 | none |
| `--auto-profile` declaration, read-back and count-and-close system | 7 creations | six take an optional count, one is a bare flag with `--profile-frames`; one counts UPDATE ticks | `--exit-after-frames` only |
| Auto-screenshot wire-up | 33 files read the warm-up back; 11 hand-build the config | table selection, settle frames, a capture hook | `appendAutoScreenshotIfRequested` (17 call sites; fixed arrays only) |
| Hand-rolled indexed sweep (label storage and shot vector) | 12 | zoom, pan, yaw | `IRVideo::IndexedSweepShots` (4 uses) |
| List splices by `std::find` | 15 in `shape_debug` | the anchor stage | `insertIntoPipelineBefore` / `After` act on a registered pipeline, not a list |
| CMake target file | 34 files, 686 lines | 23 are one 14 to 17-line template | `irreden_bundle_assets` |

| Stages of the 18 lit lists | Present in |
|---|---|
| `BUILD_LIGHT_OCCLUSION_GRID`, `VOXEL_TO_TRIXEL_STAGE_1`, `COMPUTE_VOXEL_AO`, `BAKE_SUN_SHADOW_MAP`, `COMPUTE_SUN_SHADOW`, `COMPUTE_LIGHT_VOLUME`, `LIGHTING_TO_TRIXEL` | all 18 |
| `SHAPES_TO_TRIXEL` 17 (absent from `ir_voxel_yaw`); `RENDERING_VELOCITY_2D_ISO` 15; `FOG_TO_TRIXEL` 11; `RESOLVE_PER_AXIS_SCREEN_DEPTH` 6; the `UPDATE_JOINT_MATRICES` / `UPDATE_VOXEL_POSITIONS_GPU` pair 4; `COMPUTE_DISTANCE_HIZ` 2; `FOG_LOS_BUILD` 2; `RENDER_STATELESS_PARTICLES_TO_TRIXEL` 2 | subsets |

History says where a shared list pays. Stages reached the lit list one or two
creations at a time. The two edits that touched every copy were in the other
two lists: `c90f5dcab` appended `GUI_CANVAS_TO_SCREEN` to the present tail in
34 creation files, and `8f81ac381` appended `REBUILD_GRID_VOXELS_IMPLICIT` to
the voxel chain in 12.

### The copies have drifted, and the drift is behaviour

| What drifted | Evidence | Consequence |
|---|---|---|
| Registration is configuration | 29 `findSystem` sites in `engine/prefabs/irreden/render/systems/`: `system_trixel_to_framebuffer.hpp:989` takes the shape-receiver lighting route only when `FOG_TO_TRIXEL` is absent; `:939`, `:943`, `:954` read `COMPUTE_SUN_SHADOW`, `SHAPES_TO_TRIXEL`, `LIGHTING_TO_TRIXEL`; `system_text_to_trixel.hpp:127-128` keys native text on `GUI_CANVAS_TO_SCREEN` and `SCREEN_TEXT` | a stage list is not a list of no-ops-unless-used; every adoption keeps each creation's exact membership |
| Five demos register a lit stack no canvas matches | `scene_reset`, `persist_roundtrip`, `chunk_streaming_smoke`, `reposition_stress` and `random_voxels` list the seven core stages, `FOG_TO_TRIXEL` and `SPRITE_TO_SCREEN`, contain no `setComponent` call and create no sprite; the archetype needs canvas components nothing attaches (`system_lighting_to_trixel.hpp:874-878`). "RENDER mirrors scene_reset's proven full lighting stack" (`creations/demos/random_voxels/main.cpp:179`) | dead stages that still flip the `findSystem` branches |
| The main-canvas attach has no owner | detached canvases and fog each have one (`engine/prefabs/irreden/render/entity_canvas.hpp:110-114`, `fog_of_war.hpp:1716-1717`); 13 files repeat the main-canvas attach and `creations/demos/ir_voxel_yaw/main.cpp:438-441` re-explains the failure | the delegated bookkeeping `.claude/rules/cpp-ecs.md` § "System-owned invariants" rules out |
| The frame hook has no engine form | "C_VoxelSetNew is the archetype filter only because the system needs SOME filter" (`creations/demos/shape_debug/main.cpp:4646-4648`); the engine's capture systems use a dedicated anchor component each (`engine/video/src/auto_screenshot.cpp:181`, `:268`, `:360`) | 95 systems declare a component they never touch |
| `--auto-profile` has engine consumers and no engine owner | `engine/tools/bin/ir-run:464` maps it to the benchmark lease and `engine/world/src/hand_off.cpp:26` parses it from a child's arguments; `IRArgs` does not know it; the seven copies disagree on its shape (`creations/demos/canvas_stress/main.cpp:2478-2479`) | a target without the block exits 2 on a flag the tooling passes |
| Twelve lit lists omit the per-axis sun resolve | the stage "Provides per-axis voxel sun-shadow casting under continuous Z-yaw" (`system_resolve_per_axis_screen_depth.hpp:6`), and `standardControlSystems()` lets a creation yaw (`engine/prefabs/irreden/render/camera_controls.hpp:49-56`) | whether those twelve lose voxel-cast shadows off a cardinal is **not run** |
| One fact in two lists | the editor's `--gui-session` help names 54 sessions and its allowed set 56 (`creations/editors/voxel_editor/main.cpp:8834-8907`; `document_workflow` and `hierarchy_workflow` are accepted and undocumented); shot labels live in each C++ table and again in `manifest.json`, paired by position (`.claude/skills/render-verify/SKILL.md:37-38`) | drift nothing detects |

**Create order has nine hard edges, and they are in the engine.** A
`getNamedResource` miss asserts in a debug build and is undefined behaviour
in release (`engine/render/include/irreden/ir_render.hpp:58-61`). Read from
the `create()` bodies (line numbers are in each consumer's `system_*.hpp`):

| Provider | Consumer `create()` | Resource |
|---|---|---|
| `VOXEL_TO_TRIXEL_STAGE_1` | `COMPUTE_VOXEL_AO` `:330`, `RESOLVE_PER_AXIS_SCREEN_DEPTH` `:220`, `BAKE_SUN_SHADOW_MAP` `:1437-1462`, `COMPUTE_SUN_SHADOW` `:298`, `LIGHTING_TO_TRIXEL` `:899`, `FOG_TO_TRIXEL` `:244` | `SingleVoxelFrameData`; the bake also takes `FogCullVisiblePlaceholder` and `RevoxelizeDetachedParamsBuffer` |
| `BUILD_LIGHT_OCCLUSION_GRID` | `COMPUTE_LIGHT_VOLUME` `:705` | `LightOcclusionGridBuffer` |
| `COMPUTE_SUN_SHADOW` | `LIGHTING_TO_TRIXEL` `:900` | `ComputeSunShadowFrameData` |
| `COMPUTE_LIGHT_VOLUME` | `LIGHTING_TO_TRIXEL` `:904-907` | `LightVolumeParamsBuffer`, `LightSourceBuffer` |

The seven stages every lit list shares are exactly the closed set under these
edges. The order of the lighting stages is written down nowhere:
`engine/prefabs/irreden/render/CLAUDE.md:39-58` has no row for any of them.
What creations say about create order is not a source. The comment at
`creations/demos/shape_debug/main.cpp:4713-4717` states a dependency of the
bake on the per-axis resolve that `system_bake_sun_shadow_map.hpp:1320-1322`
says does not exist, and 12 lit lists register the bake without the resolve.
`FOG_TO_TRIXEL` before `TRIXEL_TO_FRAMEBUFFER` is an optimisation, not an
edge: the composite compiles its fog programs lazily when `create()` did not
(`system_trixel_to_framebuffer.hpp:974-977`, `:1155-1160`).

## Proposed API

Every function returns something a creation already handles, the creation
still calls `registerPipeline`, and each piece works without the others.

```cpp
// pipeline_suite_registry.hpp: data only, no system headers, the shape of
// engine/prefabs/irreden/common/command_suite_registry.hpp.
namespace IRPrefab::Pipeline {
struct StageRow { IRSystem::SystemName name_; bool defaultOn_; };
inline constexpr StageRow kVoxelUpdate[] = {
    {IRSystem::LOD_UPDATE, true},          {IRSystem::GATE_VOXEL_SETS_BY_LOD, false},
    {IRSystem::PROPAGATE_TRANSFORM, true}, {IRSystem::UPDATE_VOXEL_SET_CHILDREN, true},
    {IRSystem::REBUILD_GRID_VOXELS, true}, {IRSystem::REBUILD_GRID_VOXELS_IMPLICIT, true},
};
inline constexpr StageRow kWorldRender[] = {
    {IRSystem::BUILD_LIGHT_OCCLUSION_GRID, true},  {IRSystem::FOG_LOS_BUILD, false},
    {IRSystem::UPDATE_JOINT_MATRICES, false},      {IRSystem::UPDATE_VOXEL_POSITIONS_GPU, false},
    {IRSystem::VOXEL_TO_TRIXEL_STAGE_1, true},     {IRSystem::SHAPES_TO_TRIXEL, false},
    {IRSystem::RENDER_STATELESS_PARTICLES_TO_TRIXEL, false},
    {IRSystem::COMPUTE_VOXEL_AO, true},            {IRSystem::RESOLVE_PER_AXIS_SCREEN_DEPTH, false},
    {IRSystem::COMPUTE_DISTANCE_HIZ, false},       {IRSystem::BAKE_SUN_SHADOW_MAP, true},
    {IRSystem::COMPUTE_SUN_SHADOW, true},          {IRSystem::COMPUTE_LIGHT_VOLUME, true},
    {IRSystem::LIGHTING_TO_TRIXEL, true},          {IRSystem::FOG_TO_TRIXEL, false},
};
inline constexpr StageRow kPresent[] = {
    {IRSystem::TRIXEL_TO_FRAMEBUFFER, true}, {IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER, false},
    {IRSystem::DEBUG_OVERLAY, false},        {IRSystem::FRAMEBUFFER_TO_SCREEN, true},
    {IRSystem::SPRITE_TO_SCREEN, false},     {IRSystem::GUI_CANVAS_TO_SCREEN, true},
    {IRSystem::SCREEN_TEXT, false},
};
struct CreateEdge { IRSystem::SystemName provider_, consumer_; };
inline constexpr CreateEdge kCreateEdges[] = { /* the nine edges above */ };
// static_assert: every edge runs forward in kWorldRender.

// Creating headers, one per suite, each including only its default-on stages.
struct Stage { IRSystem::SystemName name_; IRSystem::SystemId (*create_)(); };
template <IRSystem::SystemName N> Stage stage() {      // instantiated by the caller
    return {N, [] { return IRSystem::createSystem<N>(); }};
}
struct StageOptions { std::vector<Stage> with_; std::vector<IRSystem::SystemName> omit_; };
std::list<IRSystem::SystemId> voxelUpdate(const StageOptions & = {});
std::list<IRSystem::SystemId> present(const StageOptions & = {});
struct WorldRenderOptions { bool attachLighting_ = true; };
std::list<IRSystem::SystemId> worldRender(std::vector<Stage> with = {},
                                          WorldRenderOptions options = {});
}
namespace IRPrefab::Lighting { void attachToCanvas(IREntity::EntityId canvas); }

// engine/system
SystemId createFrameSystem(std::string name, std::function<void()> beginTick,
                           std::function<void()> endTick = {});
void insertBefore(std::list<SystemId> &, SystemName anchor, SystemId);
void insertAfter(std::list<SystemId> &, SystemName anchor, SystemId);

// engine/include/irreden/ir_engine.hpp and ir_args.hpp
void IREngine::holdAutoProfileWindow();
void IREngine::restartAutoProfileWindow();
bool IRArgs::Parser::wasProvidedBare(const char *name) const;
bool IRArgs::Parser::autoProfileBare() const;
```

| Decision | Reason |
|---|---|
| A row is default-on only when every copy of that list carries it | three present stages, seven lit stages, and the five-stage chain that 12 files carry whole. Membership is behaviour, so a default must not add a stage to an adopter |
| `RENDERING_VELOCITY_2D_ISO` and `TEXT_TO_TRIXEL` are in no table | velocity (15 of 18) stays the creation's line ahead of `worldRender()`, which keeps `UPDATE_VOXEL_SET_CHILDREN` in RENDER (`creations/demos/perf_grid/main.cpp:2105`, `creations/demos/lua_perf_grid/main_lua.cpp:475`) and the editor hook at `creations/editors/voxel_editor/main.cpp:10841-10845` outside the suite span. `TEXT_TO_TRIXEL` (12 files) heads the widget render chain and belongs to piece F |
| `SCREEN_TEXT` has its row now, default-off | the creations adopting native text add `stage<IRSystem::SCREEN_TEXT>()` instead of starting a new hand-placed list |
| The suite creates an optional stage; the caller instantiates it | `stage<N>()` passes a name and a factory, so creation follows table order while only a creation that uses a stage includes its header. A name-only `with_` would make the creating header include every optional stage: by first-party include closure, +11% to +13% lines in six of seven creations measured that list the three-stage tail (`system_screen_text.hpp` alone pulls 4,749), and +19% to +25% for an unlit creation if one header served all three suites. With factories and one header per suite, the seven add nothing. Build time and link size are **not run** |
| `worldRender()` takes additions only | the seven core stages are the closed set under the create edges, so no call can drop a provider |
| `resolve()` is pure and checks edges; a lint re-derives them | `voxelUpdate()` and `present()` accept `omit_`; `resolve()` asserts on a name outside the table and on an omitted provider whose consumer remains. A hermetic lint reads `getNamedResource` in each `create()` against the `createNamedResource` owners and fails when the table and the headers disagree |
| The suite owns the lit canvas | By default `worldRender()` ends with `Lighting::attachToCanvas(IRRender::getActiveCanvasEntity())`, which adds each of the four components only when absent, as `Fog::attachToCanvas` does. A creation whose canvas is unlit on purpose (six `shape_debug` scenes) passes `WorldRenderOptions{.attachLighting_ = false}`: the stages stay registered and the attach is skipped. The main canvas exists once `IREngine::init` returns (`engine/render/src/render_manager.cpp:57-163`). Piece C covers a pipeline listed by hand; the helper stays public for other canvases |
| A row flips to default-on by its own PR | candidates are stages the code calls idle unless used: the joint pair ("A no-op (no dispatch) unless a voxel set opts in", `creations/demos/shape_debug/main.cpp:4697-4707`) and Hi-Z ("Produces only", `:4731-4733`). Proof is `python3 scripts/render-verify.py --all` with no moved row and Perf gate cells unmoved (**not run**). A stage read by `findSystem` stays opt-in until that branch is data-driven |
| `--auto-profile` is shadowable and its window is engine-owned | engine-common arguments register in the `Parser` constructor and `Parser::add` asserts on a duplicate name (`engine/ir_args.cpp::Parser::Parser`), so a plain engine declaration would stop every creation that still declares the flag, tracked or not, at startup in a debug build. Instead a creation's declaration replaces the engine's and the engine's close-after-N consumer stands down. Unshadowed creations can hold the profile window and restart it from the next frame; the Parser's bare-occurrence query distinguishes the bare 300-frame default from an explicit count, while `--exit-after-frames` remains absolute |
| `appendCaptureSystems` lives in `ir_engine.hpp` | `engine/video` cannot read `IREngine::args()` (`engine/video/include/irreden/video/auto_screenshot.hpp:211-214`), which is why 33 files carry the read-back |
| Lua lists are outside Tier 1 | two creations compose pipelines in Lua, four files call `registerPrefabSystem<N>()`, and `engine/script/include/irreden/script/lua_pipeline_bindings.hpp` expands the shared `IR_SYSTEM_NAMES` list into Lua. The data-only table is what makes an `IRPipeline.present{...}` binding cheap later ([`objectives/lua-creation-authoring.md`](objectives/lua-creation-authoring.md)) |

### Before and after

`creations/demos/analytic_oracle/main.cpp`: a five-stage UPDATE list
(`:126-133`), a 13-entry RENDER insert (`:139-160`), a four-line attach
(`:196-201`) and 19 stage and canvas-component includes become:

```cpp
void initSystems() {
    using IRPrefab::Pipeline::stage;
    IRSystem::registerPipeline(IRTime::Events::UPDATE, IRPrefab::Pipeline::voxelUpdate());

    auto render = IRPrefab::Camera::standardControlSystems();
    render.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    render.splice(render.end(), IRPrefab::Pipeline::worldRender({
        stage<IRSystem::SHAPES_TO_TRIXEL>(),
        stage<IRSystem::RESOLVE_PER_AXIS_SCREEN_DEPTH>(),
    }));                                    // attaches the lit-canvas components
    render.splice(render.end(), IRPrefab::Pipeline::present());
    IRVideo::appendAutoScreenshotIfRequested(render, g_autoWarmupFrames, kShots);
    IRSystem::registerPipeline(IRTime::Events::RENDER, render);
}
```

The resolved lists and their create order equal today's. The first slice
lands the `voxelUpdate()` and `present()` lines; slice 4 the rest. In
`creations/demos/lighting/common/lighting_demo_scene.hpp:640-656`, five
`push_back` calls with the minimap created between two of them become:

```cpp
auto tail = IRPrefab::Pipeline::present({.with_ = {stage<IRSystem::DEBUG_OVERLAY>()}});
IRSystem::insertBefore(tail, IRSystem::DEBUG_OVERLAY,
    IRSystem::System<IRSystem::DEBUG_CULLING_MINIMAP>::create({/* unchanged */}));
renderPipeline.splice(renderPipeline.end(), tail);
```

The pipeline order is unchanged. The create order is not: the minimap is now
created after `GUI_CANVAS_TO_SCREEN`, not before `DEBUG_OVERLAY`. The listing
reports that as `CREATE-ORDER` and the PR states why it is safe.

### What the lines buy

| Piece | `creations/` | Engine | Tests, lints, validators |
|---|---:|---:|---:|
| A, B: three suites and the attach | -600 | +260 | +150 |
| C, G: lit-canvas check, listing validator, edge lint | 0 | +40 | +300 |
| D: frame system and list anchors | -200 | +60 | +80 |
| E: capture and `--auto-profile` | -450 | +160 | +120 |
| F: widget suites | -180 | +60 | +60 |
| CMake helper (23 files) | -230 | +40 | +30 |
| Two ratchets | 0 | 0 | +350 |
| **Tier 1** | **-1,660** | **+620** | **+1,090** |
| Tier 2: named scenes and GUI sessions | -1,900 | +750 | +300 |
| **Total** | **-3,560** | **+1,370** | **+1,390** |

These are estimates (copy counts times a per-copy size read from the code;
nothing was migrated to measure them), least certain for Tier 2. Tier 1 alone
is line-neutral. It buys one edit instead of 34 or 12 when the present tail or
the voxel chain gains a stage, checked create edges, and a lit canvas that
cannot be forgotten.

## Migration order

The rule for every slice: each adopter's resolved membership and pipeline
order are identical before and after, shown by Pipeline listing. Where create
order also survives, the listing reads `IDENTICAL` and proves the
registration by itself. Where it moves, the PR lists each moved rank, shows
every `kCreateEdges` edge still holds, and cites a pixel gate that reaches
the adopter.

| # | Slice (one PR each) | Waits for | Proof (validator: reading) |
|---|---|---|---|
| 1 | [First slice](#first-slice) | nothing | as listed there |
| 2 | Bless-only: Lighting regression baselines for `IRLightingCombined`, the one fog-enabled lighting target (`creations/demos/lighting/main_combined.cpp:10`), captured on unmodified master | 1 | Lighting regression: `python3 scripts/light-verify.py --target IRLightingCombined` passes twice in a row; the diff is images only |
| 3 | `StageOptions`, `stage<N>()`, `resolve()` and the list anchors; the lighting header's tail adopts `present()` (17 executables) | 2; #5278 and #5280 merged, since this adds a test source to `test/CMakeLists.txt` | Unit tests: `ctest -R PipelineSuite` adds `PipelineSuite.DefaultsAreTheSharedStages`, `.WithLandsAtItsTableRow`, `.OmittedProviderAsserts`, and `ctest -R PipelineGroups` adds the list-anchor cases, all passing. Pipeline listing: order identical on `IRLightingSdfBlocker`, `IRLightingEmissive`, `IRLightingCombined` and `IRLightingSunOrbit` (fog and tick, on and off) in both configurations. Render regression: `--target IRLightingSdfBlocker` 5/5 at match 100.0, max delta 0. Lighting regression: `--target` runs for `IRLightingEmissive`, `IRLightingOccludedBoundary`, `IRLightingPerLightFalloff` and `IRLightingCombined` |
| 4 | `worldRender()`, `Lighting::attachToCanvas` and the edge lint; adopt the lighting header and the lit lists that are one contiguous run (`analytic_oracle`, `day_cycle`, `ir_voxel_yaw`, `stateless_particles`, `z_yaw_rotation/main_mouse.cpp`, `lua_perf_grid`) | 3 | Pipeline listing `IDENTICAL` on each adopter (the four lighting targets of slice 3 stand for the family). Render regression: `IRLightingSdfBlocker` 5/5, `IRLuaPerfGrid` 2/2, `IRAnalyticOracle` structural. Lighting regression as slice 3. Perf gate green |
| 5 | `createFrameSystem`; the three capture systems in `engine/video` adopt first, then the lighting header's two hooks | 1 | Unit tests for the new form, including a world with no entities. Pipeline listing `IDENTICAL` on `IRLightingSunOrbit`. Render regression on `IRLightingSdfBlocker` and GUI behaviour on `IRUIWidgetsDemo` unchanged |
| 6 | Instruction edits in a human-cued session: the `create-creation` scaffold, the "Copy the closest demo" sentence, ordering rows for the lighting stages in the render `CLAUDE.md` | 4, 5; #5280 merged | Instruction refs, Instruction size and Role/skill contract pass |
| 7 | Creation pipeline ratchet (lint, baseline, rule file, `VALIDATION.md` row, workflow) | 6 | Fleet tool tests: its suite passes, and a planted hand-listed stage fails it |
| 8 | Fixture adoption, one PR each: `perf_grid`; `fog_demo`; `canvas_stress`; `shape_debug`; `voxel_editor` | 4, 5; `shape_debug` after #5135 and #5280, the editor after #5259 | Render regression on that fixture with no moved row, plus Per-voxel occlusion cull (`perf_grid`), GUI behaviour and Render metrics (`canvas_stress`, `shape_debug`), Cull regression (`shape_debug`), GUI behaviour with `--gui-layout-check` (editor) |
| 9 | Shadowable `--auto-profile`; then creations drop their blocks, one PR each | none | Unit tests: `ctest -R IRArgs` adds a re-declaration case. Fleet tool tests: `bash scripts/fleet/tests/run_all.sh --only ir_run` passes. Perf gate green |
| 10 | Widget suites: `ui_widgets`, `lua_widgets`, `ui_dockspace`, launcher, font maker, editor, `SettingsMenu` | #5278 and #5280 merged (font maker; `widgets.hpp`) | Render regression: `IRUIWidgetsDemo` 6/6, `IRFontMaker` 4/4, `IRLauncher` 1/1. GUI behaviour on every participant touched |
| 11 | A state header for each hot creation: the anonymous-namespace globals of `fog_demo`, `shape_debug`, `canvas_stress`, `perf_grid` and the editor move to a header, with no other change | #5135 and #5280 merged | That creation's Render regression rows and GUI behaviour unchanged |
| 12 | One extracted seam per PR per hot creation (the editor's order is in [§ The voxel editor's `main.cpp`](#the-voxel-editors-maincpp)) | 11 | The GUI behaviour session or Render regression rows that cover the moved code |
| 13 | Creation size ratchet | 11 for all five | Fleet tool tests: its suite passes, a planted over-budget file fails, and `--against` prints any raise |

Slices 5, 9 and 11 do not depend on the suites. Slice 11 is where the bulk
begins to move, and nothing in the harness track should delay it.

The suites change create order in three places, all visible in the listing:
the lighting minimap (above); the joint pair, which `skeletal_demo`
(`main.cpp:113-116`), `shape_debug` (`:4702-4709`) and the editor
(`:10815-10818`) create up front in the reverse of their pipeline order
(neither `create()` looks up a resource the other owns); and `shape_debug`'s
Hi-Z stage, listed before the resolve where `perf_grid` lists it after. One
table cannot hold both orders, so `shape_debug` keeps those two hand-placed
unless its 182 rows show the swap moves nothing (**not run**).

Open work the order respects, as of the snapshot: #5280 holds
`test/CMakeLists.txt`, `widgets.hpp`, the render `CLAUDE.md`,
`ir_system_types.hpp` and three creation entry files; #5278 holds
`test/CMakeLists.txt` and the font maker; #5135 holds `shape_debug/main.cpp`
and `engine/world/src/world.cpp`. The native-text epic (#5248) adds
`SCREEN_TEXT` creation by creation, and the lighting epic (#4961) works
inside the stages the table orders. Only `macos-debug` is fully blessed
(#5238, #1969, #3544), so pixel readings are cited from macOS. The two
workflows the new suites join were red on master (#5285, #5284).

### Fixtures that must stay byte-identical

Render regression: 389 shot rows in 13 manifests, 117 extra runs.

| Target | Rows (default + extra) | Reference images by preset |
|---|---|---|
| `IRShapeDebug` | 21 + 161 | macos 112, windows 33 |
| `IRFogDemo` | 3 + 63 | macos 66, windows 50 |
| `IRPerfGrid` | 7 + 56 | macos 21, windows 7 |
| `IRCanvasStress` | 6 + 47 | macos 36, windows 8, linux 6 |
| `IRUIWidgetsDemo` | 6 | macos 6 |
| `IRLightingSdfBlocker` | 5 | macos 5, windows 5 |
| `IRFontMaker` | 4 | macos 4 |
| `IRMetalClearTest` | 3 | macos 3 |
| `IRLuaPerfGrid`, `IRVoxelEditor` | 2 each | macos 2 each |
| `IRLuaPipelineDemo`, `IRLauncher` | 1 each | macos 1 each |
| `IRAnalyticOracle` | 1, structural only | none |

| Other gate | What it pins |
|---|---|
| Lighting regression | `IRLightingEmissive` by default, and with `--if-changed` every target that has committed baselines (`_baselined_targets` in `scripts/light-verify.py`): `IRLightingEmissive` and `IRLightingCombined`, 46 `macos-debug` images each in three passes at match 99.5%, max delta 200 (`LIGHT_VERIFY_THRESHOLDS`). `IRLightingOccludedBoundary` and `IRLightingPerLightFalloff` run only by `--target` and have no image baselines |
| GUI behaviour | `IRVoxelEditor`, `IRLuaWidgetsDemo`, `IRUIWidgetsDemo`, `IRUIDockspace`, `IRZYawInteractive`, `IRShapeDebug`, `IRCanvasStress`, `IRFontMaker`, `IRLauncher` |
| Perf gate | `IRPerfGrid` and `IRLuaPerfGrid` in CI, and the `scripts/perf/*_controls.py` drivers; an added or reordered stage is a measured change even when pixels are identical |
| Per-voxel occlusion cull, Cull regression, Render metrics | `IRPerfGrid`; `IRShapeDebug`; `IRShapeDebug`, `IRCanvasStress`, `IRZYawCoverage` and `IRSpriteDemo` (the last also in `.github/workflows/engine-tests.yml:85-90`) |
| Unit tests | 16 files under `test/editors/voxel_editor/` include `creations/editors/voxel_editor/*.hpp`; `test/editors/font_maker/font_maker_source_test.cpp:3` includes the font maker's |

21 of the 34 creation directories have no committed reference set. For them
an `IDENTICAL` listing is the proof, which is why the listing comes first.

## The voxel editor's `main.cpp`

The directory is 34,420 lines in 72 files; `main.cpp` is 13,196 (38%). The
four rows with line ranges are exact; the others classify functions by name.

| Part of `main.cpp` | Lines | What it is |
|---|---:|---|
| Scripted-session evaluators (`evaluate*Check`, `prepare*`, `on*AssertFrame`, `resolve*Spec`) | about 2,500 | test harness |
| Edit operations (strokes, fills, loft, recipes, shapes, bake, sculpt) | about 1,730 | editor tools |
| `initSystems` (`:9341-10963`) | 1,623 | 27 panel controllers written inline as empty-tick systems, then three pipelines |
| Panel update and UI helpers | about 1,510 | panels |
| `initCommands` (`:10965-12123`) | 1,159 | 49 `createCommand` calls |
| `initEntities` (`:12125-13196`) | 1,072 | widget construction for every panel |
| `main` (`:8796-9326`) | 531 | usage text, argument declaration, mode validation |
| Document save and load; layers, palette, LOD and parts; rig and camera; state structs and tables; other helpers | about 1,800 | `EditorState` (`:273-383`) and peers |
| Includes, declarations, comments, blank lines | about 1,280 | |

With the 11,390 lines of session harness outside it (`sessions.hpp` 4,047,
`session_builder.hpp` 3,158, `lua_session_bindings.hpp` 1,121, eight
`*_workflow.hpp`, five smaller files), about 40% of the editor is test harness.

| Engine prefab candidate | Why it is generic |
|---|---|
| The gesture layer of `session_builder.hpp`: click, drag, key and type gestures compiled into `GuiInputEvent` streams aimed at targets resolved at run time | three other creations hand-roll it: `shape_debug` (`ClickTriple`, `main.cpp:2513`), the font maker (`aimClick`, `main.cpp:74`), `lua_widgets` (25 static event arrays). The occupancy model and panel knowledge stay in the editor |
| `construction_grid.hpp`, `screen_alignment.hpp` | engine tests already include them (`test/render/depth_tested_primitives_test.cpp:3`, `test/render/picking_grid_ray_test.cpp:6`); an engine test including a creation header is the promotion signal |
| `document_lifecycle.hpp` (109 lines), `composite_save_transaction.hpp` (244) | dirty state, Save / Discard / Cancel, staged publish with rollback; the font maker now saves documents too |
| `editor_docks.hpp` (523) | the manager above the engine's panel-drag and dock-preview systems, which `ui_dockspace` and the launcher already use |
| `integer_stepper.hpp`, `editor_shortcut_hints.hpp`, `editor_widget_geometry.hpp`; the `.gpl` reader and writer in `palette_model.hpp` | widget composites; an asset format |

`IRPrefab::Undo`, `Gizmo`, `Picking`, `CursorPivot`, `ActionsWindow` and the
widget kinds are already promoted and used as intended. What stays in the
creation and leaves `main.cpp`: `session_checks/` (the
evaluators); `commands` (the 49 bindings as a data table registered by a
loop, as `kCameraSuite` is); `panels/<name>` (each panel's layout constants,
widget build and controller in one file, on the model of
`FontMaker::createInputSystem(g_app)` at
`creations/editors/font_maker/systems/system_font_maker.hpp:518`); `tools/`;
and `document`. That leaves `main.cpp` with arguments and composition.

The seams, in the order to cut. The precondition is slice 11: `EditorState`
and the anonymous-namespace globals (`main.cpp:511`, `:6410`) move to a header.

| Seam | Proof |
|---|---|
| 1. Session evaluators (done, in `creations/editors/voxel_editor/session_checks/`): called only from the assert-frame hook, and some prepare editor state before they read it, so the move keeps callback order and per-frame mutation | GUI behaviour on the default table and every named session; Render regression 2/2 |
| 2. Commands (done, in `creations/editors/voxel_editor/commands/`) | GUI behaviour on `actions_workflow` and `actions_restart` |
| 3. Panels, one per PR, largest first (recipes and components done, in `creations/editors/voxel_editor/panels/`) | GUI behaviour on that panel's session with `--gui-layout-check` |
| 4. Tools, then document | the sessions that drive each tool; GUI behaviour on `document_workflow` |
| 5. Prefab promotions, each an engine PR with the editor as first adopter and the second adopter named | Unit tests for the promoted header; both adopters' gates |

The 18 tests that include editor headers are the regression net and must keep
compiling. The size ratchet is what keeps the result.

## What is not worth sharing

| Not shared | Reason |
|---|---|
| Scene content | a shared "floor and cubes" helper would couple the reference sets of unrelated fixtures |
| Probes | each reads one feature's state and prints one verdict format that one script parses |
| A demo application framework | the lighting family's `DemoConfig` and `run()` (`creations/demos/lighting/common/lighting_demo_scene.hpp:794-808`) work because they are local: 17 executables, one scene. Generalised, the config gains a field per fixture, hides `registerPipeline`, and gives every new flag a place to land |
| Default shot tables | `zoom1_origin` to `zoom16_origin` recur, but a shared table ties every manifest to one edit |
| The multi-target CMake of `lighting/` and `z_yaw_rotation/` | 77 and 65 lines, one of each |
| A universal help overlay or perf HUD | whether every demo gets F1 and F3 is a product call, and an overlay visible by default cannot sit in a pixel-gated creation |
| `voxelUpdate()` for the 15 files with a shorter chain | their two or three lines are not worth an `omit_` longer than the list |
| Probe flags shared by two fixtures | revisit at three users |

## Risks and open questions

| Risk | Mitigation or cost |
|---|---|
| Churn in the most-edited files: slices 8 and 12 each touch a file that takes two to five commits a week | sequenced behind the open pull requests that hold those files; one creation per PR |
| Blast radius of a default: a hand-kept list confines a stage change to one creation's references, a `defaultOn_` flip moves every adopter on three presets | a flip is its own PR with a full sweep |
| A pipeline now reads across two files | the listing line prints the resolved order on every run |
| Two idioms during migration: `createSystem<N>` asserts on a second registration of one name (`engine/system/include/irreden/system/system_manager.hpp:376-386`), so a creation cannot mix a suite with its own copy of a suite stage | the pipeline ratchet, once slice 7 lands |
| Host cost: every adoption is a GPU launch per configuration, before and after, on a queue that already starves (#5267) | the listing is backend-independent, so one host suffices for it |
| The attach moves earlier: `worldRender()` attaches during `initSystems` where creations attach during `initEntities` | pixel-neutrality is **not run**; slice 4's gates cover the lighting family and `lua_perf_grid` |

| Open question for the owner | What bears on it |
|---|---|
| Should the five demos with a dead lit stack become lit or drop it? | Adopting `worldRender()` would light them. Either answer moves pixels no reference pins, and dropping the stages flips `findSystem` branches. Until decided they keep their lists and their warning |
| Do twelve lit creations lose voxel-cast sun shadows off a cardinal? | One capture of `IRDayCycle` at yaw 30 degrees answers it (**not run**). If so the resolve becomes default-on with a deliberate re-bless; #4961 may decide it first |
| Is shadowing the right rule for `--auto-profile`? | It changes `Parser::add` for one name. The alternative is to keep the flag out of the engine until the owner signs it as an API change, which leaves seven copies |
| Where does `createFrameSystem` sit in access validation? | It declares no component access. Confirm `validateAllPipelineGroups` and `applyStaticExclusion` accept an empty pack, and whether it may join a multi-system group |
| Which unreferenced demos are deterministic enough to bless? | `creations/demos/day_cycle/main.cpp:18-21` says it is not; `isAutoCaptureFixedStep()` suggests the comment may be stale (**not run**) |
| Is 1,000 lines the right size cap? | It baselines 12 files; a lower cap is stricter and baselines more |
| Tier 2: a named-scene registry behind one `--scene` argument? | `fog_demo` carries a 25-name flag incompatibility list (`creations/demos/fog_demo/main.cpp:4121-4146`), `shape_debug` spends about half of a 231-line `main()` on exclusivity checks, and the lighting family uses one executable per scene. A registry (name, pipeline additions, build function, shot table, verdict) would make exclusivity structural and let a scene live in its own file. It depends on slices 11 and 12, and on whether `manifest.json` `extra_runs` should name a scene instead of restating flags |
| The CMake helper `irreden_add_creation`? | It would replace 23 near-identical files, but the `platform-catchup` skill finds its build cohort by reading `add_executable` lines and is human-edited. Not scheduled until that edit is |
