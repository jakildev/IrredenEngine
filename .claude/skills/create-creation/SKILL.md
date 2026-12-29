---
name: create-creation
description: >-
  Scaffolds a new Irreden Engine creation (demo, editor, or game): the
  CMakeLists.txt with engine linkage and asset staging, the C++ entry point
  with pipeline and command registration, optional Lua wiring, and the
  registration in `creations/CMakeLists.txt`. Use when the user wants to
  create a new project, demo, editor, or game within the engine.
---

# Create a New Creation

A creation is an executable linking the engine, under `creations/<category>/`
(`demos/`, `editors/`, `hana_class_projects/`, or the private `game/` path).
Minimum file sets, visibility tiers, and the asset-staging rule:
[`creations/CLAUDE.md`](../../../creations/CLAUDE.md); demo conventions:
[`creations/demos/CLAUDE.md`](../../../creations/demos/CLAUDE.md) §"Adding a
new demo". References: `creations/demos/shape_debug/CMakeLists.txt` (canonical
CMake), `creations/demos/default/main.cpp` (C++-only),
`creations/demos/default/main_lua.cpp` plus its binding files (Lua).

## 1. CMakeLists.txt

Replace `YourCreation` / `YOUR_CREATION` with the real name — they are scaffold
sentinels that `simplify` flags if they survive into source:

```cmake
set(IR_YOUR_CREATION_RUNTIME_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${IR_YOUR_CREATION_RUNTIME_DIR})
add_executable(IRYourCreation main.cpp)
target_link_libraries(IRYourCreation PUBLIC IrredenEngine)

# Exe-relative data/ shaders/ scripts/ (+ Windows DLLs) and the
# IRYourCreationPackage bundle target. Never hand-roll an *Assets target.
irreden_bundle_assets(IRYourCreation SCRIPTS config.lua)
# The launcher's launch options. After the staging above: it runs the exe.
irreden_args_descriptor(IRYourCreation)
irreden_package_target(IRYourCreation)

add_custom_target(IRYourCreationRun
    COMMAND $<TARGET_FILE:IRYourCreation>
    DEPENDS IRYourCreation IRYourCreationAssets
    WORKING_DIRECTORY ${IR_YOUR_CREATION_RUNTIME_DIR}
    USES_TERMINAL
)
```

Add these defaults to the bundled `config.lua`.

```lua
gui_font = "builtin"
gui_font_size = 12
```

A Lua creation lists every script in `SCRIPTS` (`main.lua config.lua ...`, as
in `creations/demos/default/CMakeLists.txt`); Lua-defined components or
systems add `irreden_lua_codegen(...)` (`lua-creation-setup` skill).

## 2. Register

Create `creation.json` beside the CMake file. It uses the v1 schema in
[`docs/design/engine-launcher.md`](../../../docs/design/engine-launcher.md) §D2
and lists the runnable target plus an `Interactive` preset. The target sets
`"package": true` because the CMake above calls `irreden_package_target`;
`python3 scripts/lint_creation_manifests.py --build-dir build` checks the pair,
and that every listed target calls `irreden_args_descriptor`. For a tracked demo,
set `"tier"` to `showcase` for a featured capability, `example` for a worked
example, or `fixture` for a harness-driven check. Write an 80–400 character
`"description"` and put the entry point first in `"source"`, for example
`[{"path": "creations/demos/your_creation/main.cpp", "note": "C++ entry point"}]`.

- Engine-owned: append
  `add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/<category>/<name>)` to
  `creations/CMakeLists.txt` — append, never reorder.
- Private game: place it in `creations/game/`; the root `CMakeLists.txt`
  auto-adds it when `creations/game/CMakeLists.txt` exists.

## 3. Entry point

### `main.cpp`

