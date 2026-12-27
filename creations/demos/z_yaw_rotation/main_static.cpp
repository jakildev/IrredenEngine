#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/render/camera.hpp>

// COMPONENTS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
// SYSTEMS
#include <irreden/render/systems/system_auto_yaw_rotate.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>

// COMMAND SUITES
#include <irreden/common/command_suite_capture.hpp>
#include <irreden/render/camera_controls.hpp>

#include <irreden/render/presentation.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>

#include "common.hpp"

using namespace IRComponents;

namespace {

constexpr IRVideo::AutoScreenshotShot kDefaultView{2.0f, vec2(0, 0), 0.0f, "default_view"};

struct Rotation {
    float degreesPerSecond_ = 30.0f;
    bool paused_ = false;

    float radiansPerFrame() const {
        return paused_ ? 0.0f : IRMath::radians(degreesPerSecond_) / IRConstants::kFPS;
    }
};

constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "zoom1_yaw0"},
    {2.0f, vec2(0, 0), 0.0f, "zoom2_yaw0"},
    kDefaultView,
};

} // namespace

IRSystem::SystemId initSystems(const Rotation &rotation);
void initCommands(Rotation &rotation, IRSystem::SystemId yawSystem);
void initEntities();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: z_yaw_rotation/static");
    IREngine::init(argc, argv);
    Rotation rotation;
    const auto yawSystem = initSystems(rotation);
    initCommands(rotation, yawSystem);
    initEntities();
    IRPrefab::Presentation::applyDefaultView(kDefaultView);
    IREngine::gameLoop();
    return 0;
}

IRSystem::SystemId initSystems(const Rotation &rotation) {
    IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());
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
    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    const auto yawSystem =
        IRSystem::createSystem<IRSystem::AUTO_YAW_ROTATE>(rotation.radiansPerFrame());
    renderPipeline.push_front(yawSystem);
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::unlitWorld(
            {.with_ = {IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>()}}
        )
    );
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({.with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()}})
    );

    IRVideo::appendAutoScreenshotIfRequested(
        renderPipeline,
        IREngine::args().autoScreenshotWarmupFrames(),
        kShots
    );

    IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
    return yawSystem;
}

void initCommands(Rotation &rotation, IRSystem::SystemId yawSystem) {
    const auto updateRate = [&rotation, yawSystem]() {
        auto *params =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::AUTO_YAW_ROTATE>>(yawSystem);
        params->radiansPerFrame_ = rotation.radiansPerFrame();
    };
    IRCommand::createCommand(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kKeyButtonR,
        [&rotation, updateRate]() {
            rotation.paused_ = !rotation.paused_;
            updateRate();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "PAUSE ROTATION",
        "Pause or resume the automatic turn"
    );
    IRPrefab::Settings::registerFloat(
        "Rotation speed",
        0.0f,
        90.0f,
        [&rotation]() { return rotation.degreesPerSecond_; },
        [&rotation, updateRate](float speed) {
            rotation.degreesPerSecond_ = speed;
            updateRate();
        },
        "How fast the view turns, in degrees per second"
    );
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands();
}

void initEntities() {
    // Four shapes in a ring: alternating SDF / voxel-pool, two of each.
    // Arranged at cardinal iso-world positions so all four are visible from the
    // default camera angle. Z-yaw rotation sweeps them around the center.
    constexpr float kRingRadius = 10.0f;

    // North-west: SDF sphere
    const EntityId sphere = IREntity::createEntity(
        C_LocalTransform{vec3(-kRingRadius, 0.0f, 0.0f)},
        C_ShapeDescriptor{IRRender::ShapeType::SPHERE, vec4(4, 4, 4, 0), Color{220, 140, 80, 255}}
    );
    IRPrefab::HoverHelp::set(sphere, "Sphere drawn as a signed-distance shape.");

    // North-east: voxel-pool cube
    {
        ivec3 half{3, 3, 3};
        ivec3 size = half * 2 + ivec3(1);
        const EntityId cube = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, -kRingRadius, 0.0f)},
            C_VoxelSetNew{size, Color{100, 200, 220, 255}, true}
        );
        IRPrefab::HoverHelp::set(cube, "Cube built from voxels.");
        IRPrefab::HoverHelp::setProbeTarget(cube);
    }

    // South-east: SDF box
    const EntityId box = IREntity::createEntity(
        C_LocalTransform{vec3(kRingRadius, 0.0f, 0.0f)},
        C_ShapeDescriptor{IRRender::ShapeType::BOX, vec4(6, 6, 6, 0), Color{100, 220, 140, 255}}
    );
    IRPrefab::HoverHelp::set(box, "Box drawn as a signed-distance shape.");

    // South-west: voxel-pool sphere
    {
        constexpr float kSphereRadius = 4.0f;
        ivec3 half{
            static_cast<int>(kSphereRadius) + 1,
            static_cast<int>(kSphereRadius) + 1,
            static_cast<int>(kSphereRadius) + 1
        };
        ivec3 size = half * 2 + ivec3(1);
        EntityId e = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, kRingRadius, 0.0f)},
            C_VoxelSetNew{size, Color{180, 100, 220, 255}, true}
        );
        auto &vs = IREntity::getComponent<C_VoxelSetNew>(e);
        carveSphere(vs, kSphereRadius);
        IRPrefab::HoverHelp::set(e, "Sphere carved from voxels.");
    }

    EntityId mainCanvas = IRRender::getActiveCanvasEntity();
    IREntity::setComponent(mainCanvas, C_TrixelCanvasRenderBehavior{});
}
