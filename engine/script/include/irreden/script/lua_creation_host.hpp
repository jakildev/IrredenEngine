#ifndef LUA_CREATION_HOST_H
#define LUA_CREATION_HOST_H

// The host of a creation written only in Lua: `irreden_lua_creation()`
// (`cmake/ir_functions.cmake`) compiles `lua_creation_main.cpp` into the
// creation's executable, which calls `runLuaCreation`. The script owns the
// pipelines, the entities and the shot table; the host owns `main`, the
// bindings and the capture wiring.
//
// Lua surface on top of `bindLuaDrivenEcs()` and `registerStandardBindings()`:
//
//   IRPipeline.voxelUpdate(opts?)   -> { SystemId, ... }
//   IRPipeline.worldRender(opts?)   -> { SystemId, ... }
//   IRPipeline.unlitWorld(opts?)    -> { SystemId, ... }
//   IRPipeline.present(opts?)       -> { SystemId, ... }
//       Creates the suite's stages and returns their ids in table order, for
//       the script to splice into `IRSystem.registerPipeline`.
//       opts = { with = { SystemName, ... }, omit = { SystemName, ... } }:
//       `with` adds default-off rows and `omit` drops default-on ones; every
//       name must be a row of that suite (`pipeline_suite_registry.hpp`).
//       `worldRender` also attaches the lit-canvas components to the active
//       canvas; `unlitWorld` is geometry only, and a creation uses one of the
//       two. Raises, before creating anything, on a name outside the suite, a
//       stage that already exists, or an omitted stage that a remaining one
//       reads a resource from.
//   IRPipeline.system(IRSystem.SystemName.X) -> SystemId
//       Finds or creates one prefab system that no suite lists. Raises on a
//       suite stage, and on a name outside the host's stage table (`kStages`
//       in `lua_creation_host.cpp`). Any `MODIFIER_*` resolver name installs
//       the whole resolver pipeline, so ask for one before the first
//       `IRModifier` call that needs it.
//   IRGui.makeLabel(x, y, text, color, { font = IRText.builtin(), size = 12 })
//       For native screen text, build the RENDER list in this order:
//       `system(TEXT_TO_TRIXEL)`, the world suite, `system(WIDGET_RENDER_LABEL)`,
//       then `present({ with = { SCREEN_TEXT } })`. TEXT_TO_TRIXEL resets the
//       queue before widgets fill it; SCREEN_TEXT draws it after the GUI canvas.
//   IRCanvas.text(name, text, x, y, opts?)
//       Queues text on a canvas. The RENDER list starts with TEXT_TO_TRIXEL,
//       followed by the world suite and other canvas producers, CANVAS_DRAW,
//       then the `present()` stages. IRCanvas.framebufferImage is unsupported
//       because the host does not expose IMAGE_TO_FRAMEBUFFER.
//   IRCommand.registerAction({ id = ..., keys = { "V" }, run = ... })
//   IRCommand.invokeAction(id)
//       Bound keys run in the normal update loop. IRInput exposes the short
//       enum tables, including Key, Modifier, ButtonStatus and InputType.
//   IRInput.beginSyntheticInput()
//       Opts in to scripted input, including during capture. Queue keys with
//       injectButton(KeyMouseButtons.kKeyButtonV, ButtonStatuses.PRESSED),
//       using the enum tables under IRInput. injectMouseMove takes whole
//       window points.
//   IRCapture.setShots({ { zoom =, x =, y =, yaw = 0, label = }, ... })
//       Declares the `--auto-screenshot` shot table: camera zoom, iso offset
//       and Z-yaw in radians. The last call wins. Raises once the entry script
//       has returned, because the capture system then holds the table.

#include <irreden/render/pipeline_suite_create.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/video/auto_screenshot.hpp>

#include <list>
#include <span>
#include <string>
#include <vector>

namespace IRScript {

/// The three calls into an `irreden_lua_codegen` run's registry. All-default
/// means the creation has no codegen sources.
struct LuaCreationCodegen {
    void (*registerComponents_)(LuaScript &) = nullptr;
    void (*registerSystems_)() = nullptr;
    EcsMode defaultMode_ = EcsMode::EVAL;
};

/// The shot table `IRCapture.setShots` fills. Owns the label storage
/// `AutoScreenshotShot::label_` points into, so it must outlive the game loop.
class LuaCaptureShots {
  public:
    /// A one-shot table at the origin, so a script that declares no shots still
    /// serves `--auto-screenshot`.
    LuaCaptureShots();

    LuaCaptureShots(const LuaCaptureShots &) = delete;
    LuaCaptureShots &operator=(const LuaCaptureShots &) = delete;

    /// @p labels[i] names @p shots[i]; each shot's own `label_` is overwritten.
    void assign(std::vector<IRVideo::AutoScreenshotShot> shots, std::vector<std::string> labels);

    /// After this, `IRCapture.setShots` raises.
    void freeze() {
        m_frozen = true;
    }
    bool frozen() const {
        return m_frozen;
    }
    const std::vector<IRVideo::AutoScreenshotShot> &shots() const {
        return m_shots;
    }

  private:
    std::vector<IRVideo::AutoScreenshotShot> m_shots;
    std::vector<std::string> m_labels;
    bool m_frozen = false;
};

/// What `IRPipeline` creates systems with. `stages_` must name every row of the
/// suite tables and outlive the script state.
struct LuaPipelineStages {
    using SuiteFn = std::list<IRSystem::SystemId> (*)(const IRPrefab::Pipeline::StageOptions &);

    std::span<const IRPrefab::Pipeline::Stage> stages_;
    SuiteFn voxelUpdate_ = nullptr;
    SuiteFn worldRender_ = nullptr;
    SuiteFn unlitWorld_ = nullptr;
    SuiteFn present_ = nullptr;
};

/// The engine's suites and the host's stage table.
LuaPipelineStages engineLuaPipelineStages();

/// Installs `IRPipeline`. Requires `bindLuaDrivenEcs()`.
void bindLuaPipelineSuites(
    LuaScript &script, const LuaPipelineStages &stages = engineLuaPipelineStages()
);

/// Installs `IRCapture`. @p shots must outlive the script state.
void bindLuaCapture(LuaScript &script, LuaCaptureShots &shots);

/// Binds `C_LocalTransform`, `C_WorldTransform`, `C_VoxelSetNew` and
/// `C_Velocity3D`, makes each attachable through `IREntity.addLuaComponent`,
/// and installs `IREntity.createVoxelEntity(localTransform, voxelSet)`.
/// Requires `bindLuaDrivenEcs()` and `registerStandardBindings()`.
///
/// Attach overrides are the component's field names without the trailing
/// underscore: `translation` / `rotation` / `scale`, `velocity`, and for
/// `C_VoxelSetNew` a required `size` plus `color` and `anchor`. An unknown key
/// raises. `IREntity.deferredCreate` starts from an entity with no transforms,
/// so one that draws lists both.
void registerLuaCreationComponentPack(LuaScript &script);

/// Every binding a hosted script sees, including IRCanvas, then @p codegen's
/// components, default mode and systems, in the order `engine/script/CLAUDE.md`
/// requires.
void registerLuaCreationBindings(
    LuaScript &script, LuaCaptureShots &shots, const LuaCreationCodegen &codegen = {}
);

/// Runs a creation: init with `config.lua`, bindings, `main.lua`, capture
/// wiring, game loop. Returns the process exit status; an error in `main.lua`
/// fails the run.
int runLuaCreation(int argc, char **argv, const LuaCreationCodegen &codegen = {});

} // namespace IRScript

#endif /* LUA_CREATION_HOST_H */
