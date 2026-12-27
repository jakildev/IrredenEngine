// collision_overlap_demo — visible Lua overlap callbacks and collision response.
//
// `--response-stress` runs `response_stress.lua` instead: 2000 collider-only
// bodies under COLLISION_RESPONSE drop onto 40 static boxes and a floor plane.
// A profile run prints `RESPONSE_STRESS bodies=<b> solids=<s> resting=<n>` on
// its final render frame in the stress scene; the per-system rows land in
// save_files/profile_report.txt.
//
// `--scale-stress` runs `scale_stress.lua`: the collider scaling scene of
// scale_stress.cpp, read by scripts/perf/collider_controls.py.
//
// `--config-preset configs/explainer.lua` selects the Lua overlap scene.

#include <irreden/ir_engine.hpp>
#include <irreden/ir_video.hpp>

#include <irreden/common/command_suite_capture.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/render/components/component_name.hpp>
#include <irreden/script/lua_bindings_default.hpp>

// Prefab systems composed into the pipelines (visible so System<N>::create()
// can instantiate at the registerPrefabSystems<> call site).
#include <irreden/update/systems/system_acceleration.hpp>
#include <irreden/update/systems/system_collision_response.hpp>
#include <irreden/update/systems/system_velocity.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_dispatch_lua_overlap.hpp>
#include <irreden/world/systems/system_assign_cadence_class.hpp>
#include <irreden/world/systems/system_propagate_chunk_membership.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>

#include "playground_scene.hpp"
#include "scale_stress.hpp"
#include "transform_stage.hpp"
#include "voxel_recolor.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <list>
#include <optional>

namespace IRComponents {

struct C_CollisionDemoBounds {
    float minX_;
    float maxX_;
};

struct C_CollisionDemoAppearance {
    Color normal_;
    Color overlap_;
    bool active_ = false;
    bool applied_ = false;
};

} // namespace IRComponents

namespace {

constexpr IRVideo::AutoScreenshotShot kDefaultShots[] = {
    {4.0f, vec2(0, 0), 0.0f, "overlap_active"},
    {4.0f, vec2(0, 0), 0.0f, "overlap_clear"},
};

constexpr int kDefaultSettleFrames = 40;

constexpr IRVideo::AutoScreenshotShot kStressShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "collision_overlap_demo"},
};

constexpr int kStressBodiesX = 50;
constexpr int kStressBodiesY = 40;
constexpr int kStressBoxesX = 8;
constexpr int kStressBoxesY = 5;
constexpr float kStressFloorZ = 0.0f;
// Rest needs gravity * dt < restSpeed_: 60 * (1/60) = 1 < 2.
constexpr float kStressGravity = 60.0f;

int g_autoProfileCount = 0;
bool g_responseStress = false;

void registerArgs() {
    IRArgs::Parser &args = IREngine::args();
    args.flag(
        "--response-stress",
        "Run the COLLISION_RESPONSE stress scene (2000 bodies, 40 boxes) instead of main.lua"
    );
}

// Static boxes resting on the floor plane (+z is down), in an 8 x 5 grid.
void spawnStressBoxes() {
    using namespace IRComponents;
    for (int bx = 0; bx < kStressBoxesX; ++bx) {
        for (int by = 0; by < kStressBoxesY; ++by) {
            IREntity::createEntity(
                C_LocalTransform{
                    vec3(-28.0f + 8.0f * bx, -16.0f + 8.0f * by, kStressFloorZ - 1.0f)
                },
                C_ColliderIso3DAABB{vec3(2.0f, 2.0f, 1.0f)},
                C_CollisionLayer{COLLISION_LAYER_DEFAULT, 0u, true}
            );
        }
    }
}