```cpp
#include <irreden/ir_engine.hpp>

// COMPONENTS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

// PIPELINE SUITES
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>

// SYSTEMS (only the stages no suite creates)
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/update/systems/system_lifetime.hpp>
#include <irreden/update/systems/system_velocity.hpp>

// COMMANDS
#include <irreden/render/commands/command_zoom_in.hpp>
#include <irreden/render/commands/command_zoom_out.hpp>

// PRESENTATION (F1 help, F3 frame-rate HUD, Escape settings, hover help)
#include <irreden/render/presentation.hpp>

#include <list>

namespace {

constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {2.0f, IRMath::vec2(0, 0), 0.0f, "default_view"},
};

// Once per UPDATE tick, entities or not. Drop it with its hook if unused.
void tickScene() {}

} // namespace

void initSystems();
void initCommands();
void initEntities();

int main(int argc, char **argv) {
    IREngine::init(argc, argv);
    initSystems();
    initCommands();
    initEntities();
    IRPrefab::Presentation::applyDefaultView(kShots[0]);
    IREngine::gameLoop();
    return 0;
}

void initSystems() {
    std::list<IRSystem::SystemId> updatePipeline{
        IRSystem::createFrameSystem("YourCreationTick", tickScene),
        IRSystem::createSystem<IRSystem::VELOCITY_3D>()};
    updatePipeline.splice(updatePipeline.end(), IRPrefab::Pipeline::voxelUpdate());
    updatePipeline.push_back(IRSystem::createSystem<IRSystem::LIFETIME>());
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Pipeline::worldRender();
    // The suite needs TEXT_TO_TRIXEL ahead of it and the composite after.
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({
            .with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()},
        })
    );
    IREngine::appendCaptureSystems(renderPipeline, kShots);
    IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRCommand::createCommand<IRCommand::ZOOM_IN>(
        InputTypes::KEY_MOUSE, ButtonStatuses::PRESSED,
        KeyMouseButtons::kKeyButtonEqual
    );
    IRCommand::createCommand<IRCommand::ZOOM_OUT>(
        InputTypes::KEY_MOUSE, ButtonStatuses::PRESSED,
        KeyMouseButtons::kKeyButtonMinus
    );
    IRPrefab::Presentation::registerCommands();
}

void initEntities() {
    const IREntity::EntityId cube = IREntity::createEntity(
        IRComponents::C_LocalTransform{IRMath::vec3(0.0f)},
        IRComponents::C_VoxelSetNew{IRMath::ivec3(8, 8, 8), IRMath::Color{120, 180, 220, 255}}
    );
    IRPrefab::HoverHelp::set(cube, "One sentence that says what this is.");
}
```

### `main_lua.cpp`

`registerLuaBindings()` runs **before** `IREngine::init(argc, argv)`; the rest
is identical:

```cpp
#include <irreden/ir_engine.hpp>
#include "lua_bindings.hpp"
// ... same includes as above, plus Lua-bound components/systems ...

int main(int argc, char **argv) {
    MyCreation::registerLuaBindings();
    IREngine::init(argc, argv);
    initSystems();
    initCommands();
    initEntities(); // or IREngine::runScript("main.lua") when Lua builds the scene
    IRPrefab::Presentation::applyDefaultView(kShots[0]); // after the scene exists
    IREngine::gameLoop();
    return 0;
}
```

Binding files: `lua-creation-setup` skill.

## Pipeline order

INPUT → UPDATE → RENDER and the orderings within each pipeline:
[`engine/system/CLAUDE.md`](../../../engine/system/CLAUDE.md) §Pipelines. Never
list a suite's stage by hand: `voxelUpdate()`, one of `worldRender()` or
`unlitWorld()`, and `present()` own those orders, and the stage tables they read, optional rows included, are in
`engine/prefabs/irreden/render/pipeline_suite_registry.hpp`. How to add or omit
a row: [`creations/demos/CLAUDE.md`](../../../creations/demos/CLAUDE.md)
§"Adding a new demo".

## Done when

For a showcase or example, put the first shot in
`test/references/manifest.json`. A plain launch applies the same shot through
`Presentation::applyDefaultView`. Replace the example name and preset with
the creation's target and the preset where the reference is captured.

```json
{
  "demo": "your_creation",
  "target": "IRYourCreation",
  "sweep_backends": ["macos-debug"],
  "screenshot_subdir": "save_files/screenshots",
  "shots": ["default_view"]
}
```

Capture and inspect `default_view` with
`python3 scripts/render-verify.py --target IRYourCreation --update-references`.
Run `python3 scripts/presentation-verify.py --target IRYourCreation` for the
help probe.

`fleet-build --target IRYourCreation` is green and
`fleet-run --timeout 15 IRYourCreation` runs from the exe directory
([`docs/agents/BUILD.md`](../../../docs/agents/BUILD.md) §"Running an
executable").
