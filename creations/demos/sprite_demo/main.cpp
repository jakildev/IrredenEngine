#include "lua_bindings.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>

#include <list>

// SYSTEMS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/systems/system_sprites_to_screen.hpp>
#include <irreden/render/systems/system_sprite_animation_advance.hpp>

// COMMANDS
#include <irreden/common/command_suite_capture.hpp>

#include <cstring>

using namespace IRMath;

namespace {

constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {1.0f, vec2(0.0f, 0.0f), 0.0f, "layout_zoom1"},
    {2.0f, vec2(0.0f, 0.0f), 0.0f, "layout_zoom2"},
};

int g_autoWarmupFrames = 0;

} // namespace

void initSystems();
void initCommands();
void initEntities();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: sprite_demo");
    IRSpriteDemoCreation::registerLuaBindings();
    IREngine::init(argc, argv);
    g_autoWarmupFrames = IREngine::args().autoScreenshotWarmupFrames();
    initSystems();
    initCommands();
    initEntities();
    IREngine::runScript("main.lua");
    IREngine::gameLoop();

    return 0;
}

void initSystems() {
    std::list<IRSystem::SystemId> updatePipeline = {
        IRSystem::createSystem<IRSystem::SPRITE_ANIMATION_ADVANCE>(),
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
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>(),
        }
    );
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.with_ = {IRPrefab::Pipeline::stage<IRSystem::SPRITE_TO_SCREEN>()}}
        )
    );

    IRVideo::appendAutoScreenshotIfRequested(renderPipeline, g_autoWarmupFrames, kShots);

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands();
    IRCommand::registerCaptureCommands();
}

void initEntities() {
    IREntity::createEntity(
        C_LocalTransform{vec3{0.0f, 0.0f, 2.0f}},
        C_VoxelSetNew{ivec3{1, 1, 1}, Color{255, 0, 255, 255}, false}
    );
}
