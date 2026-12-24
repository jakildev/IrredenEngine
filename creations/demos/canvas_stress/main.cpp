#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_script.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/ir_math.hpp>
#include "canvas_stress_args.hpp"
#include "canvas_stress_probes.hpp"
#include "canvas_stress_scene.hpp"
#include "canvas_stress_state.hpp"
#include <irreden/render/camera.hpp>
// Components
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/sun_record_pool.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>

// Systems
#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/input/systems/system_hitbox_mouse_test.hpp>
#include <irreden/render/systems/system_auto_yaw_rotate.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/cardinal_receiver_probe.hpp>
#include <irreden/render/sun_shadow_probe.hpp>
#include <irreden/render/systems/system_camera_scroll_zoom.hpp>
#include <irreden/render/systems/system_canvas_residency.hpp>
#include <irreden/render/systems/system_entity_canvas_to_framebuffer.hpp>
#include <irreden/render/systems/system_render_stateless_particles_to_trixel.hpp>
#include <irreden/render/systems/system_propagate_canvas_parts.hpp>
#include <irreden/render/systems/system_propagate_canvas_rotation.hpp>
#include <irreden/render/systems/system_resolve_per_axis_screen_depth.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_fog_to_trixel.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/update/components/component_angular_velocity.hpp>
#include <irreden/update/systems/system_angular_velocity_damped.hpp>
#include <irreden/update/systems/system_auto_spin_local_transform.hpp>
#include <irreden/update/systems/system_lifetime.hpp>
#include <irreden/update/systems/system_velocity.hpp>
#include <irreden/voxel/systems/system_rebuild_detached_voxels.hpp>
#include <irreden/voxel/systems/system_rebuild_grid_voxels.hpp>

// Prefab helpers
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/depth_probe.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/trixel_text.hpp>

// Command suites
#include <irreden/common/command_suite_capture.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// canvas_stress exercises the detached-canvas voxel path: many entities,
// each owning its own per-entity canvas + voxel pool, are composited over a
// main-canvas GRID grid by ENTITY_CANVAS_TO_FRAMEBUFFER. It is the permanent
// visual regression canary for detached canvases and inter-trixel rendering.
// The SO(3) canary cubes ride RotationMode::DETACHED_REVOXELIZE (the sole
// shipped detached SO(3) renderer); the orbit ring still spans
// all three rotation modes for a side-by-side of the techniques.
//
// The demo also serves as the rotation-visualization showcase:
// camera yaw auto-rotates by default, detached canvases spin continuously
// at per-entity rates around their assigned axes (full SO(3) bake), a
// small cluster of GRID-mode cubes re-rasterizes via REBUILD_GRID_VOXELS
// each frame, and the standard lighting pipeline (AO + sun + shadows)
// runs so face orientation is visually perceptible.
//
// Rotation-mode contract: every detached
// canvas — canary cubes, orbit ring, re-voxelize proof solids — is
// WORLD-PLACED by default (C_EntityCanvas::screenLocked_ = false): it
// depth-sorts against the SDF floor and world geometry, and the re-voxelize
// solids receive + cast world sun-shadow at their
// world pos. Plain-DETACHED orbiters depth-sort only (forward-scatter has no
// faithful world-pos recovery for lighting). Run with --screen-lock-detached
// to opt the whole demo back into fixed-depth overlays at the screen-locked
// canary layout, the regression canary for the screenLocked_ opt-out path.
// See render/CLAUDE.md "Rotation modes".

using namespace IRComponents;
using namespace IREntity;
using namespace IRMath;
using namespace CanvasStress;

namespace {

// 30 degrees per second, one revolution per 720 fixed capture frames.
constexpr float kYawDeltaPerFrame = IRMath::kPi / 360.0f;

// Distinct axis rates keep the full rotation from repeating during a capture.
// GRID sees only Z yaw. DETACHED picks up all three axes through PROPAGATE_CANVAS_ROTATION.
constexpr float kFullRotateYawPerFrame = IRMath::kPi / 540.0f; // ~3 rev / 1080 fr
constexpr float kFullRotatePitchPerFrame = IRMath::kPi / 720.0f;
constexpr float kFullRotatePitchYPerFrame =
    IRMath::kPi / 900.0f; // Y-axis; Z=yaw, X=pitch in ISO frame

constexpr float kImpulseZoom = 4.0f;

CanvasStressState g_state;

bool groupRequested(std::uint32_t group) {
    return CanvasStress::groupRequested(g_state, group);
}

// The composite-entity groups are OPT-IN only, like `compare`: none spawns in
// the default scene, so every existing manifest shot stays byte-identical.
// SO(3) detached-canvas regression suite.
//
// Five shots at varying camera yaw and zoom cover the five regression checks:
// smooth-deformation at cardinal yaw, off-snap discriminating at 45°, wide
// cross-host parity, GRID cross-check (GRID path unaffected by DETACHED
// changes), and a second cross-host parity angle at 30°.
//
// Identity fast-path (zero-rotation) is verified by running the demo with
// --no-spin (entities stay at quaternion identity): any regression in the
// identity shader path causes that separate run to diverge from its baseline.
constexpr IRVideo::AutoScreenshotShot kShots[] = {
    // (1) Primary: standard camera at yaw=0. Fails if SO(3) deform breaks.
    {1.0f, vec2(0, 0), 0.0f, "so3_smooth_sweep"},
    // (2) Discriminating: 45° camera yaw exposes per-voxel depth ordering on
    //     non-octahedral-snap poses (R^-1*(1,1,1) depth axis regression).
    {1.0f, vec2(0, 0), IRMath::kQuarterPi, "so3_offsnap_disc"},
    // (3) Wide parity: full-scene zoom-out for cross-host GL/Metal comparison.
    {0.65f, vec2(0, 0), 0.0f, "so3_wide_parity"},
    // (4) GRID cross-check: wider zoom reveals GRID-mode cubes on the ground.
    //     Validates the (1,1,1) depth path is untouched by DETACHED changes.
    {0.45f, vec2(0, 0), 0.0f, "so3_grid_cross"},
    // (5) Off-snap wide: 30° camera yaw + wide zoom; second cross-host angle.
    {0.65f, vec2(0, 0), IRMath::kPi / 6.0f, "so3_offsnap_wide"},
};

} // namespace

