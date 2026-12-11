#ifndef IR_INPUT_H
#define IR_INPUT_H

#include <irreden/ir_math.hpp>

#include <irreden/input/ir_input_types.hpp>
#include <irreden/input/input_manager.hpp>

namespace IRInput {

/// Global pointer to the active `InputManager`; managed by the engine runtime.
/// Prefer @ref getInputManager() for safe access.
extern InputManager *g_inputManager;
/// Returns a reference to the active `InputManager`. Asserts if not initialised.
InputManager &getInputManager();

/// Returns `true` if @p button is currently in @p buttonStatus this frame.
/// Queries the snapshot for the current pipeline event (INPUT / UPDATE / RENDER).
bool checkKeyMouseButton(KeyMouseButtons button, ButtonStatuses buttonStatus);
/// Returns `true` when all bits in @p requiredModifiers are set and none of the
/// bits in @p blockedModifiers are set in the current modifier state.
bool checkKeyMouseModifiers(
    KeyModifierMask requiredModifiers, KeyModifierMask blockedModifiers = kModifierNone
);
/// Returns the Shift/Ctrl/Alt/Super bits held in the current event snapshot.
KeyModifierMask heldKeyModifiers();

/// Cursor position for the current pipeline event's snapshot, in logical window
/// points with a top-left origin (the GLFW cursor convention). On a HiDPI
/// display one point spans several framebuffer pixels:
/// `IRRender::windowPointsToFramebufferPx` converts before the value meets a
/// render-space quantity.
IRMath::vec2 getMousePosition();
/// @ref getMousePosition with y measured in the backend's screen direction
/// (bottom-up on OpenGL). Still window points.
IRMath::vec2 getMousePositionScreen();

/// Returns `true` if gamepad @p button is currently in @p buttonStatus this frame.
/// Only gamepad 0 is queried by default; pass @p irGamepadId to select another.
/// Asserts if no gamepad was connected at engine startup.
bool checkGamepadButton(GamepadButtons button, ButtonStatuses buttonStatus, int irGamepadId = 0);

/// Current value of gamepad @p axis.
/// Sticks report [-1, 1]. Triggers report -1.0 when unpressed, +1.0 fully pressed.
/// Only gamepad 0 is queried by default; pass @p irGamepadId to select another.
/// Asserts if no gamepad was connected at engine startup.
float getGamepadAxis(GamepadAxes axis, int irGamepadId = 0);

/// This frame's summed wheel steps: +1 per scroll event with `yoffset > 0`, -1
/// per event below (the `CAMERA_SCROLL_ZOOM` rule; a trackpad's fractional
/// offset still counts as one step). Not hover-gated. Reads the same value
/// from INPUT, UPDATE and RENDER, after the ephemeral `C_MouseScroll`
/// entities are gone. Zero on a frame with no event.
int scrollDelta();
/// This frame's raw summed scroll offset `(x, y)`. Zero on a frame with no event.
IRMath::vec2 scrollOffset();

/// Ordered scroll and magnification events, unchanged across INPUT / UPDATE /
/// RENDER. The view expires at the next InputManager::tick(). Phases survive
/// zero deltas; magnification never contributes to the legacy scroll totals.
std::span<const PointerGestureEvent> pointerGestures();

/// The file drops delivered this frame: each is the absolute paths the user
/// dragged from the host onto the window, plus the cursor at the drop in the
/// window points @ref getMousePosition reports. Unchanged across INPUT /
/// UPDATE / RENDER; the view expires at the next InputManager::tick(), and a
/// drop nobody read by then is gone. Empty on a frame with no drop.
std::span<const FileDropEvent> droppedFiles();

/// @name Synthetic input (headless GUI/mouse verification harness)
/// Flip the active `InputManager` to consume injected events instead of GLFW
/// for the rest of the run, so a headless run can move the cursor and press
/// buttons. Inject calls assert if @ref beginSyntheticInput() was not called.
/// @{
/// Activate synthetic input for the remainder of the run (GLFW input suppressed).
void beginSyntheticInput();
/// Returns `true` when synthetic input is active.
bool isSyntheticInputActive();
/// Set the cursor for the next frame's snapshot, in the window points
/// @ref getMousePosition reports.
void injectMouseMove(IRMath::ivec2 screenPx);
/// Enqueue a button press/release, applied at the next frame boundary.
void injectButton(KeyMouseButtons button, ButtonStatuses status);
/// Enqueue a gamepad button edge, applied at the next frame boundary.
void injectGamepadButton(GamepadButtons button, ButtonStatuses status, int irGamepadId = 0);
/// Set a gamepad axis at the next frame boundary.
void injectGamepadAxis(GamepadAxes axis, float value, int irGamepadId = 0);
/// Enqueue a scroll delta, applied at the next frame boundary.
void injectScroll(double xOffset, double yOffset);
/// Enqueue complete gesture metadata without changing the cursor snapshot.
/// Uses the same ordered frame stream as native input, including zero deltas.
void injectPointerGesture(const PointerGestureEvent &event);
/// Enqueue a file drop, delivered through @ref droppedFiles at the next frame
/// boundary. The cursor snapshot is unchanged.
void injectFileDrop(FileDropEvent event);
/// @}

/// @name Internal input counters (used by input systems, not for general use)
/// @{
int getNumButtonPressesThisFrame(KeyMouseButtons button);
int getNumButtonReleasesThisFrame(KeyMouseButtons button);
bool hasAnyButtonPressedThisFrame();
/// @}
} // namespace IRInput

#endif /* IR_INPUT_H */
