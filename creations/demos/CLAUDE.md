# creations/demos/ — shareable example creations

Small, self-contained creations that exist to exercise or demonstrate a
specific engine feature. Each is an independent executable. Demos are one of
the tracked creation families in the engine repo (see
[`creations/CLAUDE.md`](../CLAUDE.md)); private creations (games, personal
editors, experiments) live as gitignored subdirectories under `creations/`.

## Inherits from engine baseline

Applies the rules in [`docs/agents/CLAUDE-BASELINE.md`](../../docs/agents/CLAUDE-BASELINE.md).
No opt-outs.

## Reference demos

Canonical starting points: `shape_debug` (C++-only reference and visual-regression
smoke target), `default` (minimal Lua-driven), `lua_pipeline_demo` (Lua only,
no C++, on the generic host), `lua_perf_grid` (codegen toolchain
reference, T-106..T-108 pattern), and `lua_steering` (CODEGEN systems with no
C++). Use `Glob creations/demos/*/` to see the full list.

## Adding a new demo

Start from the [`create-creation`](../../.claude/skills/create-creation/SKILL.md)
scaffold, which composes its pipelines from the suites below; take content, not
pipeline lists, from the closest demo. Add
`add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/demos/your_name)` to
`creations/CMakeLists.txt`. See `shape_debug/CMakeLists.txt` for the
canonical CMake shape.

A demo that joins the visual-regression harness also ships
`test/references/manifest.json`, and that file's `"target"` field is what
`render-verify --all` resolves the demo directory by — omit it and the demo is
silently absent from every sweep (#2919). Schema + flow:
[`.claude/skills/render-verify/SKILL.md`](../../.claude/skills/render-verify/SKILL.md).

A change to a demo's pipeline registration proves itself with Pipeline
listing ([`VALIDATION-RENDER.md`](../../docs/agents/VALIDATION-RENDER.md)).
The shared present tail and voxel UPDATE chain are
`IRPrefab::Pipeline::present()` / `voxelUpdate()`
(`engine/prefabs/irreden/render/pipeline_suite_*.hpp`); an optional row joins
through `.with_ = {stage<N>()}` and a default one leaves through `.omit_`.
The lit world is `worldRender({stage<N>(), ...})`: additions only, and it
attaches the lit-canvas components to the main canvas itself, so an adopter
drops its hand attach.
The unlit world is `unlitWorld({.with_ = {stage<N>()}, .omit_ = {...}})`:
geometry only, with no lighting stages or canvas attachment. A creation uses
one world suite, never both.

## Conventions

- **Catalog manifest.** Every demo ships `creation.json` v1. Its schema is
  [`docs/design/engine-launcher.md`](../../docs/design/engine-launcher.md) §D2.

- **Self-contained.** A demo must build and run without any private
  creation being present. Don't cross-link from a demo to a private
  creation's code.
- **Small.** A demo is supposed to *demonstrate*, not be a full game.
  If a demo is growing its own architecture, split it into a private
  creation. The tracked source-size ratchet is indexed in
  [`VALIDATION.md`](../../docs/agents/VALIDATION.md) as **Creation size**.
- **Deterministic where possible.** Avoid gratuitous randomness; makes
  the demo useful as a visual regression canary.
- **No runtime arguments.** Configuration lives in the creation's
  own config or a top-level `main.lua`. Command-line flags are fine
  for debug toggles but should never be required.

## Presentation

Follow the [presentation standard](../../docs/design/demo-presentation-standard.md) for each new demo.
- Set its manifest tier to `showcase`, `example`, or `fixture`.
- Write an 80–400 character description for that tier.
- For fixtures, describe what they verify and name the harness that runs them.
- Stage the presentation suite for showcases and examples.
- Supply their `default_view` reference and passing help probe.

## Gotchas

- **Runtime DLL copying is not free.** Every demo that links against
  FFmpeg/sol2/GLFW gets a POST_BUILD copy. Large demos slow down their
  incremental builds. Keep demos minimal.
- **Don't edit `creations/CMakeLists.txt` to re-order demo
  subdirectories.** Order doesn't affect build correctness, but some
  demos implicitly assume others have been built (tools/data pipelines
  especially). Append new entries; don't reshuffle.
- **Runtime directory layout is exe-relative.** `data/`, `shaders/`,
  `scripts/` must be siblings of the `.exe`. If you launch from the
  project root, file loading fails — use the `IR<Name>Run` target.
- **`IR*Run` must not repeat the asset-copy commands.** Asset staging is
  owned by `irreden_bundle_assets(<target> ...)` (parent
  [`creations/CLAUDE.md`](../CLAUDE.md) §"CMake boilerplate"), and the
  `IR*Run → IR*Exe → IR*Assets` dependency chain already guarantees
  `data/`/`shaders/`/`scripts/` are staged before the exe runs. Re-running
  `copy_directory` in the `IR*Run` target is redundant (idempotent but
  misleading — a reader of `Run` has no reason to suspect the `DEPENDS` chain
  covers it). A new demo copied from a reference must not carry the duplicate
  copies.
- **Keep Lua bindings lean.** A demo's `lua_component_pack.hpp` should
  register **only** the components the demo actually uses. Don't copy
  the kitchen-sink pack from another demo just to save typing.
- **Run-mode flags compose, but no automated run exercises every
  combination.** An invariant that holds only for a subset of flag
  combinations (`--walk` × `--probe-assert`, a shot-table index paired
  to its table) has no automated owner, so enforce it with a
  load-bearing `static_assert` on the geometric/config relationship (or
  a startup assert) — never a comment (#2617; verify the assert is
  load-bearing by restoring the bad value and watching the build fail).
  General rule: [`docs/agents/CODE-CONVENTIONS.md`](../../docs/agents/CODE-CONVENTIONS.md)
  §"Encode contracts in code, not in comments".
