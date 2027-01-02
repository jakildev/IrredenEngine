# engine/window/ — GLFW window + GL context

Wraps GLFW window creation, the OpenGL context (when the GL backend is
selected), and the input-event queue that `InputManager` drains each
frame.

## Entry point

`engine/window/include/irreden/ir_window.hpp` — exposes `IRWindow::` free
functions around the global `g_irglfwWindow` pointer. Most code does not
touch the window directly; input goes through `InputManager`, rendering
goes through `RenderManager`.

## `IRGLFWWindow`

Owns:

- `GLFWwindow*` and the monitor list.
- Fullscreen state.
- Event queues for keys, mouse buttons, scroll, and file drops
  (`FileDropEvent`, one per drop: paths plus the cursor) that `InputManager`
  drains each frame.

Construction sets GLFW hints: OpenGL 4.5 core profile when
`IR_GRAPHICS_OPENGL`, no API (`GLFW_NO_API`) for Metal/Vulkan builds.
4.5 is the floor — WSLg's Mesa-d3d12 driver caps there, while real
Linux/Windows GPU drivers expose 4.6. The engine uses no 4.6-only
features (no SPIR-V, no `gl_HelperInvocation`), so 4.5 lets a single
binary boot on every host.

`swapBuffers()` is called by `World::gameLoop()` at the end of each
render frame.

`IRWindow::setCloseGuard` lets an editor veto a pending close request,
including the native close button. `shouldClose()` evaluates the guard and
clears a vetoed request; `isCloseRequested()` only observes it. Confirmation
must issue a fresh `closeWindow()` request. The window owns the callback;
captured state must outlive it, or the creation must remove it first.

## Window modes

`IRWindow::WindowMode` (`ir_glfw_window.hpp`) selects how the window is
presented at creation, so an unattended launch never takes the screen from
whoever is using the host:

| Mode | What GLFW does | Use |
|---|---|---|
| `normal` | shown, focused, placed on the preferred monitor | a human at the keyboard |
| `background` | shown, `GLFW_FOCUSED` / `GLFW_FOCUS_ON_SHOW` off; lands behind the active window | an opt-in presented, unfocused window for a run that measures the real drawable path |
| `hidden` | `GLFW_VISIBLE` off — never mapped; context, framebuffer, synthetic input and screenshot readback all work | a hidden run that must keep the real swapchain |
| `offscreen` | `hidden` at the window level; the render backend renders the final composite into an engine-owned screen target and never presents | every unattended launch by default |

Resolution order is config `window_mode` < the `IR_WINDOW_MODE` env var <
`--window-mode` (engine-common arg; `IRArgs::Parser::windowMode()`). The
launcher fills the env rung only for an unattended launch — marked
`FLEET_UNATTENDED=1` (which `fleet-run` exports before exec'ing `ir-run` and
`fleet-up` exports to every pane) or run from an agent harness (Claude Code's
`CLAUDECODE` / `AI_AGENT`, Codex CLI's `CODEX_SANDBOX` / `CODEX_THREAD_ID`) —
with `offscreen`; `FLEET_WINDOW_MODE` replaces that default. No demo or skill
names the flag, and a bare `ir-run` in a human's own shell carries no marker,
so it shows its window with no flags. `--window-mode normal` after the
executable watches an unattended-shaped run, from a harness too.

`offscreen` exists because a hidden or occluded surface is still the OS's:
Metal vends drawables for it on the compositor's schedule (an occluded window
paced one capture run at half speed), and the GL spec leaves an unmapped
window's default framebuffer undefined. The render backends own the target
instead: `bindDefaultFramebuffer` / `clearDefaultFramebuffer` /
`readDefaultFramebuffer` route to it, `present` shows nothing, and the Metal
device never calls `nextDrawable` (`engine/render/CLAUDE.md` Gotchas). The
target has the swapchain's shape (BGRA8, no depth on Metal; RGBA8 + 24/8
depth-stencil on GL) at the window's framebuffer size, so pipeline states,
clears and screenshots are the ones a presented frame produces. Metal paces
an early frame to the primary display's refresh interval (what
`presentDrawable` gated); a late frame does not sleep. GL stays unthrottled
(`swapInterval 0`).

In `offscreen` the window, not the OS, owns that size. `IRGLFWWindow` keeps
the requested extent in window points and the framebuffer/window ratio it
measured once at creation (`measureFramebufferScale`: 2 on a retina Mac, 1 on
Windows and X11 whatever the DPI scale — never `glfwGetWindowContentScale`).
`getWindowSize` returns the extent, `getFramebufferSize` the extent × ratio,
so a request the OS clamps (Windows caps a window to the desktop work area)
still captures at the requested size. `IRWindow::setWindowSize` is the only
resize: in `offscreen` it fires the backend's framebuffer-size callback before
returning, and the hidden OS window's own framebuffer events never reach that
callback. A raw `glfwSetWindowSize` on `getRawWindow()` resizes nothing. GL
ends the run with a non-zero exit when the size exceeds `GL_MAX_TEXTURE_SIZE`,
`GL_MAX_FRAMEBUFFER_WIDTH/HEIGHT` or `GL_MAX_VIEWPORT_DIMS`. The presented
modes keep the OS surface and log a WARN naming both sizes when the OS gave
less than the request (fullscreen exempt).

