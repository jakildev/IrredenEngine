# engine/prefabs/irreden/input/ — key/mouse/gamepad + hover

Hitbox-based hover/click detection, Lua component glue, and the systems that
populate button state. Device-state components and their entity builders live
with the underlying polling in `engine/input/`; this directory is the prefab
ECS surface layered above them.

## Key components

- `C_HitBox2D` — screen-pixel half-extents, tunable positive padding, and a
  `hovered_` flag. `enabled_` is authored; detached placement is transient and
  cannot overwrite it. Ordinary owners derive their center from world space;
  detached-canvas owners receive the exact composite center and footprint from
  `ENTITY_CANVAS_TO_FRAMEBUFFER` one frame before input consumes it.
- `C_HitBox2DGui` — full width/height, authored `enabled_`, and transient
  `hovered_` flag. AABB extends
  `[pos, pos + size_)` from a sibling `C_GuiPosition`, in
  **GUI-canvas-trixel coordinates** (top-left origin, +X right, +Y down).
  Kept separate from `C_HitBox2D` because the world hitbox lives in
  camera-transformed iso and the GUI hitbox lives in screen-space
  trixels — mixing the two coordinate systems silently mis-locates hover
  in either path.
- `C_KeyMouseButton` — wraps the `KeyMouseButtons` enum value. One entity
  per physical button, created at engine init.
- `C_KeyStatus` — a button state machine
  (`NOT_HELD`/`PRESSED`/`HELD`/`RELEASED`/`PRESSED_AND_RELEASED`) plus
  press/release frame counts.
- `C_MouseScroll` — ephemeral per-scroll event, owned by `InputManager` for
  one input frame.
