# engine/platform/ — platform detection and the graphics-backend definition

Header-only INTERFACE target `IrredenEnginePlatform`, first in the foundation
layer of `engine/layers.json`. `ir_platform.hpp` includes no engine header;
keep it that way, so every module can sit above it.

## The backend definition has one home

`engine/platform/CMakeLists.txt` is the only caller of
`IrredenEngine_setGraphicsBackendCompileDefinitions` (`cmake/ir_functions.cmake`).
It puts `IR_GRAPHICS_OPENGL` or `IR_GRAPHICS_METAL` on this target as an
INTERFACE definition. `IrredenEngineMath` links the target PUBLIC, so every
target that reaches `ir_math.hpp` gets the include path and the definition
together. A new target that includes `ir_platform.hpp` links
`IrredenEnginePlatform` (or anything above it); never add a second per-target
call.

## `ir_platform.hpp` highlights

- `IRPlatform::kGraphicsBackend`, `kIsOpenGL` (no `kIsMetal` / `kIsVulkan`
  bools — compare `kGraphicsBackend` directly).
- `IRPlatform::kOperatingSystem`, `kIsWindows`, `kIsMacOS`, `kIsLinux`.
- `IRPlatform::kGfx` — the conventions that differ by backend: screen Y
  direction, depth range (0..1 vs -1..1), mouse Y flip. Use it instead of
  `#ifdef`ing backends at call sites.
- `IRPlatform::kIsoToScreenSign` is built from `IRMath::vec2`, so it lives in
  `ir_math.hpp`, not here.

## Gotchas

- **A target compiled without the definition gets OpenGL silently.** The
  header's fallback branch is OpenGL, so on macOS a translation unit that
  sees the header but not `IR_GRAPHICS_METAL` gets the wrong conventions
  without an error. The include path and the definition travel on one
  target for that reason; don't add `engine/platform/include` to an include
  path by hand.
- **`kGfx` is `constexpr`.** Branching on it is optimized away per build.
  Backends do not switch at runtime — the decision is baked into the binary.