An `offscreen` window reports the cursor as `kOffscreenCursorPoints`
(`(-1, -1)` window points, outside the window) and never reads GLFW's, so a
capture cannot depend on where the host's mouse sits. Every other mode
returns the live sample (`cursorPositionForMode`). The rule covers
`getCursorPosition` and the cursor stamped on scroll and file-drop events.
Synthetic input bypasses this read entirely (`engine/input/CLAUDE.md`).

Per-OS hooks live in `ir_window_platform.hpp`: on macOS every non-normal mode
switches the process to the accessory activation policy after `glfwInit` (no
Dock icon, no Cmd-Tab entry — and AppKit will not order an inactive app's
window over the active app's key window, which is what makes `background`
land behind). Those modes also set `GLFW_COCOA_MENUBAR` off before `glfwInit`:
with it on, GLFW makes the process a regular Dock app first, and the Dock
keeps the tile of a process demoted afterwards until someone clicks it. On
Windows `background` pushes the new window to the bottom of the z-order with
`SWP_NOACTIVATE`, since GLFW's non-activating show still inserts it on top.
X11 needs nothing beyond the hints.

`platformApplyApplicationId` gives a Windows process the taskbar identity the
`application_id` config key names, before the window exists, so its windows
share a button with a shortcut that carries the same id. Other hosts ignore it.

Minimized is deliberately not a mode: a minimized window reports a 0x0
framebuffer on Windows, and `VideoManager::captureScreenshot` skips every
shot. Fullscreen is ignored (with a log line) outside `normal`.

## Native file dialog

`file_dialog.hpp` is the host's "open" panel: one file, several, or a folder,
with a title, a starting directory and extension filters. Creations call
`IREngine::openFileDialog` (or Lua `IRDialog.open`), never the functions here
directly; decisions and the containment grant are in
[`docs/design/native-file-dialog.md`](../../docs/design/native-file-dialog.md).

- `runFileDialog(request, host, panel)` is the whole path around the OS:
  validate, refuse, call the injected panel, check what it returned. It
  refuses in a capture run, outside `WindowMode::NORMAL` and off the main
  thread, so a new gate goes here and gets a row in
  `test/window/file_dialog_test.cpp`.
- `platformOpenFileDialog` has one source per host, selected in
  `CMakeLists.txt`: `file_dialog_cocoa.mm` (`NSOpenPanel` as a sheet on the
  engine window), `file_dialog_win32.cpp` (`IFileOpenDialog`),
  `file_dialog_linux.cpp` (`zenity`, else `UNSUPPORTED`). Only the macOS one
  has been built and opened; the other two have never been compiled on their
  host.
- The panel is modal. GLFW releases every held key and button when the window
  loses focus to it, which is what keeps input state sane afterwards; a panel
  that does not take focus from the engine window would break that.
- A host panel's argument building stays a pure function in
  `file_dialog.cpp` (`detail::zenityArguments`, `detail::windowsFilterPattern`)
  so every host's test run covers it.

## Framebuffer vs. window size

Under HiDPI / scaling, the framebuffer is larger than the window. Use
`getFramebufferSize()` when you need the actual render target dimensions
and `getWindowSize()` when you need "logical" pixels. `RenderManager`
calls `getFramebufferSize()` internally. Resize through
`IRWindow::setWindowSize(points)` — both sizes move together in every mode;
moving only one skews `windowPointsToFramebufferPx` and synthetic GUI input.

## Gotchas

- **GLFW callbacks route via module-scope functions.** They look up the
  global `g_irglfwWindow` to post events. Creating a second window
  instance will not work without rethinking the callback plumbing.
- **No vsync flag in the public API.** Vsync is controlled via GLFW
  context hints at construction time. Flipping it post-init requires
  `glfwSwapInterval` plus a context-current check.
- **Fullscreen toggling recreates the GL context on some drivers.** Any
  GL resource handles become invalid after a fullscreen transition —
  `RenderManager` has to re-seat its buffers. Test before shipping.
- **Focus is not tracked by the input queue.** Background-window keys
  still enqueue. `engine/input/CLAUDE.md` covers the workaround.
- **`swapBuffers()` blocks on vsync.** If render FPS looks capped at
  60 for no reason, vsync is on.
