# engine/input/ — keyboard, mouse, gamepad state

Polls GLFW event queues each frame and exposes per-button state machines
and mouse position. Input state is split by pipeline event (INPUT, UPDATE,
RENDER) so each stage sees the state relevant to its tick.

## `IRInput::` public API

### Keyboard / mouse

- `kKeyMouseButtonInfo` is the single table for each button's GLFW code,
  display token, Lua short name, and C++ enumerator name. Add or update a
  keyboard/mouse entry there; its compile-time checks keep the derived
  lookup and Lua tables aligned with `KeyMouseButtons`.
- `checkKeyMouseButton(button, status)` — is this button in this state?
- `checkKeyMouseModifiers(requiredMods, blockedMods)` — Shift/Ctrl/Alt/Super mask check (Super is Command on macOS);
  `heldKeyModifiers()` returns the mask and `modifiersMatch` is its pure predicate.
- `getMousePosition()` — cursor position in logical window points (top-left
  origin, the GLFW convention) for the current pipeline event's snapshot.
- `getMousePositionScreen()` — the same, with y in the backend's screen
  direction. Both are points, not framebuffer pixels: a HiDPI framebuffer is
  denser than the window, and `IRRender::windowPointsToFramebufferPx` is the
  one conversion to the pixels `IRRender::getViewport()` is in.
- Per-button press/release frame counters.
- `droppedFiles()` — the files and folders dragged onto the window since the
  previous frame, one `FileDropEvent` per drop (absolute paths, cursor in
  window points). A one-frame poll like `scrollDelta()`; contract and the Lua
  path grant in [`native-file-dialog.md`](../../docs/design/native-file-dialog.md)
  §"Dropped files".

### Synthetic input (headless GUI/mouse verification, #1793)

