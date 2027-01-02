# Irreden Engine
![Banner image](/docs/images/irriden_engine_baner.png)

## About
The Irreden Engine is an isometric "pixelatable" voxel content and game engine.

Created by and maintained by [jakildev](https://github.com/jakildev).

## Build
- Windows: CMake, OpenGL backend by default.
- macOS: CMake, Metal backend by default.

### Prerequisites
-   CMake 3.28+
-   A C++23 compiler toolchain
-   Git
-   Platform runtime prerequisites:
    -   Windows: OpenGL-capable hardware/toolchain
    -   macOS: Xcode Command Line Tools, plus full Xcode if you want Metal shader precompilation via `xcrun metal`

### Instructions
-   Clone the repository.
-   Configure CMake.
-   Build all targets.
-   Launch a demo creation.

### Windows launcher

With Git for Windows and the [Windows build tools](docs/agents/BUILD.md#windows-native-build-original-environment)
installed, double-click `Irreden.cmd` or run `.\Irreden.cmd` in PowerShell.
It builds IRLauncher on first use and reuses the checkout's `build/` directory.
On startup it checks the default branch of origin and fast-forwards a clean
checkout on that branch. It leaves feature branches and local edits alone.
Use `.\Irreden.cmd --offline` to skip the network check. A revision change
rebuilds the launcher. To refresh uncommitted changes, run
`engine/tools/bin/ir-build --target IRLauncher` in Git Bash.

Run `.\Irreden.cmd --install` once to add **Irreden** to your Windows Start menu.
Unpin any entry from an earlier install, then right-click that shortcut and
choose **Pin to taskbar**. The shortcut opens no console: a small window follows
a build or update, and a failed start shows the end of its log, which is kept in
`%LOCALAPPDATA%\Irreden`. The shortcut points to this checkout. Repeat the
install if you move it.

Choose **Voxel editor → Interactive → Run** or press **Enter** with the editor selected.
Run builds a missing target. Build + Run always builds first and launches only on success. Close the editor to return to the launcher.
Press **/** to search for a demo, editor or project by name, kind, tag or CMake target.
Projects need a [creation.json manifest](docs/design/engine-launcher.md) and a target in
the checkout's CMake build. Save favourites in Settings to pin them above the catalog.

### Resizable desktop tools

Set these entries in a creation's `config.lua` table or in its editor preset.

```lua
desktop_window = true,
desktop_min_width = 1000,
desktop_min_height = 640,
```

The minimums default to the initial client dimensions. Interactive windowed
runs use the actual framebuffer size at the configured GUI scale. Each run
directory keeps its restored client size, position, maximized state and monitor
in `save_files/desktop_window.irkv`. A window whose title bar would be out of
reach, for example because its monitor is gone, opens centred on the primary
monitor instead. The engine saves after the close guard accepts shutdown.
Fixed-resolution games, fullscreen, hidden runs and automated captures retain
their authored resolution by default. The launcher also stores its panel layout
at an accepted close.

On Windows and macOS, a border drag can render several frames between
simulation ticks. Keep simulation work in UPDATE. Lay out C++ widgets from
the GUI canvas during rendering. Use `IRPrefab::Layout::setCanvasRoot(root)`
for a full-window dockspace, or `setRoot(root, position, size, true)` for an
inset area. In each fixed/fraction pair the flexible pane absorbs the
remaining space after a drag or a saved layout restore.

Lua tools can assign `ir.render.onResize = function(width, height) ... end`.
The engine passes GUI canvas dimensions after resizing and before running
the render pipeline. Reposition or replace affected controls there.
`IRGui.destroyWidget` hides the widget and disables hits immediately, then
UPDATE releases it. See the [dockspace demo](creations/demos/ui_dockspace)
and [launcher](creations/launcher) for working examples.

### macOS quick start

1. Bootstrap dependencies:
```
./scripts/bootstrap_macos.sh
```
2. Configure:
```
cmake --preset macos-debug
```
3. Build:
```
cmake --build --preset macos-build-all
```
4. Optional quality/test targets:
```
cmake --build --preset macos-format-check
cmake --build --preset macos-lint
cmake --build --preset macos-tests
ctest --preset macos-default-tests
```

Notes:
-   The bootstrap script installs `ffmpeg`, `pkg-config`, `llvm`, and `qt@5` so video recording and the EasyProfiler GUI can work locally.
-   `qt@5` and `llvm` are Homebrew keg-only packages. The bootstrap script prints the `PATH`, `PKG_CONFIG_PATH`, and `CMAKE_PREFIX_PATH` exports needed for shell profiles and IDE environments.
-   Audio capture on macOS may require microphone permission for the host app (for example, Terminal or the IDE).


## Content and Socials
| Platform | Account | Usage |
| -------- | ----- | ---- | 
| TikTok |  [@jakildev](https://www.tiktok.com/@jakildev) | Creations that I make. |
| Instagram | [@jakildev](https://www.instagram.com/jakildev) | More of my life. |
| Youtube | [@jakildev](https://www.youtube.com/@jakildev) | Future long-form informative videos. | 

## Modules and Key Features
- Modules are built individually as static libraries and linked to dependant modules and third-party libraries.
- Modules are are included by other modules via a single ir_\<module_name\>.hpp file.
- Check out each module link for a complete list of features and developement roadmap. (TODO)

| Module | Features |
| ------ | -------- |
| IRAudio | - Probe and connect to audio devices including audio interfaces. <br> - Interface midi input channels and messages to be used as controllers for custom commands. <br> - Realtime audio streams from audio devices (WIP). |
| IRCommand | - Define commands with lambdas that are triggered by a variety of input sources. |
| IRECS | - Cache-efficient relational archetype-based entity-component-system. <br> - Define systems with lambdas that operate on entities containing specific components/relations. <br> - Create entities in batches with lambdas defining variable initialization of components. |
| IRInput | - OpenGL window and context creation with GLFW. <br> - Keyboard, mouse, and gamepad input events synchronized with game loop. <br> - Uncapped FPS mouse position for smooth rendering. |
| IRMath | - Isometric calculations for converting 3D positions to 2D isometric and 2D screen coordinates. <br> - GLM wrappers for vector math, RBG to HSV color conversion, and more. <br> - Easing functions for simple animations. <br>  |
| IRProfile | - Separated logging sinks for the engine and user creations. |
| IRRender | - Meshless voxel rendering using compute shaders to write 3D voxels to 2D isometric canvases. <br> - Fixed orthographic isometric view for rendering voxels removing the need for raymarching. <br>  - Interpolated pixel scrolling for a smooth pixel-art camera. <br> - Multiple voxel canvases allows for select game entities to be unlocked from voxel grid. |
| IRScript | - Provides a wrapper for common Lua C API functionality (WIP). <br> - Runtime configuration for engine such as window size, resolution, etc. (WIP). <br> - User can define entire implementation using just Lua files (Future). |
| IRTime | - Fixed FPS events for consistent number of update ticks per second. <br> - Uncapped FPS events with delta time for faster rendering updates. <br> - Constructable event pipelines using custom and built-in systems. |
| IRVideo | - MP4/H264 framebuffer capture is enabled via FFmpeg. <br> - Runtime toggle recording support (F9). |

## Usage

### Adding Your Own Project

Prefer integrating a private game through the conventional `creations/game/` path. When `creations/game/CMakeLists.txt` exists, the root build auto-discovers it so the game shows up beside the engine demos in the same CMake graph.

1. Create your game under `creations/game/`.
2. Add a demo-style `CMakeLists.txt` that links against `IrredenEngine`:
```cmake
add_library(IRGameLib STATIC
    src/example.cpp
)
target_link_libraries(IRGameLib PUBLIC IrredenEngine)

add_executable(IRGame main.cpp)
target_link_libraries(IRGame PUBLIC IRGameLib)
```
3. Configure from the engine root:
```bash
cmake --preset windows-debug
```
or:
```bash
cmake --preset macos-debug
```
4. Build the game target from the engine root:
```bash
cmake --build build --target IRGame
```
5. If your game defines helper targets such as `IRGameRun`, launch them from the same root build:
```bash
cmake --build build --target IRGameRun
```

For more advanced setups, the root `CMakeLists.txt` still supports `IRREDEN_USER_PROJECTS`, but `creations/game/` is the default path for a private integrated game project.

## Dependencies

| Name | Owning Module | Description/Usage  | Integration Details |
| ---- | -------| ------------------ | ------------------- |
| [RtAudio](https://github.com/thestk/rtaudio) | IRAudio | Realtime audio input/output. | [Details](/docs/text/dependencies/rtaudio.md)|
| [RtMidi](https://github.com/thestk/rtmidi) | IRAudio | Realtime MIDI input/output. | [Details](/docs/text/dependencies/rtmidi.md) |
| [miniaudio](https://github.com/mackron/miniaudio) | IRAudio | Audio file decoding and playback. | [Details](/docs/text/dependencies/miniaudio.md) |
| [GLFW](https://github.com/glfw/glfw) | IRInput | OpenGL window creation, inputs, and events. | [Details](/docs/text/dependencies/glfw.md) |
| [GLM](https://github.com/g-truc/glm) | IRMath | Mathematics operations for graphics programming. | [Details](/docs/text/dependencies/glm.md) |
| [EasyProfiler](https://github.com/yse/easy_profiler) | IRProfile | CPU profiler and GUI. | [Details](/docs/text/dependencies/easy_profiler.md) |
| [SpdLogger](https://github.com/gabime/spdlog) | IRProfile | Configurable and fast logging. | [Details](/docs/text/dependencies/spdlog.md) |
| [Fmt](https://github.com/fmtlib/fmt) | IRProfile | Formatting library used by SpdLog. | [Details](/docs/text/dependencies/fmt.md) |
| [Glad](https://github.com/Dav1dde/glad) | IRRender | OpenGL loading library. | [Details](/docs/text/dependencies/glad.md) |
| [OpenGL/glsl](https://www.khronos.org/opengl/) | IRRender | Graphics API/shading language. | [Details](/docs/text/dependencies/opengl.md) |
| [StbImage](https://github.com/nothings/stb) | IRRender | Multi-format image loading. | [Details](/docs/text/dependencies/stb_image.md) |
| [metal-cpp](https://developer.apple.com/metal/cpp/) | IRRender | C++ interface to Metal for the macOS backend (checked in). | [Details](/docs/text/dependencies/metal-cpp.md) |
| [glslang](https://github.com/KhronosGroup/glslang) | IRRender (build tool) | GLSL to SPIR-V front end behind generated Metal shader source (Metal builds only). | [Details](/docs/text/dependencies/glslang.md) |
| [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) | IRRender (build tool) | SPIR-V to Metal Shading Language translator behind generated Metal shader source (Metal builds only). | [Details](/docs/text/dependencies/spirv-cross.md) |
| [enkiTS](https://github.com/dougbinks/enkiTS) | IRJob | Lock-free work-stealing task scheduler for parallel job dispatch. | [Details](/docs/text/dependencies/enkits.md) |
| [LuaJIT](https://luajit.org/) | IRScript | Lua 5.1 scripting runtime with a JIT compiler. | [Details](/docs/text/dependencies/luajit.md) |
| [sol2](https://github.com/ThePhD/sol2) | IRScript | C++ bindings for Lua. | [Details](/docs/text/dependencies/sol2.md) |
| [FFMpeg](https://ffmpeg.org/) | IRVideo | Compression and encoding algorithms. | [Details](/docs/text/dependencies/ffmpeg.md) |
| [Catch2](https://github.com/catchorg/Catch2) | IRMath (benchmarks) | Micro-benchmark framework. | [Details](/docs/text/dependencies/catch2.md) |
| [GoogleTest](https://github.com/google/googletest) | Engine tests | Unit-test framework. | [Details](/docs/text/dependencies/googletest.md) |

`python3 scripts/lint_dependency_pins.py` checks each fetched pin against its page and this table.

## Contributing

**I AM CURRENTLY VERY INTERESTED IN FEEDBACK REGARDING THE DESIGN OF THIS ENGINE.**
-   If you have a suggestion, create a new discussion post or email me at jakildev@gmail.com.

### Development workflow

The engine is developed using a parallel-agent workflow on top of normal IDE-driven coding. See [`docs/fleet/README.md`](docs/fleet/README.md) for the human-facing tour: what each skill does, what each role does, and how the Cursor (human-in-the-loop) and fleet (autonomous) workflows fit together. Setup details live in [`docs/AGENT_FLEET_SETUP.md`](docs/AGENT_FLEET_SETUP.md).

### Ways to contribute
1. Submit an issue on github.
2. Add, expand, or modify the engine's ***prefabs*** (built-in components, entities, systems, and commands).
3. Other work on the engine itself.
4. Publish an open-source project using the Irreden Engine.

### Style Guidelines
#### Logical
1. Prefer early exit over chained or nested branching statements.
2. Prefer unique pointers over shared pointers or C-style memory allocation.
3. Use raw pointers when there is no transfer of ownership of memory.

#### Non-logical
1. Private class member variables are prefixed with "m_".
2. Public class member variables are postfixed with "_".
3. User-defined types used as *components* are prefixed with "C_".
4. Compute shader files are prefixed with "c_".
5. Vertex shader files are prefixed with "v_".
6. Fragment shader files are prefixed with "f_".
7. Geometry shader files are prefixed with "g_".

### Development quality checks
The repository includes quality targets for formatting and linting C/C++ code.

1. Configure with CMake:
```
cmake --preset macos-debug
```
2. Check formatting:
```
cmake --build --preset macos-format-check
```
3. Auto-format files:
```
cmake --build --preset macos-format
```
4. Run lint checks (includes naming conventions such as `m_` private members and `_` public members):
```
cmake --build --preset macos-lint
```

Requirements:
- `clang-format`
- `clang-tidy`

### CMake presets
Use presets for consistent local and CI commands:

1. Configure:
```
cmake --preset macos-debug
```
2. Build:
```
cmake --build --preset macos-build-all
```
3. Run formatting and lint checks:
```
cmake --build --preset macos-format-check
cmake --build --preset macos-lint
```
4. Build and run tests:
```
cmake --build --preset macos-tests
ctest --preset macos-default-tests
```

<!-- ## Performance (TODO) -->
<!-- -   Highlight sections that perform well. -->
<!-- -   Identify bottlenecks and main areas for improvement. -->