- `C_EntityEventHandlers` — the world's registry of Lua
  `onHovered`/`onUnhovered`/`onClicked`/`onRightClick` callbacks, reached
  via `IRSystem::getEntityEventHandlers()`. A **singleton component**
  (#2582), not a process static: it is world-scoped state, so it
  **survives `resetGameplay()`** like every singleton — handlers
  registered before a scene transition are still registered after it —
  and **dies at `destroyAllEntities()`**, which `World::end()` runs while
  the Lua VM is still open. That ordering is what retired #2572's manual
  "the engine tail must call `clear()`" contract; `clear()` remains as
  the explicit unsubscribe-everything verb. `World`'s ctor seeds the row
  so no later registration can eager-create an entity mid-tick.

## Key systems

- `INPUT_KEY_MOUSE` (INPUT pipeline) — converts press/release counts
  into `C_KeyStatus` transitions.
- `INPUT_GAMEPAD` (INPUT pipeline) — deprecated compatibility shim; matches
  no entities because `InputManager` owns gamepad polling.
- `HITBOX_MOUSE_TEST` (INPUT pipeline) — tests `C_HitBox2D` against the
  mouse position in screen space. Caches camera pos/zoom at
  `beginTick` to translate world → screen consistently.
- `HITBOX_MOUSE_TEST_GUI` (INPUT pipeline) — tests `C_HitBox2DGui +
  C_GuiPosition` against the mouse projected into GUI-canvas-trixel
  coordinates. Computes the projection once per frame in `beginTick`
  by scaling `mouseFb / framebufferRes * guiCanvasSize`, `mouseFb` being
  `IRRender::getMousePositionMainFramebuffer()` — after T-293
  the screen-residual-yaw rotation is gone (folded into the trixel
  emit shaders' `faceDeform[]`), so no inverse rotation step is
  needed.
- `SYSTEM_ENTITY_HOVER_DETECT` (INPUT pipeline) — dispatches
  `onHovered`/`onUnhovered`/`onClicked`/`onRightClick` callbacks for
  entities whose hover state changed. Resolves the hovered entity from
  three sources in priority order: **GUI > authored depth priority > nearest
  iso depth** across world hitboxes and the trixel readback. Hitboxes are
  scanned once per frame via `forEachComponent` (no per-entity
  `getComponent`); exact ties retain archetype-iteration order. Callbacks are
  `sol::protected_function`s registered from Lua through the `IRInput`
  surface `LuaScript::bindLuaCommands()` binds:

  | Lua | Handler signature |
  |---|---|
  | `IRInput.onEntityHovered(fn)` / `onEntityUnhovered(fn)` | `fn(entityId)` |
  | `IRInput.onEntityClicked(fn)` | `fn(entityId, button)` — compare `button` against `IRInput.MouseButton.{LEFT,RIGHT}` |
  | `IRInput.onRightClick(fn)` | `fn()` — every right press, hovered entity or not |
  | `IRInput.removeEntityHandler(id)` | takes the id any registrar returned |
  | `IRInput.mouseWorldPosAt(ref)` | returns `x, y, z` on the world reference's nearest integer canvas-iso depth plane |
  | `IRInput.mouseIsoScreen()` | returns the screen-iso `x, y` input snapshot |

  Register from the main script state only (a coroutine-thread function
  would be called through that thread later). `IRInput.MouseButton` is the
  click-dispatch code (`EntityClickButton`), not an `IRInput.Key` value.
  A handler may register or remove handlers: a removal applies within the
  running pass, a registration from the next one.
  `creations/demos/lua_widgets/main.lua` is the reference hover label.
  Both cursor readers use the INPUT-event snapshot under which the hover was
  resolved, so a handler sees the cursor position for its own event.

## Pipeline order

For hover-driven creations, register the INPUT pipeline as:

```
HITBOX_MOUSE_TEST,
HITBOX_MOUSE_TEST_GUI,
SYSTEM_ENTITY_HOVER_DETECT,
```

The two hitbox systems write `hovered_` flags that
`SYSTEM_ENTITY_HOVER_DETECT` reads; reordering breaks the cascade.
Creations that don't use one of the hitbox sources can omit it — the
hover-detect scan walks zero entities for a missing component archetype
and falls through to the next priority tier.

## Commands

- `command_close_window.hpp` — `IRWindow::closeWindow()`.

## Entity builders

- `engine/input`'s `entity_key_mouse_button.hpp` defines two prefabs:
  - `kKeyMouseButton` — persistent button entity
    (`C_KeyMouseButton + C_KeyStatus`).
  - `kMouseScroll` — ephemeral scroll event, destroyed by `InputManager` on
    its next tick.

## Gotchas

- **Hover tests need cached camera state.** `HITBOX_MOUSE_TEST`'s
  `beginTick` caches `IRRender::getEffectiveCameraIso()` and `C_ZoomLevel`. Moving
  the camera inside the same tick with a separate system can desync
  the hover test by one frame.
- **Mouse scroll is ephemeral by design.** The GLFW scroll callback
  creates one `C_MouseScroll` entity per event, which `InputManager`
  destroys at the start of its next tick. This differs from key
  presses, which use persistent `C_KeyMouseButton + C_KeyStatus`
  state-machine entities queryable via `IRInput::checkKeyMouseButton()`
  at any time. Scroll is a continuous delta value, not a
  pressed/held/released state, so the ephemeral-event model fits
  the underlying GLFW push semantics naturally. Consume
  `C_MouseScroll` in the `INPUT` pipeline (the frame the entities
  are created, before the next input tick destroys them) or you
  miss it. From `UPDATE` or `RENDER`, read the frame's sum with
  `IRInput::scrollDelta()` (signed wheel steps) or `scrollOffset()` (raw
  `(x, y)` sum) instead; Lua mirrors both as `IRInput.scrollDelta()` /
  `IRInput.scrollOffset()`. The query is not hover-gated — the consumer
  gates it.
- **`C_KeyStatus` transitions after counts.** The system updates press/
  release counts first, then transitions the state machine. If you read
  state and counts in the same system, make sure you read them in the
  right order.
- **Hover callbacks are Lua-only.** `SYSTEM_ENTITY_HOVER_DETECT` stores
  `sol::protected_function`. C++ callers need to round-trip through a
  Lua registration path, or you have to add a new handler type.
- **Handlers run inside the system's `beginTick`.** A handler that creates
  or destroys entities uses the deferred `IREntity.deferred*` ops.
- **An unhover for a `resetGameplay()`-destroyed entity is suppressed,
  not delivered.** `previousHoveredEntity_` is an event payload, and a
  `System<N>` member survives the reset (systems are never destroyed), so
  the system registers a pre-destroy hook that nulls the id. Handlers see
  no `onUnhovered` for an entity the scene transition took — by design;
  the alternative was firing with a destroyed id (#2582).

## Deprecated

| Surface | Replacement | Migration | Tracking |
|---|---|---|---|
| `INPUT_GAMEPAD` | `InputManager` polling | Delete the C++ `createSystem<IRSystem::INPUT_GAMEPAD>()` or Lua `IRSystem.systemId(SystemName.INPUT_GAMEPAD)` registration and its include. Code that named the retired gamepad components or joystick prefab uses `IRInput::checkGamepadButton` / `getGamepadAxis`. | #5522 |