// Single-voxel bodies over the boxes at staggered heights, with a
// deterministic spread of restitution, friction and sideways drift.
void spawnStressBodies() {
    using namespace IRComponents;
    for (int ix = 0; ix < kStressBodiesX; ++ix) {
        for (int iy = 0; iy < kStressBodiesY; ++iy) {
            const int n = ix * kStressBodiesY + iy;
            IREntity::createEntity(
                C_LocalTransform{
                    vec3(-30.6f + 1.25f * ix, -24.4f + 1.25f * iy, -6.0f - 0.5f * (n % 8))
                },
                C_Velocity3D{0.5f * static_cast<float>((n % 5) - 2), 0.0f, 0.0f},
                C_Acceleration3D{0.0f, 0.0f, kStressGravity},
                C_ColliderIso3DAABB{vec3(0.5f)},
                C_CollisionLayer{COLLISION_LAYER_PARTICLE, COLLISION_LAYER_DEFAULT, true},
                C_CollisionResponse{
                    0.2f + 0.1f * static_cast<float>(n % 4),
                    0.1f + 0.1f * static_cast<float>(n % 3),
                    true,
                    kStressFloorZ
                }
            );
        }
    }
}

void printResponseStressSummary() {
    int bodies = 0;
    int resting = 0;
    IREntity::forEachComponent<IRComponents::C_CollisionResponse>(
        [&](const IRComponents::C_CollisionResponse &response) {
            ++bodies;
            resting += response.resting_ ? 1 : 0;
        }
    );
    const auto *response =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(
            IRSystem::findSystem(IRSystem::COLLISION_RESPONSE)
        );
    std::printf(
        "RESPONSE_STRESS bodies=%d solids=%zu resting=%d\n",
        bodies,
        response->solidCount(),
        resting
    );
    std::fflush(stdout);
}

IRSystem::SystemId createResponseStressSummaryObserver(int profileFrames) {
    return IRSystem::createFrameSystem("ResponseStressSummary", [profileFrames]() {
        if (++g_autoProfileCount == profileFrames) {
            printResponseStressSummary();
        }
    });
}

void registerLuaBindings() {
    IREngine::registerLuaBindings([](IRScript::LuaScript &script) {
        using namespace IRComponents;

        // Wire IRCollision + IRSystem/IRComponent/IRTime/... onto the state.
        script.bindLuaDrivenEcs();

        IRScript::registerStandardBindings(script);

        script.lua()["IREntity"]["spawnVisibleCollidable"] = [](vec3 position,
                                                                ivec3 size,
                                                                std::uint32_t layer,
                                                                std::uint32_t collidesWith,
                                                                bool solid,
                                                                vec3 velocity,
                                                                Color color) {
            return IREntity::createEntity(
                C_Name{"Collision body"},
                C_LocalTransform{position},
                C_ColliderIso3DAABB{vec3(size) * 0.5f},
                C_CollisionLayer{layer, collidesWith, solid},
                C_ContactEvent{},
                C_Velocity3D{velocity},
                C_VoxelSetNew{size, color, EntityAnchor::CENTER}
            );
        };

        script.lua()["IREntity"]["spawnVisibleResponseBody"] = [](vec3 position,
                                                                  ivec3 size,
                                                                  std::uint32_t layer,
                                                                  std::uint32_t collidesWith,
                                                                  vec3 velocity,
                                                                  Color color,
                                                                  float restitution) {
            return IREntity::createEntity(
                C_Name{"Response body"},
                C_LocalTransform{position},
                C_ColliderIso3DAABB{vec3(size) * 0.5f},
                C_CollisionLayer{layer, collidesWith, true},
                C_ContactEvent{},
                C_Velocity3D{velocity},
                C_CollisionResponse{restitution, 0.0f, false},
                C_VoxelSetNew{size, color, EntityAnchor::CENTER}
            );
        };

        script.lua()["IREntity"]["spawnVisibleBoundedMover"] = [](vec3 position,
                                                                  ivec3 size,
                                                                  std::uint32_t layer,
                                                                  std::uint32_t collidesWith,
                                                                  vec3 velocity,
                                                                  Color normalColor,
                                                                  Color overlapColor,
                                                                  float minX,
                                                                  float maxX) {
            return IREntity::createEntity(
                C_Name{"Overlap mover"},
                C_LocalTransform{position},
                C_ColliderIso3DAABB{vec3(size) * 0.5f},
                C_CollisionLayer{layer, collidesWith, true},
                C_ContactEvent{},
                C_Velocity3D{velocity},
                C_VoxelSetNew{size, normalColor, EntityAnchor::CENTER},
                C_CollisionDemoBounds{minX, maxX},
                C_CollisionDemoAppearance{normalColor, overlapColor}
            );
        };

        script.lua()["IREntity"]["spawnVisibleBody"] = [](vec3 position, ivec3 size, Color color) {
            return IREntity::createEntity(
                C_Name{"Arena body"},
                C_LocalTransform{position},
                C_VoxelSetNew{size, color, EntityAnchor::CENTER}
            );
        };

        script.lua()["IREntity"]["setOverlapActive"] = [](IREntity::EntityId entity, bool active) {
            IREntity::getComponent<C_CollisionDemoAppearance>(entity).active_ = active;
        };

        script.lua()["IREntity"]["spawnResponseStress"] = []() {
            spawnStressBoxes();
            spawnStressBodies();
        };

        sol::table scaleStress = script.lua().create_table();
        scaleStress["spawn"] = &ScaleStress::spawn;
        scaleStress["responseMode"] = &ScaleStress::responseMode;
        scaleStress["sleepMode"] = &ScaleStress::sleepMode;
        scaleStress["startSystem"] = &ScaleStress::startSystem;
        scaleStress["summarySystem"] = &ScaleStress::summarySystem;
        scaleStress["classedMode"] = &ScaleStress::classedMode;
        scaleStress["assignStartSystem"] = &ScaleStress::assignStartSystem;
        scaleStress["assignEndSystem"] = &ScaleStress::assignEndSystem;
        script.lua()["IRScaleStress"] = scaleStress;

        if (ScaleStress::requested() || IREngine::args().getFlag("--response-stress")) {
            script.registerPrefabSystems<
                IRSystem::ACCELERATION_3D,
                IRSystem::VELOCITY_3D,
                IRSystem::PROPAGATE_TRANSFORM,
                IRSystem::BUILD_COLLIDER_INDEX,
                IRSystem::COLLISION_NOTE_PLATFORM,
                IRSystem::DISPATCH_LUA_OVERLAP,
                IRSystem::COLLISION_RESPONSE,
                IRSystem::PROPAGATE_CHUNK_MEMBERSHIP,
                IRSystem::ASSIGN_CADENCE_CLASS,
                IRSystem::TRIXEL_TO_FRAMEBUFFER,
                IRSystem::FRAMEBUFFER_TO_SCREEN,
                IRSystem::GUI_CANVAS_TO_SCREEN>();
        } else {
            script.registerPrefabSystem<IRSystem::DISPATCH_LUA_OVERLAP>();
        }
    });
}

