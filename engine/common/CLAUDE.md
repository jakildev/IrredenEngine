# engine/common/ — engine-wide constants and lock annotations

Compile-time-only module. No managers, no state. One header most other
modules include. Platform detection lives below it, in
[`engine/platform/`](../platform/CLAUDE.md).

## Headers

- `engine/common/include/irreden/ir_constants.hpp` — numeric constants
  that are global engine tuning knobs (frame rate, chunk sizes, zoom
  bounds, trixel distance sentinels, world extents).
- `engine/common/include/irreden/ir_thread_safety.hpp` — lock annotations for
  the opt-in macOS check; empty in every ordinary build
  ([contracts](../../docs/agents/THREAD-SAFETY.md)).

There is no `ir_common.hpp` umbrella — include the specific header.

## `ir_constants.hpp` highlights

- `IRConstants::kFPS = 60` — main loop fixed-step rate.
- `IRConstants::kChunkSize = 32` — voxel chunk edge (32×32×32).
- `IRConstants::kTrixelDistanceMaxDistance` — sentinel distance used to
  clear the trixel depth texture. Read by GLSL as the "nothing here" depth.
- Zoom bounds, world extents.

Voxel pool sizing is runtime, not compile-time — see
`IRRender::VoxelPoolConfig` in `engine/render/include/irreden/render/voxel_pool_config.hpp`.
Override the default 64³ edge by setting `voxel_pool_edge = N` in the
creation's `config.lua`; the engine's pre-init pass applies it before
`RenderManager` construction (see `engine/world/CLAUDE.md`
"Init-affecting runtime params").

Treat this file as read-mostly. Changing a value here typically ripples
through shaders (which read it via `ir_constants.glsl`) and several
systems.

No `src/` — everything is header-only.

## Gotchas

- **Changing a constant is an ABI event.** `ir_constants.hpp` is included
  by half the engine. Changing a value triggers a massive rebuild; just
  don't be surprised.
- **GLSL mirror.** Any constant that also lives in `ir_constants.glsl`
  must be kept in sync manually. Grep the constant name in
  `engine/render/src/shaders/` before changing it.
