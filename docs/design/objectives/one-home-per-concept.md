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
- [x] Third-party pins have one manifest, and a lint fails a pin that breaks
  the written policy or a dependency page that disagrees with CMake. Today
  pins sit in eleven CMake files behind four fetch mechanisms.
- [x] A duplicate-definition check runs in CI with a baseline that only
  shrinks.
- [x] One build description is tracked. Today thirteen Bazel files describe
  a second build that nothing uses.

## Non-goals
Modernization for its own sake: a newer language feature is in scope only
where it deletes code or a class of bug, and only if all three hosts build
it. Changes to rendered output. Removing a public engine surface without the
owner's decision ([Engine API removal rule](../../agents/CLAUDE-BASELINE.md#engine-api-removal-rule)).
Rewrites for style. Private creations.

## Current state
Measured against master `f980aa72e` on 2026-12-23; each count is a command run
on that tree. Rows 2, 3, 7, 8 and 9 verify; rows 1, 4, 5 and 6 are open. Each
"Today" clause under "Done means" is the baseline the objective was seeded with
on 2026-12-08, not a current reading. Rows 7 and 9 have moved past theirs: the
eleven CMake files that still declare a dependency read its pin from the one
manifest, and no Bazel file is tracked.

Rules: `rules-sweep.yml` runs every Detection sweep against its register
(`scripts/fleet/lint_rules_sweeps.py`, PR #5606) and passes. Three registers
hold entries: `cpp-ecs.md` one (`system_spring_platform.hpp`),
`cpp-lua-enums.md` two grandfathered schema tags, and `cpp-ecs-smells.md` 13
wrapper calls in five system headers. `cpp-systems.md` went from five to none
(PRs #5291, #5593).

Ratchets that verify: `prefab-header-compile` in `engine-tests.yml`;
`scripts/lint_include_layering.py`, 0 violating module edges across 8,600
resolved includes (epic #5698 closed 2026-12-23, PR #6216);
`scripts/lint_duplicate_functions.py`, 20 clusters inside its baseline.

Creations hold 77,596 lines of C++ in 174 files. Four entry files exceed 2,000
lines: `voxel_editor/main.cpp` 9,611 (13,086 before PR #6156),
`shape_debug/main.cpp` 8,000, `fog_demo/main.cpp` 5,682 and
`canvas_stress/main.cpp` 4,223. `scripts/lint_creation_size.py` ratchets every
file and directory total. Epic #6266 (24 children, #6268–#6290 and #6292,
filed 2026-12-23) splits the four files in move-only seams and then makes the
cap a rule no baseline entry can admit. Stage order: `kWorldRender` is the one
definition, and creations still hand-list 101 suite stages in 29 files and
keep 7 empty-tick systems; 30 of those calls, in 20 files, name a
`kWorldRender` stage (17 are `VOXEL_TO_TRIXEL_STAGE_1`). Epic #6267 (12
children, #6293–#6296 and #6298–#6305, filed 2026-12-23) adopts the suites
everywhere and then removes the baseline of
`scripts/lint_creation_pipelines.py`.

Shaders: 187 GLSL and 145 Metal files. `scripts/shader_parity_audit.py` is
clean and still pairs by presence only. Both backends compile 8 shared files,
15 Metal programs are generated from their GLSL (`generated_metal.json`), and
52 `ir_*` includes are still written twice with no content check; the audit
fails a new twin. Epic #5466 (design PR #5303) has 11 of 18 children closed;
#5970 and #5972–#5977 are open.

Dependencies: `cmake/ir_dependency_pins.cmake` is the one pin manifest (PR
#5820), and `scripts/lint_dependency_pins.py` (PR #5597,
`dependency-pins.yml`) passes over 17 declarations of 16 pinned dependencies
and 20 dependency pages. RtAudio and RtMidi are pinned to commit archives (PR
#5302). The tree tracks no Bazel file (PR #5299).

Toolchain: every workflow job runs on Linux. `scripts/lint_cpp_portability.py`
(PR #5633, `cpp-portability.yml`) fails a pull request that uses one of the 25
C++ features gcc 13 accepts and Apple clang rejects.

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-12-08 | — | objective seeded from the coherence audit |
| 2026-12-18 | #5380 | line budget: five entry files over 2,000 lines became four (`voxel_editor` 13,196 → 13,091, `shape_debug` 7,477 → 8,005, `fog_demo` 5,951 → 5,688, `canvas_stress` 4,514 → 4,225; `perf_grid` 2,550 → 1,942); `scripts/lint_creation_size.py` ratchets every file and directory total. Lit stage order: 18 hand-listed copies became one (`kWorldRender`), no creation lists `LIGHTING_TO_TRIXEL` by hand, 20 creation files still create some stage of the table themselves (mostly `VOXEL_TO_TRIXEL_STAGE_1` in unlit demos); `scripts/lint_creation_pipelines.py` hand-listed suite stages 143 → 120, empty-tick systems 52 → 23. Measured on master `ea8b1a1d2`; neither creation checkbox ticks |
| 2026-12-23 | #5698 | include graph: upward includes 74 lines in 23 module pairs → 0 lines in 0; foundation, kernel, and service includes naming prefab headers 70 → 0; no forwarding headers before the migration, eight transitional headers added and removed, 0 now. Two cross-module cycles (a 22-module cycle spanning kernel through composition, plus 2 foundation modules) → two layer-local cycles (5 unordered prefab domains and 4 composition modules). A prefab include planted in `engine/render/src/render_manager.cpp` compiled before and now fails with file not found because only composition targets link `IrredenEnginePrefabs`. `scripts/lint_include_layering.py` ratchets the layer order. Measured on master `9bb7653a2`; the include-graph checkbox remains ticked. |
| 2026-12-23 | sweep | re-verified against master `f980aa72e`. Pin row ticked: one manifest (`cmake/ir_dependency_pins.cmake`, PR #5820, 2026-12-12) and `scripts/lint_dependency_pins.py` in CI (PR #5597, 2026-12-11), 17 declarations of 16 dependencies and 20 pages passing; RtAudio and RtMidi pinned to commit archives (PR #5302). Build-description row ticked: thirteen Bazel files → 0 (PR #5299, 2026-12-09). Rules row stays open: the sweeps run in CI (`rules-sweep.yml`, PR #5606, 2026-12-13) and `cpp-systems.md` went five → none (PRs #5291, #5593), but `cpp-ecs.md` holds one entry, `cpp-lua-enums.md` two and `cpp-ecs-smells.md` five headers. Shader row stays open: 15 Metal programs generated, 52 `ir_*` twins without a content check (epic #5466, 11 of 18 children closed) |
| 2026-12-23 | #6266, #6267 | epics filed for the two creation rows. Line budget: `voxel_editor/main.cpp` 13,086 → 9,611 (PR #6156, 2026-12-19); four entry files remain over 2,000 lines; #6266 holds the remaining seams in 24 children. Stage order: hand-listed suite stages 120 → 101, empty-tick systems 23 → 7; #6267 holds the adoption in 12 children. Neither creation checkbox ticks |
