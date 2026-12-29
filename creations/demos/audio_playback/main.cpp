// audio_playback demo — the IRAudio file-playback substrate (sounds, music,
// buses, fades) driven from Lua. The C++ side composes the pipelines and
// spawns one voxel cube; `scripts/audio_demo.lua` does all the audio work and
// builds the three actions, the panel and the bus-level settings rows.

#include <irreden/ir_command.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/ir_video.hpp>

#include <irreden/common/command_suite_capture.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <irreden/render/camera_controls.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_widget_lua_dispatch.hpp>

#include <list>

namespace {

constexpr IRVideo::AutoScreenshotShot kDefaultView{4.0f, vec2(0, 0), 0.0f, "default_view"};
constexpr IRVideo::AutoScreenshotShot kShots[] = {kDefaultView};

void initSystems() {
    IRSystem::registerPipeline(
        IRTime::Events::UPDATE,
        IRPrefab::Pipeline::voxelUpdate(
            {.omit_ = {
                 IRSystem::LOD_UPDATE,
                 IRSystem::REBUILD_GRID_VOXELS,
                 IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
             }}
        )
    );

    std::list<IRSystem::SystemId> inputPipeline = IRPrefab::Presentation::inputSystems();
    inputPipeline.push_back(IRSystem::System<IRSystem::WIDGET_LUA_DISPATCH>::create());
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::unlitWorld());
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
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands();
}

void initEntities() {
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{ivec3(8, 8, 8), Color{120, 180, 220, 255}}
    );
}

} // namespace

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: audio_playback");

    IREngine::registerLuaBindings([](IRScript::LuaScript &script) {
        script.bindLuaDrivenEcs();
        script.bindLuaCommands();
        script.bindLuaSettings();
    });

    IREngine::init(argc, argv, "config.lua");
    initSystems();
    initCommands();
    initEntities();
    IRPrefab::Presentation::applyDefaultView(kDefaultView);
    IREngine::runScript("audio_demo.lua");

    IREngine::gameLoop();
    return 0;
}