- `beginSyntheticInput()` — flip the `InputManager` to consume injected
  events instead of GLFW for the rest of the run, so a headless run can move
  the cursor and press buttons. Run-scoped (mirrors
  `IRVideo::isAutoCaptureActive()`'s fixed-step flip); inactive path stays
  byte-identical to GLFW-only. `isSyntheticInputActive()` reports the flag.
  The injected cursor wins in every window mode; without synthetic input an
  `offscreen` run reads the fixed off-window cursor (`engine/window/CLAUDE.md`
  "Window modes"), never the host's.
- `injectMouseMove(screenPx)` (window points) / `injectButton(button, status)` /
  `injectGamepadButton(button, status, id)` /
  `injectGamepadAxis(axis, value, id)` / `injectScroll(dx, dy)` /
  `injectFileDrop(event)` — feed the same snapshot the GLFW path writes;
  applied at the next frame boundary (one batch per `tick()`). The inject
  calls assert if `beginSyntheticInput()` was not called first. Gamepad
  injection is C++-only. Design:
  [`docs/design/gui-mouse-harness.md`](../../docs/design/gui-mouse-harness.md) §"Phase 1".

#### Lua surface for synthetic input (#1981)

`LuaScript::bindLuaInput()` (in `engine/script/include/irreden/script/lua_input_bindings.hpp`)
exposes the synthetic-input API to Lua alongside two new enum tables:

```lua
-- Full C++ enum names for injectButton's button argument.
-- Distinct from IRInput.Key (short-names); both map the same enum integers.
IRInput.KeyMouseButtons.kKeyButtonSpace   -- == IRInput.Key.SPACE
IRInput.KeyMouseButtons.kMouseButtonLeft

-- Plural form, same ordinals as IRInput.ButtonStatus.
IRInput.ButtonStatuses.NOT_HELD
IRInput.ButtonStatuses.PRESSED

IRInput.beginSyntheticInput()
IRInput.isSyntheticInputActive()          -- → bool
IRInput.injectButton(button, status)      -- integers from the tables above
IRInput.injectMouseMove(x, y)            -- window points
IRInput.injectScroll(dx, dy)
IRInput.injectFileDrop(paths, x, y)       -- array of paths, window points

IRInput.scrollDelta()                     -- → int, signed wheel steps this frame
IRInput.scrollOffset()                    -- → x, y raw offset sum this frame
IRInput.droppedFiles()                    -- → { { paths = {...}, x =, y = }, ... } this frame
```

`bindLuaInput()` is idempotent and extends the `IRInput` table created by
`bindLuaCommands()` — call both. `droppedFiles` comes with `bindLuaCommands()`
too and grants the paths it returns; `injectFileDrop` is harness-only.
Acceptance tests: `test/script/lua_input_bindings_test.cpp`,
`test/script/lua_file_drop_test.cpp`.

### Gamepad

- `checkGamepadButton(button, status, irGamepadId = 0)` — is this gamepad button in
  this state? Uses `GamepadButtons` enum (A/B/X/Y, bumpers, triggers-as-buttons,
  D-pad, thumbsticks, Back/Start/Guide). Asserts if the id has no state; a pad
  that disconnects remains readable at rest.
- `getGamepadAxis(axis, irGamepadId = 0)` — analogue axis value. Uses `GamepadAxes`
  enum: `kGamepadAxisLeftX/Y`, `kGamepadAxisRightX/Y` report [-1, 1]; triggers
  (`kGamepadAxisLeftTrigger`, `kGamepadAxisRightTrigger`) report -1.0 unpressed,
  +1.0 fully pressed. Asserts if the id has no state; a pad that disconnects
  remains readable at rest.

Both functions query `InputManager`'s snapshot for the current pipeline event.
The manager polls every mapped gamepad once per frame; `INPUT_GAMEPAD` is no
longer required.

**Controller compatibility.** GLFW uses the SDL gamepad mapping database to
normalise button/axis layout. Any controller with a `gamecontrollerdb.txt`
entry (covers Xbox, PlayStation, most generic HID gamepads) reports through
the above enums without per-type special-casing. Unmapped HID devices are
ignored.

## `InputManager`

Creates one entity per physical keyboard/mouse button. Keyboard, mouse cursor,
and button input is snapshotted per pipeline event (INPUT, UPDATE, RENDER).
Gamepad axes are latched once per frame, so every event reads the same values.

### Button state machine

`ButtonStatuses`:

```
NOT_HELD → (press)   → PRESSED
PRESSED  → (hold)    → HELD
HELD     → (release) → RELEASED
RELEASED → (idle)    → NOT_HELD
PRESSED  → (release in same frame) → PRESSED_AND_RELEASED
```

`advanceInputState(IRTime::Events event)` transitions buttons forward
(`PRESSED → HELD`, `RELEASED → NOT_HELD`) at the start of each pipeline
stage. Forgetting to advance for an event means stale state persists.

## Hover / hitbox

Input-driven but render-aware. `HITBOX_MOUSE_TEST` tests `C_HitBox2D` with a
`C_WorldTransform` against the cursor each INPUT tick; the hover-detect system
then fires registered callbacks. `C_HitboxRect` and `C_HitboxCircle` have no
reader:

- `onHovered` / `onUnhovered` — entity-wide.
- `onClicked` — matches a button status.

Callbacks are `sol::protected_function` (Lua) or plain `std::function`
(C++). They're stored by handler id so you can deregister them.

## Gotchas

- **Must `advanceInputState(event)` per frame.** If a pipeline forgets
  the advance, `PRESSED` lingers and fires the same handler every tick.
  Engine prefabs already do this; custom pipelines need to as well.
- **Gamepads are detected at startup only.** `InputManager` indexes mapped
  gamepads in GLFW joystick-id order. Hot-plugging requires a restart. A pad
  whose poll fails is released to rest, stays disconnected, and remains
  readable at rest through its assigned id.
- **Synthetic gamepads connect densely.** Injection into id N connects ids
  0..N at the next `tick()` and suppresses GLFW polling for the run.
- **Hover needs hitbox + transform.** No fallback — an entity with only
  a `C_LocalTransform` / `C_WorldTransform` will never register a hover.
- **No window-focus tracking.** Input fires regardless of whether the
  window has focus. If this matters, filter in the system using a GLFW
  focus query.
- **Lua callback lifetime.** Follows the same `sol::protected_function`
  ownership rules as all Lua callbacks — see `engine/script/CLAUDE.md`
  Gotchas ("LuaScript lifetime is absolute"). Register the callback for
  the lifetime of the entity.
- **`C_MouseScroll` is ephemeral, not persistent.** Each scroll event
  creates a short-lived entity carrying `C_MouseScroll`. Unlike persistent key
  state (one entity per button, alive for the session), scroll entities
  are born per-event and `InputManager` destroys them at the start of its
  next `tick()`, whether or not the creation registers `LIFETIME`. Systems that
  iterate `C_MouseScroll` must therefore accumulate deltas in their
  `endTick` rather than reading a single "current scroll" component —
  multiple scroll events can arrive in one frame, each as its own
  entity. The scrollZoomSystem in `creations/editors/voxel_editor/` is
  the canonical example. For a reader outside `INPUT`,
  `IRInput::scrollDelta()` / `scrollOffset()` return the frame's sum, taken
  in `processScrolls` before the next input tick destroys the entities.
