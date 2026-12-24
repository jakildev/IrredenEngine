# Objective: a complete creation is authorable in Lua without touching C++

**Status:** active

## Outcome
A creation author builds a game-like creation — components, systems,
pipelines, input, behavior — entirely in Lua, at CODEGEN-native speed,
with the C++ engine consumed as primitives rather than edited.

## Done means
- [ ] EVAL-mode canonical-grid (16³/64³) perf numbers captured on the
  Linux fleet host (the repeatedly-flagged mechanical follow-up in
  `docs/design/lua-driven-ecs.md`).
- [ ] The G1–G4 authoring gaps close far enough that a many-agent
  navigation/steering demo is authorable in Lua: structured/container
  field types, shared-index capability, control flow for iterative
  kernels, structural change in a tick (`lua-driven-ecs.md` follow-ups).
- [x] The binding-automation follow-ups land: the shared
  `registerStandardBindings()` header (`docs/design/lua-binding-automation.md`
  task 1), and the `IR_BIND_LUA_COMPONENT` macro only if that doc's task-3
  trigger fires (a PR adding three or more trivial `_lua.hpp` files at
  once).
- [ ] A demo authored 100% via Lua schema ships and participates in the
  verify culture (render-verify or gui-verify, not just "it runs").

## Non-goals
Replacing C++ for cross-entity stateful solvers — the authoring boundary
ruled in #1400 stands (per-entity data-parallel arithmetic → Lua/CODEGEN;
solvers → C++ primitives consumed by batched query). Component-schema
hot-reload (explicitly deferred). Codegen'ing the binding files
themselves (rejected in `lua-binding-automation.md`).

## Current state
Measured against master `f980aa72e` on 2026-12-23. Row 3 verifies; rows 1, 2
and 4 are open, and epic #6309 (14 children, #6310–#6323, filed 2026-12-23)
decomposes all three. The two-path architecture holds: CODEGEN
(`cmake/lua_codegen/`) emits typed C++ from `.lua` schemas at build time and
EVAL (LuaJIT + sol2) keeps hot-reload alive via `IRSystem.replaceSystemBody`.
Row 1: no EVAL-mode figure exists for the 16³ or 64³ grid on any host. CODEGEN
is measured beside C++ at 64³ by the hosted perf gate on GPU-less Linux
runners, and on macOS Metal (`docs/perf/lua-perf-grid-config-parity/`, PR
#5656); #6310 adds the EVAL cells to the hosted gate. Row 2: G2 shipped as
`C_SpatialIndex` and `IRSpatial.queryRadius` (PR #1421), G1a as vec3/ivec3 in
both paths (PR #1432) and vec4/quat in EVAL only (PR #2198); G1b inline
arrays, G3 bounded iteration (`cmake/lua_codegen/system_dsl.cpp` rejects
`while`, `repeat` and `break`) and a navigation primitive, and G4 deferred
component set and remove (only `deferredCreate`, `deferredDestroy`,
`deferredCall` and `deferredDestroyTree` are bound) are unbuilt, and no
steering demo exists; #6312–#6322 cover them.

Row 3: `IRScript::registerStandardBindings`
(`engine/script/include/irreden/script/lua_bindings_default.hpp`, PR #4772,
closing #4764) is called by five creations and covered by
`test/script/lua_standard_bindings_test.cpp`; the task-3 trigger of
`lua-binding-automation.md` has not fired (no commit since 2026-06-01 adds
three or more `*_lua.hpp` files), so no `IR_BIND_LUA_COMPONENT` macro exists,
as the row requires; 46 hand-written binding files hold 2,499 lines (51 and
2,670 on 2026-10-27). Row 4: every Lua creation carries hand-written C++
(`lua_pipeline_demo` 108 lines, `lua_perf_grid` 475, `lua_widgets` 1,616);
`lua_perf_grid` has two `macos-debug` render-verify references (PR #4860),
`lua_pipeline_demo` one, and `lua_widgets` runs under gui-verify; #6311 adds a
generic Lua creation host and ports `lua_pipeline_demo` to zero hand-written
C++.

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
