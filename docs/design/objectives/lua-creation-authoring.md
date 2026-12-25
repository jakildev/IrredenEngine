# Objective: a complete creation is authorable in Lua without touching C++

**Status:** active

## Outcome
A creation author builds a game-like creation — components, systems,
pipelines, input, behavior — entirely in Lua, at CODEGEN-native speed,
with the C++ engine consumed as primitives rather than edited.

## Done means
- [x] EVAL-mode canonical-grid (16³/64³) perf numbers captured on the hosted
  Linux CI runner beside the C++ and CODEGEN cells (`lua-driven-ecs.md`).
- [x] The G1–G4 authoring gaps close far enough that a many-agent
  navigation/steering demo is authorable in Lua: structured/container
  field types, shared-index capability, control flow for iterative
  kernels, structural change in a tick (`lua-driven-ecs.md` follow-ups).
- [x] The binding-automation follow-ups land: the shared
  `registerStandardBindings()` header (`docs/design/lua-binding-automation.md`
  task 1), and the `IR_BIND_LUA_COMPONENT` macro only if that doc's task-3
  trigger fires (a PR adding three or more trivial `_lua.hpp` files at
  once).
- [x] A demo authored 100% via Lua schema ships and participates in the
  verify culture (render-verify or gui-verify, not just "it runs").

## Non-goals
Replacing C++ for cross-entity stateful solvers — the authoring boundary
ruled in #1400 stands (per-entity data-parallel arithmetic → Lua/CODEGEN;
solvers → C++ primitives consumed by batched query). Component-schema
hot-reload (explicitly deferred). Codegen'ing the binding files
themselves (rejected in `lua-binding-automation.md`).

## Current state
Epic #6309's shipped children close rows 1, 2, and 4. The two-path architecture
holds: CODEGEN (`cmake/lua_codegen/`) emits typed C++ from `.lua` schemas at
build time, while EVAL (LuaJIT + sol2) keeps hot reload through
`IRSystem.replaceSystemBody`. For row 1, the accepted hosted EPYC 9V45 baseline
at `perf-baseline` (cells captured at `5b78726f2`) records `LuaWaveTick` at 16³ as 0.030 ms CODEGEN
and 8.211 ms EVAL, and at 64³ as 0.882 ms CODEGEN and 518.922 ms EVAL; the
ratio includes CODEGEN's worker-thread execution.

For row 2, packed vec3/ivec3/vec4/quat fields and inline numeric arrays work in
both modes; CODEGEN accepts bounded nested `for` with `break`; `IRNav` supplies
flow fields; `IRSpatial.gather` supplies neighbours; and deferred component set
and remove work in EVAL and CODEGEN. `creations/demos/lua_steering/` exercises
those primitives with 4,096 agents, two flow fields, neighbour separation, an
inline speed ring, and deferred arrival state. It has no C++ files and two
`macos-debug` render references, which also proves row 4. `lua_pipeline_demo`
is likewise Lua-only on `irreden_lua_creation`.

Row 3: `IRScript::registerStandardBindings`
(`engine/script/include/irreden/script/lua_bindings_default.hpp`, PR #4772,
closing #4764) is called by five creations and covered by
`test/script/lua_standard_bindings_test.cpp`; the task-3 trigger of
`lua-binding-automation.md` has not fired (no commit since 2026-06-01 adds
three or more `*_lua.hpp` files), so no `IR_BIND_LUA_COMPONENT` macro exists,
as the row requires; 46 hand-written binding files hold 2,499 lines (51 and
2,670 on 2026-10-27).

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-05-31 | #1412 / PR #1421 | G2: `C_SpatialIndex` and `IRSpatial.queryRadius` |
| 2026-06-01 | #1368 / PR #1432 | G1a: vec3/ivec3 packed fields in EVAL and CODEGEN |
| 2026-07-04 | PR #2198 | G1a: vec4/quat fields, EVAL only |
| 2026-07-20 | — | objective seeded |
| 2026-10-27 | sweep; #4764 | re-verified against master `ee85797c0`; binding count 51 files / 2670 lines; #4764 filed for the shared bindings header (row 3); row 3 wording aligned with the design doc's conditional macro |
| 2026-10-27 | #4764 / PR #4772 | `IRScript::registerStandardBindings`: one header for the shared math, enum and text-align bindings, adopted by five creations, with `test/script/lua_standard_bindings_test.cpp` |
| 2026-11-04 | #4819 / PR #4860 | `lua_perf_grid` joins render-verify with two `macos-debug` references |
| 2026-12-23 | sweep; #6309 | re-verified against master `f980aa72e`; row 3 ticked (PR #4772; the macro's trigger has not fired); binding count 46 files / 2,499 lines; epic #6309 filed with 14 children for rows 1, 2 and 4 |
| 2026-12-24 | #6309 / #6310–#6322 | Hosted EVAL figures, CODEGEN/EVAL authoring gaps, Lua-only host, and the `lua_steering` verification demo land; rows 1, 2, and 4 proposed ticked |