void registerDefaultUpdatePipeline() {
    std::list<IRSystem::SystemId> updatePipeline = {
        IRSystem::createSystem<
            IRComponents::C_LocalTransform,
            IRComponents::C_Velocity3D,
            IRComponents::C_CollisionDemoBounds>(
            "CollisionDemoBounds",
            [](IRComponents::C_LocalTransform &transform,
               IRComponents::C_Velocity3D &velocity,
               const IRComponents::C_CollisionDemoBounds &bounds) {
                if ((transform.translation_.x <= bounds.minX_ && velocity.velocity_.x < 0.0f) ||
                    (transform.translation_.x >= bounds.maxX_ && velocity.velocity_.x > 0.0f)) {
                    velocity.velocity_.x = -velocity.velocity_.x;
                }
            }
        ),
        IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
    };
    updatePipeline.splice(updatePipeline.end(), CollisionDemo::transformStage());
    updatePipeline.push_back(IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>());
    updatePipeline.push_back(IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>());
    updatePipeline.push_back(IRSystem::findSystem(IRSystem::DISPATCH_LUA_OVERLAP));
    updatePipeline.push_back(
        IRSystem::
            createSystem<IRComponents::C_VoxelSetNew, IRComponents::C_CollisionDemoAppearance>(
                "CollisionDemoAppearance",
                [](IRComponents::C_VoxelSetNew &voxelSet,
                   IRComponents::C_CollisionDemoAppearance &appearance) {
                    if (appearance.applied_ == appearance.active_) {
                        return;
                    }
                    const Color color =
                        appearance.active_ ? appearance.overlap_ : appearance.normal_;
                    CollisionDemo::recolorOccupied(voxelSet, color);
                    appearance.applied_ = appearance.active_;
                }
            )
    );
    updatePipeline.splice(
        updatePipeline.end(),
        IRPrefab::Pipeline::voxelUpdate({.omit_ = {IRSystem::PROPAGATE_TRANSFORM}})
    );
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);
}