void initSystems();
void initCommands();

int main(int argc, char **argv) {
    registerArgs(g_state);
    IR_LOG_INFO("Starting creation: canvas_stress");
    IREngine::args().parse(argc, argv);
    if (IREngine::args().wasProvided("--profile-frames")) {
        if (IREngine::args().getInt("--profile-frames") <= 0) {
            IR_LOG_ERROR("--profile-frames requires a positive frame count");
            return 2;
        }
        for (const char *captureFlag :
             {"--auto-screenshot",
              "--auto-record",
              "--sweep-frames",
              "--sweep-yaw",
              "--sweep-pan"}) {
            if (IREngine::args().wasProvided(captureFlag)) {
                IR_LOG_ERROR("--profile-frames cannot be combined with {}", captureFlag);
                return 2;
            }
        }
    }
    // --only accepts the comma-separated group list in one token; a
    // repeated-flag form collapses to the last value under the single parse.
    if (IREngine::args().wasProvided("--only")) {
        const auto groups = parseSpawnGroups(IREngine::args().getString("--only"));
        if (!groups) {
            return 2;
        }
        g_state.settings_.onlyGroups_ |= *groups;
    }
    IREngine::init(argv[0]);
    applyArgs(g_state);
    g_state.autoWarmupFrames_ = IREngine::args().autoScreenshotWarmupFrames();
    g_state.autoRecordFrames_ = IREngine::args().autoRecordFrames();
    readConfig(g_state);
    std::unique_ptr<IRScript::LuaScript> modeSwitchScript;
    if (groupRequested(kGroupModeSwitch)) {
        modeSwitchScript = std::make_unique<IRScript::LuaScript>();
        modeSwitchScript->bindLuaDrivenEcs();
        g_state.settings_.modeSwitchScript_ = modeSwitchScript.get();
    }
    if (g_state.settings_.hoverCanarySession_) {
        g_state.settings_.onlyGroups_ = kGroupCanary;
        g_state.settings_.detachedCount_ = 1;
        g_state.settings_.autoRotate_ = false;
        g_state.settings_.autoRotateSetByCli_ = true;
        g_state.settings_.noSpin_ = true;
        g_state.settings_.initialZoom_ = 1.0f;
    }
    if (g_state.settings_.autoProfile_) {
        IREngine::enableFrameTiming(true);
        IRRender::gpuStageTiming().enabled_ = !IREngine::args().getFlag("--no-stage-timing");
    }
    // A bare --auto-profile is a timing switch on this target: --profile-frames,
    // a capture or the user closes the run, not the engine's 300-frame window.
    if (IREngine::args().autoProfileBare()) {
        IREngine::holdAutoProfileWindow();
    }

    initSystems();
    initCommands();
    initEntities(g_state);
    if (IREngine::args().getFlag("--debug-raw-trixels")) {
        IREntity::forEachComponent<C_TriangleCanvasTextures>([](C_TriangleCanvasTextures &canvas) {
            canvas.sampleLayout_ = IRRender::TrixelSampleLayout::RECTANGULAR;
        });
    }

    IRRender::setCameraPosition2DIso(vec2(0.0f, 0.0f));
    if (g_state.settings_.spatialView_) {
        IRPrefab::Camera::setZoomContinuous(true);
    }
    IRRender::setCameraZoom(g_state.settings_.initialZoom_);
    IRPrefab::Camera::setYaw(g_state.settings_.cameraYaw_);
    if (g_state.settings_.spatialView_) {
        IRPrefab::Camera::setSpatialViewEnabled(true);
        IRPrefab::Camera::setOrbitAngles(
            g_state.settings_.cameraYaw_,
            g_state.settings_.cameraElevation_,
            g_state.settings_.cameraRoll_
        );
    }
    if (IREngine::args().getFlag("--pivot-origin")) {
        IRRender::setRotationPivotMode(IRRender::RotationPivotMode::ORIGIN);
    }

    // Force base subdivisions when requested (--subdivisions N). 0
    // leaves the engine default (1) so a flagless run stays byte-identical.
    if (g_state.settings_.subdivisions_ > 0) {
        IRRender::setVoxelRenderSubdivisions(g_state.settings_.subdivisions_);
    }

    // Force the requested debug overlay for the whole run.
    // NONE (the default) is a no-op so a flagless run stays byte-identical.
    if (g_state.settings_.debugOverlay_ != IRRender::DebugOverlayMode::NONE) {
        IRRender::setDebugOverlay(g_state.settings_.debugOverlay_);
    }

    IREngine::gameLoop();
    return (g_state.settings_.modeSwitchProbeFailed_ || g_state.settings_.compositeProbeFailed_)
               ? 1
               : 0;
}

