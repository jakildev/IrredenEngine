#include <irreden/ir_engine.hpp>
#include <irreden/ir_video.hpp>
#include "lua_bindings.hpp"

// COMPONENTS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/update/components/component_goto_easing_3d.hpp>
#include <irreden/audio/components/component_midi_note.hpp>

// SYSTEMS
#include <irreden/common/systems/system_modifier_decay.hpp>
#include <irreden/update/systems/system_velocity.hpp>
#include <irreden/update/systems/system_goto_3d.hpp>
#include <irreden/update/systems/system_lifetime.hpp>
#include <irreden/update/systems/system_periodic_idle.hpp>
#include <irreden/update/systems/system_periodic_idle_position_offset.hpp>
#include <irreden/audio/systems/system_periodic_idle_midi_trigger.hpp>
#include <irreden/audio/systems/system_midi_sequence_out.hpp>
#include <irreden/audio/systems/system_audio_midi_message_out.hpp>

#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/systems/system_trixel_to_trixel.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/systems/system_debug_overlay.hpp>
#include <irreden/render/systems/system_debug_culling_minimap.hpp>
#include <irreden/render/systems/system_perf_stats_overlay.hpp>
#include <irreden/render/systems/system_screen_text.hpp>

// Input + prefab command bindings live in commands.lua via the
// IRCommand / IRInput Lua surface; see docs/design/lua-input-commands.md.

namespace {

constexpr IRVideo::AutoScreenshotShot kDefaultView{1.0f, vec2(0.0f, 0.0f), 0.0f, "default_view"};
constexpr IRVideo::AutoScreenshotShot kShots[] = {kDefaultView};

} // namespace

void initSystems();
void initEntities();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: default");

    IRDefaultCreation::registerLuaBindings();
    IREngine::init(argc, argv);
    initSystems();
    // IRCommand.registerSuite binds the settings menu's key but registers no row.
    IRPrefab::Text::registerTextScaleSetting();
    IREngine::runScript("commands.lua");
    IREngine::runScript("main.lua");
    IRPrefab::Presentation::applyDefaultView(kDefaultView);
    IREngine::gameLoop();

    return 0;
}

void initSystems() {
    IRRender::setCullingMinimapEnabled(false);
    IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());

    std::list<IRSystem::SystemId> updatePipeline = {
        IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
        IRSystem::createSystem<IRSystem::PERIODIC_IDLE>(),
        IRSystem::createSystem<IRSystem::MODIFIER_DECAY>(),
        IRSystem::createSystem<IRSystem::PERIODIC_IDLE_POSITION_OFFSET>(),
        IRSystem::createSystem<IRSystem::PERIODIC_IDLE_MIDI_TRIGGER>(),
        IRSystem::createSystem<IRSystem::MIDI_SEQUENCE_OUT>(),
        IRSystem::createSystem<IRSystem::OUTPUT_MIDI_MESSAGE_OUT>(),
        IRSystem::createSystem<IRSystem::GOTO_3D>(),
    };
    updatePipeline.splice(
        updatePipeline.end(),
        IRPrefab::Pipeline::voxelUpdate(
            {.omit_ = {
                 IRSystem::LOD_UPDATE,
                 IRSystem::REBUILD_GRID_VOXELS,
                 IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
             }}
        )
    );
    updatePipeline.push_back(IRSystem::createSystem<IRSystem::LIFETIME>());
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    auto renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::unlitWorld(
            {.with_ = {IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>()}}
        )
    );
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::PERF_STATS_OVERLAY>());
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
    // The minimap is created between the tail's stages, so the tail comes from
    // two calls.
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.omit_ = {IRSystem::FRAMEBUFFER_TO_SCREEN, IRSystem::GUI_CANVAS_TO_SCREEN}}
        )
    );
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::DEBUG_CULLING_MINIMAP>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.with_ =
                 {IRPrefab::Pipeline::stage<IRSystem::DEBUG_OVERLAY>(),
                  IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()},
             .omit_ = {IRSystem::TRIXEL_TO_FRAMEBUFFER}}
        )
    );
    IREngine::appendCaptureSystems(renderPipeline, kShots);
    IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}