template <std::size_t N>
void registerRenderPipeline(
    int autoWarmupFrames, int settleFrames, const IRVideo::AutoScreenshotShot (&shots)[N]
) {
    using namespace IRPrefab;
    std::list<IRSystem::SystemId> renderPipeline = Camera::standardControlSystems();
    renderPipeline.splice(renderPipeline.end(), Pipeline::worldRender());
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), Presentation::renderSystems());
    renderPipeline.splice(
        renderPipeline.end(),
        Pipeline::present({.with_ = {Pipeline::stage<IRSystem::SCREEN_TEXT>()}})
    );
    IRVideo::appendAutoScreenshotIfRequested(renderPipeline, autoWarmupFrames, shots, settleFrames);
    Presentation::appendProbeIfRequested(renderPipeline);
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void registerPresentation() {
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands();
    IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());
}

} // namespace

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: collision_overlap_demo");

    int autoWarmupFrames = 0;
    registerArgs();
    ScaleStress::registerArgs();
    registerLuaBindings();
    IREngine::init(argc, argv, "config.lua");
    const IRArgs::Parser &args = IREngine::args();
    if (ScaleStress::maintenanceRequested()) {
        ScaleStress::runMaintenanceProbe();
        IRWindow::closeWindow();
        IREngine::gameLoop();
        return 0;
    }
    autoWarmupFrames = args.autoScreenshotWarmupFrames();
    g_responseStress = args.getFlag("--response-stress");
    const bool scaleStress = ScaleStress::requested();
    bool relaunchRequested = false;
    const std::optional<Playground::Config> playground =
        scaleStress || g_responseStress ? std::nullopt
                                        : Playground::readPreset(args.configPreset());
    if (playground) {
        IRCommand::createCommand(
            IRInput::KEY_MOUSE,
            IRInput::PRESSED,
            IRInput::kKeyButtonSpace,
            [&relaunchRequested]() { relaunchRequested = true; },
            IRInput::kModifierNone,
            IRInput::kModifierNone,
            "RELAUNCH BODIES",
            "Throw every body into the air again"
        );
        registerPresentation();
        Playground::spawn();
        IRSystem::registerPipeline(
            IRTime::Events::UPDATE,
            Playground::createUpdatePipeline(*playground, relaunchRequested)
        );
        registerRenderPipeline(autoWarmupFrames, Playground::kShotSettleFrames, Playground::kShots);
    } else if (scaleStress || g_responseStress) {
        IREngine::runScript(scaleStress ? "scale_stress.lua" : "response_stress.lua");
    } else {
        registerPresentation();
        IREngine::runScript("main.lua");
        registerDefaultUpdatePipeline();
        registerRenderPipeline(autoWarmupFrames, kDefaultSettleFrames, kDefaultShots);
    }

    const int autoProfileFrames = args.autoProfileFrames();
    if (g_responseStress && autoProfileFrames > 0) {
        IRSystem::appendToPipeline(
            IRTime::Events::RENDER,
            createResponseStressSummaryObserver(autoProfileFrames)
        );
    }

    if ((scaleStress || g_responseStress) && autoWarmupFrames > 0) {
        // The RENDER pipeline was already registered by the Lua-composed
        // scripts above, so this appends post-hoc via appendToPipeline rather
        // than pushing into a not-yet-registered pipeline vector — the
        // one-table-vector shape appendAutoScreenshotIfRequested assumes
        // doesn't apply here (engine/video/CLAUDE.md "Auto-screenshot
        // helper").
        IRVideo::AutoScreenshotConfig cfg{};
        cfg.warmupFrames_ = autoWarmupFrames;
        cfg.settleFrames_ = 3;
        IRVideo::setAutoScreenshotShots(cfg, kStressShots);
        IRSystem::appendToPipeline(
            IRTime::Events::RENDER,
            IRVideo::createAutoScreenshotSystem(cfg)
        );
    }

    IREngine::gameLoop();
    return 0;
}