void initSystems() {
    const bool compositeGroups = groupRequested(kGroupSharedParts) ||
                                 groupRequested(kGroupDetach) || groupRequested(kGroupResidency);
    const bool detachProbe = g_state.settings_.probeAssert_ && groupRequested(kGroupDetach);
    const bool residencyProbe = g_state.settings_.probeAssert_ && groupRequested(kGroupResidency);
    std::list<IRSystem::SystemId> updatePipeline;
    // Mode switches are structural and land at the requesting system's group
    // boundary. Requested from the head of UPDATE, the transform chain below
    // runs over the switched entities the same frame.
    if (detachProbe) {
        updatePipeline.push_back(createDetachEarlyDriver(g_state));
    }
    if (residencyProbe) {
        updatePipeline.push_back(createResidencyPanDriver(g_state));
    }
    if (groupRequested(kGroupResidency)) {
        updatePipeline.push_back(IRSystem::createSystem<IRSystem::CANVAS_RESIDENCY>());
    }
    // LOD_UPDATE writes the C_ActiveLodLevel singleton that SHAPES_TO_TRIXEL
    // reads at beginTick (the floor SDF box renders through that pass).
    std::list<IRSystem::SystemId> voxelUpdate = IRPrefab::Pipeline::voxelUpdate();
    IRSystem::insertBefore(
        voxelUpdate,
        IRSystem::PROPAGATE_TRANSFORM,
        IRSystem::createSystem<IRSystem::AUTO_SPIN_LOCAL_TRANSFORM>()
    );
    // The impulse arrives from its own system, ahead of the damped spin
    // tick that consumes it.
    IRSystem::insertBefore(
        voxelUpdate,
        IRSystem::PROPAGATE_TRANSFORM,
        IRSystem::createSystem<C_AngularVelocity, C_ImpulseKick>(
            "ImpulseKick",
            [](C_AngularVelocity &spin, C_ImpulseKick &kick) {
                if (kick.ticksUntilKick_ < 0) {
                    return;
                }
                if (kick.ticksUntilKick_-- == 0) {
                    spin.impulse(kick.axis_, kick.radiansPerFrame_);
                }
            }
        )
    );
    IRSystem::insertBefore(
        voxelUpdate,
        IRSystem::PROPAGATE_TRANSFORM,
        IRSystem::createSystem<IRSystem::ANGULAR_VELOCITY_DAMPED>()
    );
    // Auto-capture runs one fixed UPDATE tick per render frame, so a moving
    // caster's captured pose depends only on the frame index.
    if (IREngine::args().wasProvided("--probe-overlapping-source-velocity") ||
        IREngine::args().wasProvided("--probe-ray-casters-velocity")) {
        IRSystem::insertBefore(
            voxelUpdate,
            IRSystem::PROPAGATE_TRANSFORM,
            IRSystem::createSystem<IRSystem::VELOCITY_3D>()
        );
    }
    const IRSystem::SystemId rebuildGrid = IRSystem::findSystem(IRSystem::REBUILD_GRID_VOXELS);
    if (IREngine::args().wasProvided("--grid-capacity-probe")) {
        IRSystem::insertAfter(
            voxelUpdate,
            IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
            createGridCapacityProbe(
                g_state,
                rebuildGrid,
                IREngine::args().getString("--grid-capacity-probe")
            )
        );
    }
    updatePipeline.splice(updatePipeline.end(), voxelUpdate);
    updatePipeline.push_back(IRSystem::createSystem<IRSystem::PROPAGATE_CANVAS_ROTATION>());
    if (compositeGroups) {
        // Posts each hosted part's pose to its host canvas; needs the owner
        // translation PROPAGATE_CANVAS_ROTATION just stamped.
        updatePipeline.push_back(IRSystem::createSystem<IRSystem::PROPAGATE_CANVAS_PARTS>());
    }
    // Detached re-voxelize: fills each DETACHED_REVOXELIZE canvas's
    // private pool at the full-rotation cell positions. Must run AFTER
    // PROPAGATE_CANVAS_ROTATION (needs the camera-composed rotation) and
    // UPDATE_VOXEL_SET_CHILDREN (overwrites its translate-only baseline).
    updatePipeline.push_back(IRSystem::createSystem<IRSystem::REBUILD_DETACHED_VOXELS>());
    updatePipeline.push_back(IRSystem::createSystem<IRSystem::LIFETIME>());
    if (detachProbe) {
        updatePipeline.push_back(createDetachLateDriver(g_state));
    }
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);
    if (g_state.settings_.modeSwitchProbe_) {
        IRSystem::appendToPipeline(IRTime::Events::UPDATE, createModeSwitchProbeSystem(g_state));
    }
    const IRSystem::SystemId hitboxMouse = IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST>();
    g_state.hoverDetectSystem_ = IRSystem::createSystem<IRSystem::ENTITY_HOVER_DETECT>();
    IRSystem::registerPipeline(
        IRTime::Events::INPUT,
        {IRSystem::System<IRSystem::CAMERA_SCROLL_ZOOM>::create(),
         hitboxMouse,
         g_state.hoverDetectSystem_}
    );

    auto cameraControls = IRPrefab::Camera::standardControlSystems();
    std::list<IRSystem::SystemId> renderPipeline;

    if (g_state.settings_.autoRotate_) {
        renderPipeline.push_back(
            IRSystem::createSystem<IRSystem::AUTO_YAW_ROTATE>(kYawDeltaPerFrame)
        );
    }

    if (g_state.settings_.fullRotate_) {
        renderPipeline.push_back(IRSystem::createFrameSystem("AutoFullRotate", []() {
            const float scale = IRSystem::System<IRSystem::AUTO_YAW_ROTATE>::frameScale();
            const vec4 delta = IRMath::quatMul(
                IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), kFullRotateYawPerFrame * scale),
                IRMath::quatMul(
                    IRMath::quatAxisAngle(
                        vec3(0.0f, 1.0f, 0.0f),
                        kFullRotatePitchYPerFrame * scale
                    ),
                    IRMath::quatAxisAngle(vec3(1.0f, 0.0f, 0.0f), kFullRotatePitchPerFrame * scale)
                )
            );
            IRPrefab::Camera::setRotationQuat(
                IRMath::quatMul(delta, IRPrefab::Camera::getRotationQuat())
            );
        }));
    }

    // Pan in the same view the geometry passes will draw.
    renderPipeline.splice(renderPipeline.end(), cameraControls);
    if (g_state.settings_.noLighting_) {
        const IRSystem::SystemId voxelStage =
            IRSystem::createSystem<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>();
        if (IREngine::args().getFlag("--probe-no-voxel-pass")) {
            renderPipeline.push_back(
                IRSystem::createSystem<C_TriangleCanvasTextures>(
                    "ShapeOnlyCanvasClear",
                    [](C_TriangleCanvasTextures &textures) {
                        textures.clear(CanvasDistanceReset::SKIP);
                        textures.clearDistancesToEmpty();
                    }
                )
            );
        } else {
            renderPipeline.push_back(voxelStage);
        }
    } else {
        std::vector<IRPrefab::Pipeline::Stage> worldStages = {
            IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>(),
            // Per-axis depth must resolve before lighting so voxel cubes cast shadows
            // at non-cardinal camera yaw.
            IRPrefab::Pipeline::stage<IRSystem::RESOLVE_PER_AXIS_SCREEN_DEPTH>(),
        };
        if (IREngine::args().getFlag("--probe-particle-raster")) {
            worldStages.push_back(
                IRPrefab::Pipeline::stage<IRSystem::RENDER_STATELESS_PARTICLES_TO_TRIXEL>()
            );
        }
        if (IREngine::args().getFloat("--fog-reveal") > 0.0f) {
            worldStages.push_back(IRPrefab::Pipeline::stage<IRSystem::FOG_TO_TRIXEL>());
        }
        std::list<IRSystem::SystemId> worldRender =
            IRPrefab::Pipeline::worldRender(std::move(worldStages));
        if (IREngine::args().getFlag("--probe-no-voxel-pass")) {
            const IRSystem::SystemId voxelStage =
                IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1);
            worldRender.remove(voxelStage);
            IRSystem::insertBefore(
                worldRender,
                IRSystem::SHAPES_TO_TRIXEL,
                IRSystem::createSystem<C_TriangleCanvasTextures>(
                    "ShapeOnlyCanvasClear",
                    [](C_TriangleCanvasTextures &textures) {
                        textures.clear(CanvasDistanceReset::SKIP);
                        textures.clearDistancesToEmpty();
                    }
                )
            );
        }
        const IRSystem::SystemId bakeSun = IRSystem::findSystem(IRSystem::BAKE_SUN_SHADOW_MAP);
        auto *bakeParams =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP>>(bakeSun);
        bakeParams->voxelFaceCoverage_ = !IREngine::args().getFlag("--legacy-depth-shadows");
        bakeParams->retainSecondPrimaryDepth_ = IREngine::args().getFlag("--sun-second-depth");
        renderPipeline.splice(renderPipeline.end(), worldRender);
    }
    // Per-mode in-scene labels for the comparison region. The main canvas
    // is cleared + rebuilt every frame, so labels must be redrawn here each frame
    // — AFTER lighting (to keep their authored color) and BEFORE
    // TRIXEL_TO_FRAMEBUFFER. WORLD-ANCHORED (projected through the live camera
    // yaw, mirroring the voxel raster's `trixelFrameOffset` mapping) so only the
    // compare_* shots capture them; a screen-locked overlay would paint every
    // shot and break the so3_* canary.
    if (!g_state.settings_.soloRevox_ && groupRequested(kGroupCompare)) {
        renderPipeline.push_back(IRSystem::createFrameSystem("CompareRegionLabels", []() {
            C_TriangleCanvasTextures &canvas =
                IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity());
            const int sub = IRRender::getSubdivisionMode() != IRRender::SubdivisionMode::NONE
                                ? IRMath::max(IRRender::getVoxelRenderEffectiveSubdivisions(), 1)
                                : 1;
            const float subF = static_cast<float>(sub);
            const ivec2 originOffset = IRMath::trixelOriginOffsetZ1(canvas.size_);
            const ivec2 cameraTerm = ivec2(IRMath::floor(IRRender::getEffectiveCameraIso() * subF));
            for (int i = 0; i < 3; ++i) {
                const vec2 iso = IRRender::projectWorldToView(
                    compareCellWorld(i, g_state.settings_.spatialView_)
                );
                const ivec2 cellTrixel = originOffset + cameraTerm + IRMath::roundVec(iso * subF);
                const ivec2 labelSize = IRPrefab::Text::measure(kCompareLabels[i], {}).size_;
                const ivec2 labelPos =
                    cellTrixel + ivec2(-labelSize.x / 2, kCompareLabelBelowCells * sub);
                IRRender::renderText(canvas, kCompareLabels[i], labelPos, kCompareColors[i]);
            }
        }));
    }

    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.with_ = {IRPrefab::Pipeline::stage<IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER>()}}
        )
    );

    // Per-frame draw census of the composite probes: what the frame that just
    // composited actually drew.
    if (detachProbe) {
        renderPipeline.push_back(createDetachCensus(g_state));
    }
    if (residencyProbe) {
        renderPipeline.push_back(createResidencyCensus(g_state));
    }

    // Composite-depth probe — registered only with --depth-probe so a
    // flagless run adds no system. Runs last (after the framebuffer composite is
    // complete) and logs the depth-test winner at the requested pixel each frame.
    if (g_state.settings_.depthProbeSet_) {
        const ivec2 probePixel = g_state.settings_.depthProbePixel_;
        renderPipeline.push_back(IRSystem::createFrameSystem("DepthProbe", [probePixel]() {
            IRPrefab::DepthProbe::logCompositeDepth(probePixel);
        }));
    }

    // Composite regression guard — registered only with
    // --depth-probe-assert. Runs after the framebuffer composite and emits a
    // PASS/FAIL verdict line. tier < 0 is the depth-write guard (catches a
    // future pass that disables the detached-canvas composite depth-write);
    // tier >= 0 is the per-trixel-priority tier guard (catches a future pass
    // that drops the carrier so the priority solid loses the depth contest).
    if (g_state.settings_.depthProbeAssertSet_) {
        const ivec2 assertPixel = g_state.settings_.depthProbeAssertPixel_;
        const int assertTier = g_state.settings_.depthProbeAssertTier_;
        renderPipeline.push_back(
            IRSystem::createFrameSystem("DepthProbeAssert", [assertPixel, assertTier]() {
                if (assertTier >= 0) {
                    IRPrefab::DepthProbe::assertCompositeDepthTier(assertPixel, assertTier);
                } else {
                    IRPrefab::DepthProbe::assertCompositeWritesDepth(assertPixel);
                }
            })
        );
    }

    if (g_state.autoWarmupFrames_ > 0 && g_state.settings_.hoverCanarySession_) {
        IRVideo::GuiTestConfig cfg{};
        cfg.warmupFrames_ = g_state.autoWarmupFrames_;
        cfg.settleFrames_ = 4;
        cfg.shots_ = &g_state.hoverCanaryShot_;
        cfg.numShots_ = 1;
        cfg.onAssertFrame_ = [](int shotIndex, bool isCaptureFrame) {
            onHoverCanaryAssertFrame(g_state, shotIndex, isCaptureFrame);
        };
        renderPipeline.push_back(IRVideo::createGuiTestSystem(cfg));
    }
    if (g_state.autoWarmupFrames_ > 0 && !g_state.settings_.hoverCanarySession_) {
        int settleFrames = 60;
        if (groupRequested(kGroupModeSwitch)) {
            constexpr IRVideo::AutoScreenshotShot kModeSwitchShots[]{
                {2.0f, vec2(0.0f), 0.0f, "modeswitch_grid"},
                {2.0f, vec2(0.0f), 0.0f, "modeswitch_detached"},
                {2.0f, vec2(0.0f), 0.0f, "modeswitch_revox"},
                {2.0f, vec2(0.0f), 0.0f, "modeswitch_grid_return"},
            };
            g_state.allShots_.assign(
                kModeSwitchShots,
                kModeSwitchShots + sizeof(kModeSwitchShots) / sizeof(kModeSwitchShots[0])
            );
            settleFrames = 60;
        } else if (
            g_state.settings_.sweepYawCount_ > 0 || g_state.settings_.sweepFramesCount_ > 0 ||
            g_state.settings_.sweepPanCount_ > 0
        ) {
            // Sweep mode: a focused diagnostic capture REPLACES the base
            // suite — the swept variable (camera yaw, or entity spin phase via
            // inter-shot settle frames) should be the only thing changing.
            const int totalSweepShots = IRMath::max(g_state.settings_.sweepYawCount_, 0) +
                                        IRMath::max(g_state.settings_.sweepFramesCount_, 0) +
                                        IRMath::max(g_state.settings_.sweepPanCount_, 0);
            g_state.sweepShotLabels_.reserve(totalSweepShots);
            for (int i = 0; i < g_state.settings_.sweepYawCount_; ++i) {
                const float t = g_state.settings_.sweepYawCount_ > 1
                                    ? static_cast<float>(i) /
                                          static_cast<float>(g_state.settings_.sweepYawCount_ - 1)
                                    : 0.0f;
                const float yaw =
                    g_state.settings_.sweepYawFrom_ +
                    t * (g_state.settings_.sweepYawTo_ - g_state.settings_.sweepYawFrom_);
                g_state.sweepShotLabels_.push_back("sweep_yaw_" + std::to_string(i));
                g_state.allShots_.push_back(
                    {1.0f, vec2(0.0f), yaw, g_state.sweepShotLabels_.back().c_str()}
                );
            }
            for (int i = 0; i < g_state.settings_.sweepPanCount_; ++i) {
                const float t = g_state.settings_.sweepPanCount_ > 1
                                    ? static_cast<float>(i) / (g_state.settings_.sweepPanCount_ - 1)
                                    : 0.0f;
                const vec2 cameraIso =
                    g_state.settings_.sweepPanFrom_ +
                    t * (g_state.settings_.sweepPanTo_ - g_state.settings_.sweepPanFrom_);
                g_state.sweepShotLabels_.push_back("sweep_pan_" + std::to_string(i));
                g_state.allShots_.push_back(
                    {1.0f,
                     cameraIso,
                     g_state.settings_.cameraYaw_,
                     g_state.sweepShotLabels_.back().c_str()}
                );
            }
            for (int i = 0; i < g_state.settings_.sweepFramesCount_; ++i) {
                g_state.sweepShotLabels_.push_back("sweep_frame_" + std::to_string(i));
                g_state.allShots_.push_back(
                    {1.0f,
                     vec2(0.0f),
                     g_state.settings_.cameraYaw_,
                     g_state.sweepShotLabels_.back().c_str()}
                );
            }
            if (g_state.settings_.sweepFramesSettle_ > 0) {
                settleFrames = g_state.settings_.sweepFramesSettle_;
            }
            for (auto &shot : g_state.allShots_) {
                if (g_state.settings_.initialZoomSetByCli_) {
                    shot.zoom_ = g_state.settings_.initialZoom_;
                }
                if (IREngine::args().wasProvided("--camera-iso") &&
                    g_state.settings_.sweepPanCount_ == 0) {
                    const auto &offset = IREngine::args().getFloats("--camera-iso");
                    shot.cameraIso_ = vec2(offset[0], offset[1]);
                }
            }
        } else if (groupRequested(kGroupImpulse)) {
            // Angular-impulse capture REPLACES the base suite: the shot spacing
            // is the measurement (see kImpulseKickTick).
            g_state.allShots_.push_back({kImpulseZoom, vec2(0.0f), 0.0f, "impulse_midspin"});
            g_state.allShots_.push_back({kImpulseZoom, vec2(0.0f), 0.0f, "impulse_settled"});
            settleFrames = kImpulseSettleFrames;
        } else if (groupRequested(kGroupDetach)) {
            // One pose, three ways of drawing it: every part hosted, two on
            // canvases of their own, the third on GRID as well. The capture
            // callback requests each step after its shot.
            constexpr IRVideo::AutoScreenshotShot kDetachShots[]{
                {3.0f, vec2(0.0f), 0.0f, "detach_hosted"},
                {3.0f, vec2(0.0f), 0.0f, "detach_own_canvas"},
                {3.0f, vec2(0.0f), 0.0f, "detach_grid"},
            };
            g_state.allShots_.assign(
                kDetachShots,
                kDetachShots + sizeof(kDetachShots) / sizeof(kDetachShots[0])
            );
            settleFrames = 6;
        } else if (groupRequested(kGroupSharedParts)) {
            // The settle frames between the first two shots let the parts'
            // distinct spin rates pull their poses apart; the third looks at the
            // same canvas through a non-cardinal camera yaw.
            constexpr IRVideo::AutoScreenshotShot kSharedPartsShots[]{
                {2.5f, vec2(0.0f), 0.0f, "sharedparts_spin_a"},
                {2.5f, vec2(0.0f), 0.0f, "sharedparts_spin_b"},
                {2.5f, vec2(0.0f), IRMath::kPi / 6.0f, "sharedparts_yaw"},
            };
            g_state.allShots_.assign(
                kSharedPartsShots,
                kSharedPartsShots + sizeof(kSharedPartsShots) / sizeof(kSharedPartsShots[0])
            );
        } else {
            // Base SO(3) suite + dedicated re-voxelize framing shots. Detached
            // canvases rasterize their canvas-local pool against the MAIN camera's
            // world cull viewport, so a camera PAN moves the viewport off the pool
            // and culls every detached canvas — the framing shots must stay at
            // camera (0,0). The re-voxelize solids sit on the screen-center column
            // (z-separated) and read large there; the solids' own auto-spin supplies
            // the rotation. Zoom 1 frames both; the wide shot gives full context.
            g_state.allShots_.assign(kShots, kShots + sizeof(kShots) / sizeof(kShots[0]));
            g_state.allShots_.push_back({1.0f, vec2(0.0f), 0.0f, "revoxelize_solids"});
            // Zoomed in on the screen-center column so the re-voxelized cube + L read
            // clearly as true-3D solids (voxel centers reorganized), the headline
            // criterion. Round-to-cell speckle is the expected aliasing.
            g_state.allShots_.push_back({2.2f, vec2(0.0f), 0.0f, "revoxelize_solids_zoom"});
            // Wide pull-back framing the full orbit ring (radius 200) around the
            // center cluster, so the added shape variety reads as one tumbling orbit.
            g_state.allShots_.push_back({0.32f, vec2(0.0f), 0.0f, "orbit_overview"});
            // Structural-validation framing shots.
            // Appended AFTER the manifest suite so render-verify (which reads the
            // first N=manifest shots) ignores them — they feed the structural
            // metrics, not the pixel-diff gate. Both
            // stay at camera (0,0) for the detached-canvas cull contract above.
            //
            // (a) Cast-shadow occupancy: a wide framing of the SDF floor,
            //     the GRID spin row, and the grounded re-voxelize cast-proof cube.
            //     Capture with `--debug-overlay shadow` so cast shadows
            //     read magenta and render-shadow-metric.py measures
            //     hole_ratio / components (the swiss-cheese signature).
            g_state.allShots_.push_back({0.55f, vec2(0.0f), 0.0f, "shadow_overlay_floor"});
            // (b) Re-voxelize surface coverage: the screen-center solid column
            //     zoomed for per-voxel surface readout, captured in normal render
            //     so a coverage metric can count interior background holes inside
            //     the solid silhouette (a missing-face defect class).
            g_state.allShots_.push_back({2.4f, vec2(0.0f), 0.0f, "revox_coverage"});
            // Small/low-zoom repro framing (OPT-IN via `--only smallzoom`). The bug pose is
            // --subdivisions 8 (forces cubeSub > 1); zoom 0.5 is requested but
            // clamped to 1.0 by kTrixelCanvasZoomMin, so smallzoom_low actually
            // renders at zoom 1.0. The name is a historical artifact. smallzoom_high
            // (zoom 2.0) is the byte-identity guard. Both at camera (0,0) so the
            // detached-canvas cull keeps the subject on-screen.
            g_state.allShots_.push_back({0.5f, vec2(0.0f), 0.0f, "smallzoom_low"});
            g_state.allShots_.push_back({2.0f, vec2(0.0f), 0.0f, "smallzoom_high"});
            // Unified-rotation comparison region, OPT-IN via
            // `--only compare`. A tight zoom frames the labeled row (GRID-attached
            // spin / world-Z-yaw GRID / DETACHED SO(3)) at camera (0,0). Two
            // camera yaws exercise the shared-yaw comparison: yaw 0 (cardinal) and
            // an off-cardinal quarter-pi that drives the world-Z-yaw cell's
            // per-axis deform; compare_detached re-frames at a half-pi yaw so the
            // detached cell's SO(3) bake reads at another pose. Appended after the
            // manifest suite (render-verify's first-N pixel-diff ignores them) AND
            // emitted only in the opt-in run, so the default capture is unchanged.
            if (groupRequested(kGroupCompare)) {
                g_state.allShots_.push_back({kCompareZoom, vec2(0.0f), 0.0f, "compare_yaw0"});
                g_state.allShots_.push_back(
                    {kCompareZoom, vec2(0.0f), IRMath::kQuarterPi, "compare_yaw_q"}
                );
                g_state.allShots_.push_back(
                    {kCompareZoom, vec2(0.0f), IRMath::kHalfPi, "compare_detached"}
                );
            }
        }

        // Stays on the explicit-config path: g_state.allShots_ is a runtime-sized
        // vector assembled above (fixed tables plus opt-in appends), not a
        // fixed-size array appendAutoScreenshotIfRequested / setAutoScreenshotShots
        // could deduce N from, and settleFrames_ is itself runtime-variable
        // (engine/video/CLAUDE.md "Auto-screenshot helper"). numShots_ is
        // already derived from the vector's own size, so there is no
        // shots_/numShots_ pairing seam here to close.
        if (g_state.settings_.spatialView_) {
            for (auto &shot : g_state.allShots_) {
                shot.hasViewRotation_ = true;
                shot.viewRotation_ = IRMath::uprightOrbitRotation(
                    shot.yawRadians_,
                    IRMath::clamp(
                        g_state.settings_.cameraElevation_,
                        -IRMath::kHalfPi + .01f,
                        IRMath::kHalfPi - .01f
                    ),
                    g_state.settings_.cameraRoll_
                );
            }
        }
        IRVideo::AutoScreenshotConfig cfg{};
        cfg.warmupFrames_ = g_state.autoWarmupFrames_;
        // Base suite: 60 settle frames between shots — entities advance ~24° at
        // base spin rate, giving clearly distinct rotation states per shot.
        // Sweep mode: --sweep-frames' settle overrides so spin phase advances
        // by a controlled amount between captures.
        cfg.settleFrames_ = settleFrames;
        cfg.shots_ = g_state.allShots_.data();
        cfg.numShots_ = static_cast<int>(g_state.allShots_.size());
        cfg.onCaptureFrame_ = [](int shotIndex) {
            if (groupRequested(kGroupModeSwitch)) {
                advanceModeSwitchCapture(g_state, shotIndex);
            } else if (groupRequested(kGroupDetach)) {
                advanceDetachCapture(g_state, shotIndex);
            }
            if (g_state.probeDriftLead_ != IREntity::kNullEntity) {
                const vec3 offset =
                    IREntity::getComponent<C_LocalTransform>(g_state.probeDriftLead_).translation_ -
                    g_state.probeDriftOrigin_;
                IR_LOG_INFO(
                    "PROBE-DRIFT shot={} offset=({:.9g},{:.9g},{:.9g})",
                    shotIndex,
                    offset.x,
                    offset.y,
                    offset.z
                );
            }
            if (IREngine::args().getFlag("--sun-face-index-probe") ||
                IREngine::args().getFlag("--sun-face-geometry-probe")) {
                const std::string path = "sun-face-index-" + std::to_string(shotIndex) + ".csv";
                const bool written = IRPrefab::SunShadow::writeSourceFaceIndexProbe(
                    path,
                    IREngine::args().getFlag("--sun-face-geometry-probe")
                );
                IR_LOG_INFO(
                    "sun-face-index-probe: shot={} path={} written={}",
                    shotIndex,
                    path,
                    written
                );
            }
            if (IREngine::args().getFlag("--sun-primary-probe")) {
                logSunPrimaryProbe(g_state, shotIndex);
            }
            if (IREngine::args().getFlag("--sun-bake-footprint-probe")) {
                const std::string path = "sun-footprint-" + std::to_string(shotIndex) + ".csv";
                const bool written = IRPrefab::SunShadow::writeSunBakeFootprintProbe(path);
                IR_LOG_INFO(
                    "sun-bake-footprint-probe: shot={} path={} written={}",
                    shotIndex,
                    path,
                    written
                );
            }
            if (IREngine::args().wasProvided("--sun-primary-rect-probe")) {
                const std::vector<float> &rect =
                    IREngine::args().getFloats("--sun-primary-rect-probe");
                const std::string path = "sun-primary-" + std::to_string(shotIndex) + ".csv";
                const bool written = IRPrefab::SunShadow::writeSunPrimaryDepthProbe(
                    path,
                    vec2(rect[0], rect[1]),
                    vec2(rect[2], rect[3]),
                    kFloorZ - kFloorThickness * 0.5f
                );
                IR_LOG_INFO(
                    "sun-primary-probe: shot={} path={} written={}",
                    shotIndex,
                    path,
                    written
                );
            }
            if (const auto bakeSystem = IRSystem::findSystem(IRSystem::BAKE_SUN_SHADOW_MAP);
                bakeSystem != IRSystem::kNullSystemId) {
                const auto *bake =
                    IRSystem::getSystemParams<IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP>>(
                        bakeSystem
                    );
                IR_LOG_INFO(
                    "SUN-ROUTE shot={} finite_coverage={} particle_pass={}",
                    shotIndex,
                    bake->frameUsesFiniteCoverage_ ? 1 : 0,
                    IRSystem::findSystem(IRSystem::RENDER_STATELESS_PARTICLES_TO_TRIXEL) !=
                            IRSystem::kNullSystemId
                        ? 1
                        : 0
                );
            }
            if (IREngine::args().getFlag("--cardinal-receiver-probe")) {
                const std::string prefix = "cardinal-receiver-" + std::to_string(shotIndex);
                IR_LOG_INFO(
                    "cardinal-receiver-probe: shot={} prefix={} written={}",
                    shotIndex,
                    prefix,
                    IRPrefab::CardinalReceiverProbe::write(prefix)
                );
            }
        };
        renderPipeline.push_back(IRVideo::createAutoScreenshotSystem(cfg));
        if (groupRequested(kGroupModeSwitch)) {
            renderPipeline.push_back(createModeSwitchCaptureProbeSystem(g_state));
        }
    }
    if (g_state.settings_.profileFrames_ > 0) {
        renderPipeline.push_back(IRSystem::createFrameSystem("AutoProfile", []() {
            if (++g_state.settings_.profileFrameCount_ >= g_state.settings_.profileFrames_) {
                IR_LOG_INFO(
                    "Auto-profile: {} frames collected, exiting",
                    g_state.settings_.profileFrames_
                );
                IRWindow::closeWindow();
            }
        }));
    }
    IRVideo::appendAutoRecordIfRequested(renderPipeline, g_state.autoRecordFrames_);

    g_state.recordPoolFillerFrame_ = IREngine::args().getInt("--probe-record-pool-filler-frame");
    if (g_state.recordPoolFillerFrame_ > 0) {
        renderPipeline.push_back(IRSystem::createFrameSystem("RecordPoolFillerSpawn", []() {
            if (++g_state.recordPoolFillerFramesSeen_ == g_state.recordPoolFillerFrame_ &&
                g_state.spawnRecordPoolFiller_) {
                g_state.spawnRecordPoolFiller_();
                IR_LOG_INFO(
                    "RECORD-POOL-FILLER spawned at frame {}",
                    g_state.recordPoolFillerFrame_
                );
            }
        }));
    }

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);

    // Outside the assert: a release build strips the asserted expression.
    const bool recordPoolConfigured = IRPrefab::SunShadow::configureRecordPoolFromRequest(
        IREngine::args().getInt("--sun-record-capacity"),
        IREngine::args().getInt("--sun-record-ceiling")
    );
    IR_ASSERT(
        recordPoolConfigured,
        "--sun-record-capacity / --sun-record-ceiling need powers of two up to the dispatch limit"
    );
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands();
    IRCommand::registerCaptureCommands();
}
