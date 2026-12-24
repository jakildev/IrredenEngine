# Objective: every engine concept has one home, and the tree keeps it there

**Status:** active

## Outcome
A capability is written once, in the module that owns it, and creations
compose it instead of re-deriving it. When the tree drifts from that — a
second copy of a helper, state with no owner, a header nothing compiles, a
creation growing engine-shaped code — a committed check fails before a
reviewer has to notice. Most code here is written by agents, whose
characteristic failure is accretion: a new helper beside the existing one.
A cleanup without a ratchet regrows; this objective is the ratchets.

## Done means
- [ ] Every sweep in a `.claude/rules/` Detection block runs in CI against
  its Live deviations register, and every register reads none. Today the
  "Rules sweep" validator has no CI row (`docs/agents/VALIDATION.md`) and
  three registers hold entries: `cpp-systems.md` five, `cpp-ecs.md` one,
  `cpp-lua-enums.md` two.
- [x] Every header under `engine/prefabs/` compiles on its own in CI, so a
  header no creation includes cannot rot. Today eight prefab headers include
  `irreden/ir_ecs.hpp`, which no longer exists, and nothing reports it.
- [x] A committed check holds the module include graph to the documented
  layering. Today the graph is one 20-module cycle: seven engine-core
  modules include prefab headers 66 times.
- [ ] No tracked creation source grows past a recorded line budget, budgets
  only lower, and no creation entry file exceeds 2,000 lines. Today five
  exceed it: `voxel_editor/main.cpp` 13,196, `shape_debug/main.cpp` 7,477,
  `fog_demo/main.cpp` 5,951, `canvas_stress/main.cpp` 4,514,
  `perf_grid/main.cpp` 2,550.
- [ ] The lit render pipeline's stage order has one engine-owned definition
  and no creation hand-lists a stage that definition owns. Today 18 copies
  exist, two of them ordering the same pair of stages oppositely.
- [ ] No shader library is kept as two hand-written copies without a
  content check: a twin is single-sourced, or the parity audit compares its
  contents. Today `scripts/shader_parity_audit.py` pairs files and never
  compares them.
- [ ] Third-party pins have one manifest, and a lint fails a pin that breaks
  the written policy or a dependency page that disagrees with CMake. Today
  pins sit in eleven CMake files behind four fetch mechanisms.
- [x] A duplicate-definition check runs in CI with a baseline that only
  shrinks.
- [ ] One build description is tracked. Today thirteen Bazel files describe
  a second build that nothing uses.

## Non-goals
Modernization for its own sake: a newer language feature is in scope only
where it deletes code or a class of bug, and only if all three hosts build
it. Changes to rendered output. Removing a public engine surface without the
owner's decision ([Engine API removal rule](../../agents/CLAUDE-BASELINE.md#engine-api-removal-rule)).
Rewrites for style. Private creations.

## Current state
Measured against master `e94ff3913` on 2026-12-08 by a module-by-module
audit whose findings were each re-checked against the code by a second
pass: 314 of 320 held, 263 of them sized for one pull request.

Rules: `cpp-systems.md` lists five sites. PR #5291 moves four of them onto
`System<N>` members; the fifth, `GRAVITY_3D`, has its static behind a
public accessor and waits on #5289. `cpp-ecs.md` lists
`system_spring_platform.hpp`; `cpp-lua-enums.md` lists two grandfathered
schema tags. `cpp-math.md`, `cpp-globals.md` and `cpp-text-metrics.md` read
none. No workflow runs a rule's sweep.

Creations hold about 73,000 lines of C++ in 144 files. The five largest
entry files grew from 4,403 to 33,668 lines between June and December, and
about 40% of the voxel editor is its own scripted-session test harness. The
measurements, and the reason a shared harness alone removes only about 800
net lines, are in the creation-harness design (PR #5345).

Shaders: 178 GLSL and 164 Metal files; 265 of the 283 shader commits since
June edited both. The single-source shaders design (PR #5303) holds the
options and asks the owner for the decision.

Dependencies: fifteen fetches and four vendored copies, most pins current;
the pin policy is prose in the root `CMakeLists.txt` with no check (#5295).
RtAudio and RtMidi track `master`, and the RtMidi patch no longer applies
to a fresh clone (#5292). The unused Bazel build is removed by PR #5299.

Toolchain: Linux is the only host with CI. Twenty-five C++23 features
compile on gcc 13 and fail on Apple clang, so a pull request using one is
green on every check it sees.

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-12-08 | — | objective seeded from the coherence audit |
| 2026-12-18 | #5380 | line budget: five entry files over 2,000 lines became four (`voxel_editor` 13,196 → 13,091, `shape_debug` 7,477 → 8,005, `fog_demo` 5,951 → 5,688, `canvas_stress` 4,514 → 4,225; `perf_grid` 2,550 → 1,942); `scripts/lint_creation_size.py` ratchets every file and directory total. Lit stage order: 18 hand-listed copies became one (`kWorldRender`), no creation lists `LIGHTING_TO_TRIXEL` by hand, 20 creation files still create some stage of the table themselves (mostly `VOXEL_TO_TRIXEL_STAGE_1` in unlit demos); `scripts/lint_creation_pipelines.py` hand-listed suite stages 143 → 120, empty-tick systems 52 → 23. Measured on master `ea8b1a1d2`; neither creation checkbox ticks |
| 2026-12-23 | #5698 | include graph: upward includes 74 lines in 23 module pairs → 0 lines in 0; foundation, kernel, and service includes naming prefab headers 70 → 0; no forwarding headers before the migration, eight transitional headers added and removed, 0 now. Two cross-module cycles (a 22-module cycle spanning kernel through composition, plus 2 foundation modules) → two layer-local cycles (5 unordered prefab domains and 4 composition modules). A prefab include planted in `engine/render/src/render_manager.cpp` compiled before and now fails with file not found because only composition targets link `IrredenEnginePrefabs`. `scripts/lint_include_layering.py` ratchets the layer order. Measured on master `9bb7653a2`; the include-graph checkbox remains ticked. |
