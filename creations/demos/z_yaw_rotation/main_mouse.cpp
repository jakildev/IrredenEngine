#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/camera_gesture.hpp>
#include <irreden/render/settings_menu_state.hpp>

// COMPONENTS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/render/components/component_light_source.hpp>

// SYSTEMS
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>

// COMMAND SUITES
#include <irreden/common/command_suite_capture.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>

#include <irreden/render/presentation.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>

#include "common.hpp"

using namespace IRComponents;

namespace {

constexpr IRVideo::AutoScreenshotShot kDefaultView{2.0f, vec2(0, 0), 0.0f, "default_view"};
constexpr IRVideo::AutoScreenshotShot kShots[] = {kDefaultView};

// Frames the sun-flash effect lasts on entity click.
constexpr int kClickFlashDuration = 45;

// Sun directions: normal and during click flash.
constexpr vec3 kSunDirNormal{0.35f, 0.85f, -0.4f};
constexpr vec3 kSunDirFlash{-0.6f, 0.2f, -0.8f};

struct MouseYaw {
    float radiansPerPixel_ = 0.004f;
    float previousMouseX_ = 0.0f;
    int flashFrames_ = 0;
    bool rotationActive_ = false;
    bool toggleRequested_ = false;
    bool flashRequested_ = false;
};

} // namespace

void initSystems(MouseYaw &yaw);
void initCommands(MouseYaw &yaw);
void initEntities();

int main(int argc, char **argv) {
    IREngine::init(argc, argv);
    MouseYaw yaw;
    initSystems(yaw);
    initCommands(yaw);
    initEntities();
    IRPrefab::Presentation::applyDefaultView(kDefaultView);
    IRRender::setHoveredTrixelVisible(true);
    IREngine::gameLoop();
    return 0;
}

void initSystems(MouseYaw &yaw) {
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
    const auto mouseYawSystem = IRSystem::createFrameSystem("MouseYawRotate", [&yaw]() {
        const float mouseX = IRInput::getMousePositionScreen().x;
        if (yaw.toggleRequested_) {
            yaw.rotationActive_ = !yaw.rotationActive_;
            yaw.toggleRequested_ = false;
        } else if (yaw.rotationActive_) {
            IRPrefab::Camera::rotateYaw((mouseX - yaw.previousMouseX_) * yaw.radiansPerPixel_);
        }
        yaw.previousMouseX_ = mouseX;

        if (yaw.flashRequested_) {
            yaw.flashRequested_ = false;
            if (IRRender::getEntityIdAtMouseTrixel() != IREntity::kNullEntity) {
                yaw.flashFrames_ = kClickFlashDuration;
            }
        }
        if (yaw.flashFrames_ > 0) {
            --yaw.flashFrames_;
            IRRender::setSunDirection(kSunDirFlash);
        } else {
            IRRender::setSunDirection(kSunDirNormal);
        }
    });

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.push_front(mouseYawSystem);
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::worldRender({IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>()})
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
}

void initCommands(MouseYaw &yaw) {
    IRCommand::createCommand(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kKeyButtonR,
        [&yaw]() { yaw.toggleRequested_ = true; },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "TOGGLE MOUSE YAW",
        "Turn the view with sideways mouse movement"
    );
    IRCommand::createCommand(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kMouseButtonLeft,
        [&yaw]() {
            const auto gesture = IRPrefab::Camera::gestureInput();
            if (IRPrefab::SettingsMenu::isOpen() || gesture.space_ || gesture.alt_) {
                return;
            }
            yaw.flashRequested_ = true;
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "FLASH PICKED SHAPE",
        "Flash the sun when a shape is under the cursor"
    );
    IRPrefab::Settings::registerFloat(
        "Mouse sensitivity",
        0.001f,
        0.02f,
        [&yaw]() { return yaw.radiansPerPixel_; },
        [&yaw](float sensitivity) { yaw.radiansPerPixel_ = sensitivity; },
        "How far the view turns per pixel of mouse movement"
    );
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands();
}

void initEntities() {
    constexpr float kRingRadius = 10.0f;

    // North-west: SDF sphere (clickable — entity-id readback targets SDF canvases)
    const EntityId sphere = IREntity::createEntity(
        C_LocalTransform{vec3(-kRingRadius, 0.0f, 0.0f)},
        C_ShapeDescriptor{IRRender::ShapeType::SPHERE, vec4(4, 4, 4, 0), Color{220, 140, 80, 255}}
    );
    IRPrefab::HoverHelp::set(sphere, "Sphere drawn as a signed-distance shape.");

    // North-east: voxel-pool cube (per-voxel pick proves trixel readback works)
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

    // Point light between the shapes so lighting shows depth on all four.
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, -4.0f)},
        C_LightSource{
            LightType::EMISSIVE,
            Color{200, 220, 255, 255},
            1.5f,
            static_cast<uint8_t>(20)
        }
    );

    IRRender::setSunDirection(kSunDirNormal);
}
