#include "lua_bindings.hpp"
#include "sprite_hit_boxes.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>

#include <list>

// SYSTEMS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/input/systems/system_hitbox_mouse_test.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_sprites_to_screen.hpp>
#include <irreden/render/systems/system_sprite_animation_advance.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>

// COMMANDS
#include <irreden/common/command_suite_capture.hpp>

using namespace IRMath;

namespace {

constexpr IRVideo::AutoScreenshotShot kDefaultView{2.0f, vec2(0.0f, 0.0f), 0.0f, "default_view"};

constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {1.0f, vec2(0.0f, 0.0f), 0.0f, "layout_zoom1"},
    {2.0f, vec2(0.0f, 0.0f), 0.0f, "layout_zoom2"},
    {2.0f, vec2(20.0f, 30.0f), 0.0f, "panned"},
    {2.0f, vec2(0.0f), kHalfPi, "quarter_turn"},
    kDefaultView,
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
    IRSpriteDemoCreation::attachSpriteHitBoxes();
    IRPrefab::Presentation::applyDefaultView(kDefaultView);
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

    std::list<IRSystem::SystemId> inputPipeline = {
        IRSpriteDemoCreation::createSpriteHitBoxPlacementSystem(),
        IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST>(),
        IRSystem::createSystem<IRSystem::ENTITY_HOVER_DETECT>(),
    };
    inputPipeline.splice(inputPipeline.end(), IRPrefab::Presentation::inputSystems());
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::unlitWorld());
    // TEXT_TO_TRIXEL owns the text resources the presentation overlays batch into.
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.with_ = {
                 IRPrefab::Pipeline::stage<IRSystem::SPRITE_TO_SCREEN>(),
                 IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>(),
             }}
        )
    );

    IRVideo::appendAutoScreenshotIfRequested(renderPipeline, g_autoWarmupFrames, kShots);
    IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands();
}

void initEntities() {
    const IREntity::EntityId marker = IREntity::createEntity(
        C_LocalTransform{vec3{-4.0f, 0.0f, 2.0f}},
        C_VoxelSetNew{ivec3{1, 1, 1}, Color{255, 0, 255, 255}, false}
    );
    IRPrefab::HoverHelp::set(marker, "Marker voxel: it shares the anchor sprite's world position.");
}
