# Objective: OpenGL and Metal are functionally interchangeable

**Status:** active

## Outcome
A feature landing on one render backend is expected — and verified — on
both. Choosing a host never changes what the engine can render, only how
fast the developer's inner loop runs.

## Done means
- [x] Shader counterpart coverage stays complete: every `c_*` compute and
  `ir_*` include is either one file both backends compile or has an exact
  1:1 counterpart; raster `v_`/`f_` pairs map to their bundled `.metal`
  equivalents; the `backend-parity` audit reports zero unexplained gaps.
- [x] Detached (world-placed) rotating entities receive and cast per-axis
  lighting on both backends (#1375 receive, #1376 cast) — today they
  composite raw unlit voxel color on both.
- [x] A CI parity guard exists: a PR adding a `.glsl` that Metal neither
  compiles as a shared file nor matches with a `.metal` (or an acknowledged
  deferral + follow-up reference) fails a workflow check instead of relying
  on reviewer memory.
- [ ] Cross-backend perf comparison captured: `perf_grid` numbers from an
  OpenGL host beside the committed Metal baseline
  (`docs/perf/metal_perf_grid_baseline.md` admits the GL side is
  uncaptured).

## Non-goals
Identical performance across backends (parity is functional, not
frame-time); additional backends (Vulkan / WebGPU); porting the
macOS-only bridge files (`metal_cocoa_bridge.mm` et al.) — those are
by-design asymmetric.

## Current state
Checked against master `f980aa72e` on 2026-12-23. Shader sources: 187 GLSL
files in `engine/render/src/shaders/` (75 `c_*`, 69 `ir_*`, 13 `v_*`, 30
`f_*`) and 145 Metal files in `shaders/metal/` (60 `c_*`, 55 `ir_*`, 30 raster
bundles). `scripts/shader_parity_audit.py` reports clean: both backends
compile 8 shared files, 15 Metal programs are generated from their GLSL
(`generated_metal.json`; epic #5466 under one-home-per-concept), 52 `ir_*`
includes and 3 `c_*` stages are declared hand-written twins, and 12 files have
no counterpart by design, with their reasons in `parity_allowlist.json`. The
`shader-parity` workflow runs the audit on every shader PR and master push and
fails an unmatched `.glsl` or an undeclared new twin, so rows 1 and 3 verify.
The audit pairs by presence; it does not compare a twin's contents.

Row 2 verifies as before: detached world-placed entities rotate through
`RotationMode::DETACHED_REVOXELIZE`, receive world AO, sun shadow and light
volume (`system_lighting_to_trixel.hpp`,
`c_lighting_to_trixel_body.{glsl,metal}`) and cast into the shared sun map
(`system_bake_sun_shadow_map.hpp`, `c_resolve_world_placed_depth.glsl`, whose
Metal is now generated) on both backends, with the `so3_wide_parity` and
`revoxelize_solids` canvas_stress references blessed on all three presets. The
plain forward-scatter `DETACHED` mode casts nothing by design
(`engine/prefabs/irreden/render/CLAUDE.md` §Rotation modes). The
`backend-parity` skill carries the port procedure and the
no-port-without-target-backend-smoke rule.

Row 4 is open. `docs/perf/metal_perf_grid_baseline.md` still records the GL
side as uncaptured, and no hardware OpenGL-host `perf_grid` capture sits
beside it; #3814 and #4155 are open, parked for the owner. What exists: seven
hosted-CI `linux-x86_64-*` baselines without a GPU on the `perf-baseline`
branch, and a Metal capture of master with a 4% noise bound
(`docs/perf/single-source-shaders/2ed93c669/`, PR #5567).

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-06-09 | #1576 (supersedes #1375) / PR #1617 | detached re-voxelize world receive: sun shadow and light volume, both backends |
| 2026-06-11 | #1596 (supersedes #1376) / PR #1626 | detached world sun-shadow cast via resolve-then-bake |
| 2026-07-09 | #2322 / PR #2328 | world-placed detached canvases receive world lighting by default; row 2 verifies |
| 2026-07-20 | — | objective seeded |
| 2026-08-22 | #2816 / PR #3025 | sub-cell fraction applied on the per-axis cast bridge |
| 2026-10-26 | #4729 | shader counterpart audit and `shader-parity` workflow; row 3 done |
| 2026-10-27 | #4729 / PR #4751 | the audit and workflow above merged; rows 1 and 3 verify; sweep re-verified every row against master `ee85797c0` |
| 2026-12-10 | #5471 / PR #5567 | Metal `perf_grid` capture of master `2ed93c669` with a 4% noise bound; the OpenGL side of row 4 is still uncaptured |
| 2026-12-23 | sweep | re-verified against master `f980aa72e`: 187 GLSL and 145 Metal files, audit clean (8 shared, 15 generated Metal programs, 52 `ir_*` and 3 `c_*` declared twins, 12 by-design gaps); rows 1–3 stay ticked; row 4 open on #3814 and #4155 |
