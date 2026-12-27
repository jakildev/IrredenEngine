#ifndef LIGHTING_DEMO_SCENE_H
#define LIGHTING_DEMO_SCENE_H

#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>

#include "common/lighting_demo_settings.hpp"

#include <irreden/common/command_suite_capture.hpp>
#include <irreden/common/identity.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/commands/command_toggle_culling_minimap.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/math/sdf.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_fog_field.hpp>
#include <irreden/render/components/component_light_blocker.hpp>
#include <irreden/render/components/component_light_source.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/cull_viewport_state.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/fog_reveal_systems.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/systems/system_debug_culling_minimap.hpp>
#include <irreden/render/systems/system_debug_overlay.hpp>
#include <irreden/render/systems/system_fog_to_trixel.hpp>
#include <irreden/render/systems/system_perf_stats_overlay.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstdint>
#include <cstdio>
#include <functional>
#include <list>
#include <string>
#include <string_view>
#include <vector>

namespace IRLightingDemo {

using namespace IRComponents;
using namespace IREntity;
using namespace IRMath;

} // namespace IRLightingDemo

namespace IRComponents {

struct C_LightingDemoState {
    int autoWarmupFrames_ = 0;
    float initialZoom_ = 0.0f;
    bool lightBoundarySweep_ = false;
    IRVideo::IndexedSweepShots<48> boundarySweepShots_;
    bool lightDomainMatrix_ = false;
    IRVideo::IndexedSweepShots<48> domainMatrixShots_;
    bool hoverSweep_ = false;
    IRVideo::IndexedSweepShots<32> hoverSweepShots_;
    IREntity::EntityId hoverSweepCube_{};
    IRRender::DebugOverlayMode cliOverlay_ = IRRender::DebugOverlayMode::NONE;
    bool cliDisableAO_ = false;
    const IRVideo::AutoScreenshotShot *activeShots_ = nullptr;
    std::vector<IRVideo::AutoScreenshotShot> showcaseShots_;
    std::vector<IRLightingDemo::SwitchableLight> lights_;
};

} // namespace IRComponents

namespace IRLightingDemo {

struct DemoConfig {
    const char *name_ = "lighting";
    IRRender::DebugOverlayMode overlay_ = IRRender::DebugOverlayMode::NONE;
    bool addEmissive_ = false;
    bool addPoint_ = false;
    bool addSpot_ = false;
    bool addDirectional_ = false;
    bool enableFog_ = false;
    // Mostly-overhead pose with a small -X / -Y tilt so face shading
    // orders Z > X > Y, recovering the visual feel of the engine's old
    // hardcoded per-face brightness multiplier. The negated X/Y match
    // the outward-normal signs of the visible X_FACE / Y_FACE in iso
    // view (see `faceOutwardNormal` in ir_iso_common.glsl) so the
    // dot-product lambert is positive on the visible sides. Demos that
    // want a different sun (e.g. dramatic side-light) override this.
    vec3 sunDirection_ = vec3(-0.3f, -0.2f, -0.93f);
    float sunIntensity_ = 1.0f;
    float sunAmbient_ = 0.4f;
    bool sunShadowsEnabled_ = true;
    // When false, ambient-occlusion crease darkening is skipped — the AO
    // compute shader writes a constant 1.0. Useful for isolating shadow
    // contribution in lighting demos.
    bool aoEnabled_ = true;
    // C_LightSource{DIRECTIONAL} override. Only applied when
    // addDirectional_ is true. Defaults match the global sun so demos
    // that opt into a directional entity *without* customizing it see
    // no visible change. The lighting_directional demo overrides these
    // to make the override behavior visually obvious.
    vec3 directionalOverrideDirection_ = vec3(-0.3f, -0.2f, -0.93f);
    float directionalOverrideIntensity_ = 1.0f;
    float directionalOverrideAmbient_ = 0.4f;
    bool hdrEnabled_ = false;
    float exposure_ = 1.0f;
    float skyIntensity_ = 0.0f;
    vec3 skyColor_ = vec3(0.5f, 0.7f, 1.0f);

    // Optional per-demo auto-screenshot shot table. When `shots_` is non-null
    // it replaces the shared `kShots` (still overridden by
    // `--light-boundary-sweep`) — used by the spot demo to add yaw shots that
    // prove the winning-light-ID cone stays world-oriented across camera yaw
    // Points at a static array; the config is copied by value but the
    // pointee outlives it.
    const IRVideo::AutoScreenshotShot *shots_ = nullptr;
    int numShots_ = 0;

    // World point a showcase target's opening view is centred on.
    vec3 defaultViewCenter_ = vec3(24.0f, 6.0f, 0.0f);

    // Optional override hooks. When `geometryFn_` is set, the demo's scene
    // geometry comes from the callback instead of the default voxel-pool /
    // SDF row layout — useful for SDF-only or animated-sun demos that need
    // a different layout. When `tickFn_` is set, it runs once per render
    // frame and may mutate the global sun, move entities, etc.
    std::function<void()> geometryFn_;
    std::function<void()> localLightsFn_;
    std::function<void()> tickFn_;
};

namespace detail {

inline constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "zoom1_origin"},
    {2.0f, vec2(0, 0), 0.0f, "zoom2_origin"},
    {4.0f, vec2(0, 0), 0.0f, "zoom4_origin"},
    {4.0f, vec2(3, 5), 0.0f, "zoom4_offset_3_5"},
    // Higher-zoom shots make per-voxel-pool / SDF parity issues
    // (self-shadowing, AO mismatch from rounding-half-integer voxel
    // positions) immediately visible, so a regression surfaces here.
    {8.0f, vec2(0, 0), 0.0f, "zoom8_origin"},
    {16.0f, vec2(0, 0), 0.0f, "zoom16_origin"},
};

// Run state for the lighting demo family: CLI-derived config, the
// runtime-built sweep shot tables, and the hover-sweep cube.
//
// The singleton keeps demo run state with the World so capture hooks can
// recover shot labels without process-global storage.
inline C_LightingDemoState &sceneState() {
    return IREntity::singleton<C_LightingDemoState>();
}

// A showcase target takes the presentation suite, the settings rows, the hover
// help and the default view. A fixture takes none of them: its pipelines and
// captures are what the harnesses gate.
inline bool isShowcase() {
    return IRPrefab::Identity::tier() == IRAsset::CreationTier::SHOWCASE;
}

inline IRVideo::AutoScreenshotShot defaultView(const DemoConfig &config) {
    return {2.0f, -IRMath::pos3DtoPos2DIso(config.defaultViewCenter_), 0.0f, "default_view"};
}

inline void setShapeHelp(EntityId shape, std::string_view help) {
    if (!help.empty() && isShowcase()) {
        IRPrefab::HoverHelp::set(shape, help);
    }
}

inline std::string voxelShapeHelp(const char *shapeName) {
    return std::string{shapeName} + " carved from voxels.";
}

inline std::string sdfShapeHelp(const char *shapeName) {
    return std::string{shapeName} + " drawn as a signed-distance shape.";
}

inline void registerArgs() {
    IREngine::args().number("--zoom", "Initial camera zoom", 0.0f);
    IREngine::args().string(
        "--debug-overlay",
        "Debug overlay mode (none, ao, light_level, shadow, peraxis_id, peraxis_origin, unlit)",
        ""
    );
    IREngine::args().flag("--no-ao", "Disable ambient-occlusion crease darkening");
    IREngine::args().flag("--ao-off", "Alias for --no-ao");
    IREngine::args().flag(
        "--no-wide-light",
        "Omit the wide light in the per-light-falloff validation fixture"
    );
    IREngine::args().flag("--no-local-lights", "Omit local lights in lighting validation fixtures");
    IREngine::args().flag(
        "--light-boundary-sweep",
        "Auto-screenshot series panning the camera anchor away from the "
        "emissive light through the light-volume window boundary"
    );
    IREngine::args().flag(
        "--light-domain-matrix",
        "Auto-screenshot series covering the zoom x yaw x pan-distance domain "
        "matrix relative to the emissive light (V3 light-verify harness)"
    );
    IREngine::args().flag(
        "--hover-sweep",
        "Auto-screenshot series raising a single cube through increasing "
        "hover heights above the floor, for the shadow-footprint truncation "
        "curve (V3 light-verify harness / S2 baseline)"
    );
}

inline void readArgs() {
    C_LightingDemoState &state = sceneState();
    state.autoWarmupFrames_ = IREngine::args().autoScreenshotWarmupFrames();
    float zoom = IREngine::args().getFloat("--zoom");
    if (zoom > 0.0f)
        state.initialZoom_ = zoom;
    std::string overlayStr = IREngine::args().getString("--debug-overlay");
    if (!overlayStr.empty())
        state.cliOverlay_ = IRRender::debugOverlayModeFromString(overlayStr.c_str());
    state.cliDisableAO_ =
        IREngine::args().getFlag("--no-ao") || IREngine::args().getFlag("--ao-off");
    state.lightBoundarySweep_ = IREngine::args().getFlag("--light-boundary-sweep");
    state.lightDomainMatrix_ = IREngine::args().getFlag("--light-domain-matrix");
    state.hoverSweep_ = IREngine::args().getFlag("--hover-sweep");
}

inline EntityId createVoxelPoolShape(
    vec3 position,
    IRRender::ShapeType type,
    vec4 shapeParams,
    Color color,
    ivec3 halfExtent,
    std::string_view help = {}
) {
    EntityId entity = IREntity::createEntity(
        C_LocalTransform{position},
        C_VoxelSetNew{halfExtent * 2 + ivec3(1), color, true}
    );
    auto &voxelSet = IREntity::getComponent<C_VoxelSetNew>(entity);

    auto sdfType = static_cast<IRMath::SDF::ShapeType>(type);
    vec4 sdfParams = IRMath::SDF::effectiveParams(sdfType, shapeParams);
    voxelSet.carve([&](vec3 pos) {
        return IRMath::SDF::evaluate(pos, sdfType, sdfParams) > IRMath::SDF::kSurfaceThreshold;
    });
    setShapeHelp(entity, help);
    return entity;
}

inline EntityId createSdfShape(
    vec3 position,
    IRRender::ShapeType type,
    vec4 shapeParams,
    Color color,
    std::string_view help = {}
) {
    const EntityId entity = IREntity::createEntity(
        C_LocalTransform{position},
        C_ShapeDescriptor{type, shapeParams, color}
    );
    setShapeHelp(entity, help);
    return entity;
}

inline float sdfBottomZOffset(IRRender::ShapeType type, vec4 params) {
    auto sdfType = static_cast<IRMath::SDF::ShapeType>(type);
    const vec4 effectiveParams = IRMath::SDF::effectiveParams(sdfType, params);
    return IRMath::SDF::boundingHalf(sdfType, effectiveParams).z;
}

inline void configureCanvases(bool enableFog) {
    if (enableFog) {
        IRPrefab::Fog::attachToCanvas(IRRender::getActiveCanvasEntity());
    }

    EntityId guiCanvas = IRRender::getCanvas("gui");
    IREntity::setComponent(
        guiCanvas,
        C_TrixelCanvasRenderBehavior{false, false, false, false, false, 0.0f, 0.0f, 0.0f, 0.0f}
    );
}

inline constexpr float kSpacingX = 16.0f;
inline constexpr float kSdfRowY = 12.0f;
inline constexpr float kFloorCenterZ = 5.0f;

inline vec4 floorSdfParams() {
    return vec4(4.0f * kSpacingX + 16.0f, kSdfRowY + 24.0f, 2.0f, 0.0f);
}

// Shared by createGeometry and the --hover-sweep cube so a
// hover-sweep shot's "grounded" height lands exactly on the same floor
// surface the row-case shapes rest on.
inline float floorTopZ() {
    return kFloorCenterZ - sdfBottomZOffset(IRRender::ShapeType::BOX, floorSdfParams());
}

inline void createGeometry() {
    struct ShapeCase {
        const char *name_;
        IRRender::ShapeType type_;
        vec4 params_;
        ivec3 halfExtent_;
        Color color_;
    };

    const vec4 floorParams = floorSdfParams();
    const float kFloorTopZ = floorTopZ();
    const ShapeCase cases[] = {
        {"Box",
         IRRender::ShapeType::BOX,
         vec4(7, 7, 7, 0),
         ivec3(3, 3, 3),
         Color{100, 200, 220, 255}},
        {"Sphere",
         IRRender::ShapeType::SPHERE,
         vec4(4, 4, 4, 0),
         ivec3(5, 5, 5),
         Color{220, 180, 100, 255}},
        {"Cone",
         IRRender::ShapeType::CONE,
         vec4(4, 4, 8, 0),
         ivec3(5, 5, 4),
         Color{220, 140, 100, 255}},
        {"Ring",
         IRRender::ShapeType::TORUS,
         vec4(4, 2, 0, 0),
         ivec3(7, 7, 3),
         Color{100, 180, 220, 255}},
    };

    for (int i = 0; i < 4; ++i) {
        const float xPos = static_cast<float>(i) * kSpacingX;
        const EntityId voxelShape = createVoxelPoolShape(
            vec3(xPos, 0.0f, kFloorTopZ - static_cast<float>(cases[i].halfExtent_.z)),
            cases[i].type_,
            cases[i].params_,
            cases[i].color_,
            cases[i].halfExtent_,
            voxelShapeHelp(cases[i].name_)
        );
        if (i == 0 && isShowcase()) {
            IRPrefab::HoverHelp::setProbeTarget(voxelShape);
        }
        createSdfShape(
            vec3(xPos, kSdfRowY, kFloorTopZ - sdfBottomZOffset(cases[i].type_, cases[i].params_)),
            cases[i].type_,
            cases[i].params_,
            cases[i].color_,
            sdfShapeHelp(cases[i].name_)
        );
    }

    EntityId floor = createSdfShape(
        vec3(1.5f * kSpacingX, kSdfRowY * 0.5f, kFloorCenterZ),
        IRRender::ShapeType::BOX,
        floorParams,
        Color{150, 150, 160, 255},
        "Floor. It receives the shadows and light of everything above it."
    );
    IREntity::setComponent(floor, C_LightBlocker{false, false, 0.0f});
    // Terrain-tier: FIELD, so shape adoption never turns the floor into a BODY.
    IREntity::setComponent(floor, C_FogField{});
}

// --hover-sweep: a single cube raised through increasing hover
// heights above the floor, so S2's shadow-throw unification work has a
// hover-height shadow-footprint-truncation-curve baseline to diff against.
// Positioned off to the side of the row-case shapes (negative X) so its
// floor shadow isn't occluded by them. Assumes the default createGeometry()
// floor — a geometryFn_-overridden demo's floor may not be at floorTopZ().
inline constexpr IRRender::ShapeType kHoverSweepShapeType = IRRender::ShapeType::BOX;
inline constexpr vec4 kHoverSweepShapeParams{7.0f, 7.0f, 7.0f, 0.0f};
inline constexpr ivec3 kHoverSweepVoxelHalfExtent{3, 3, 3};
// x=-8 keeps clear of both the floor's x=-16 edge and the row shapes at
// x=0/y={0,kSdfRowY}; y=kSdfRowY*0.5 is the floor's own Y-center.
inline constexpr vec2 kHoverSweepXY{-8.0f, kSdfRowY * 0.5f};
inline constexpr float kHoverSweepHeights[] = {0.0f, 8.0f, 16.0f, 24.0f, 32.0f};

// World Z is -up (see the row-case loop above: `kFloorTopZ - halfExtent.z`
// lifts a shape off the floor), so hover height subtracts further.
inline float hoverSweepZ(float height) {
    return floorTopZ() - sdfBottomZOffset(kHoverSweepShapeType, kHoverSweepShapeParams) - height;
}

inline void createHoverSweepCube() {
    sceneState().hoverSweepCube_ = createVoxelPoolShape(
        vec3(kHoverSweepXY.x, kHoverSweepXY.y, hoverSweepZ(kHoverSweepHeights[0])),
        kHoverSweepShapeType,
        kHoverSweepShapeParams,
        Color{200, 90, 90, 255},
        kHoverSweepVoxelHalfExtent
    );
}

// Shared by createLights and the --light-boundary-sweep / --light-domain-matrix
// shot builders so their world-space pans stay relative to where the emissive
// light actually is.
inline constexpr vec3 kEmissiveLightPos{24.0f, 6.0f, -2.0f};

inline void
addLight(const char *rowName, const char *help, vec3 position, const C_LightSource &light) {
    const EntityId entity = IREntity::createEntity(C_LocalTransform{position}, light);
    sceneState().lights_.push_back({rowName, help, entity, light.intensity_, light.radius_});
}

inline void createLights(const DemoConfig &config) {
    IRRender::setSunDirection(config.sunDirection_);
    IRRender::setSunIntensity(config.sunIntensity_);
    IRRender::setSunAmbient(config.sunAmbient_);
    IRRender::setSunShadowsEnabled(config.sunShadowsEnabled_);
    IRRender::setAOEnabled(config.aoEnabled_ && !sceneState().cliDisableAO_);

    if (config.addDirectional_) {
        addLight(
            "Directional light",
            "Turns the sun to a new direction. Off leaves only ambient light.",
            vec3(0.0f),
            C_LightSource{
                LightType::DIRECTIONAL,
                IRColors::kWhite,
                config.directionalOverrideIntensity_,
                static_cast<std::uint8_t>(0),
                config.directionalOverrideDirection_,
                45.0f,
                config.directionalOverrideAmbient_
            }
        );
    }

    if (config.addEmissive_) {
        addLight(
            "Emissive light",
            "Blue glow at the middle of the floor.",
            kEmissiveLightPos,
            C_LightSource{
                LightType::EMISSIVE,
                Color{80, 210, 255, 255},
                2.0f,
                static_cast<std::uint8_t>(28)
            }
        );
    }

    if (config.addPoint_) {
        addLight(
            "Point light",
            "Orange light at the front edge. It shines in every direction.",
            vec3(34.0f, -7.0f, -1.0f),
            C_LightSource{
                LightType::POINT,
                Color{255, 150, 80, 255},
                2.2f,
                static_cast<std::uint8_t>(34)
            }
        );
    }

    if (config.addSpot_) {
        // Mounted just above the shapes (up is -z here; floor top ≈ z 3, shape
        // tops ≈ z -3) and aimed straight down, so the winning-light-ID cone
        // casts a clean circular pool with a soft rim onto the floor —
        // the unambiguous "cone, not a sphere" demonstration. Mounted close
        // (~14 voxels up) so the Manhattan-falloff residual is still strong at
        // the floor (alpha ≈ 0.55) instead of decaying to near-dark over the
        // 32-step propagate budget.
        addLight(
            "Spot light",
            config.addEmissive_ ? "Purple cone aimed at the floor. The emissive light outshines it."
                                : "Purple cone of light aimed straight down at the floor.",
            vec3(24.0f, 6.0f, -11.0f),
            C_LightSource{
                LightType::SPOT,
                Color{210, 90, 255, 255},
                1.6f,
                static_cast<std::uint8_t>(32),
                vec3(0.0f, 0.0f, 1.0f),
                44.0f
            }
        );
    }
    if (config.localLightsFn_) {
        config.localLightsFn_();
    }
}

inline void initEntities(const DemoConfig &config) {
    configureCanvases(config.enableFog_);
    if (config.geometryFn_) {
        config.geometryFn_();
    } else {
        createGeometry();
    }
    if (sceneState().hoverSweep_) {
        createHoverSweepCube();
    }
    createLights(config);

    if (config.enableFog_) {
        IRPrefab::Fog::revealRadius(24, 6, 42);
    }

    IRRender::setHDREnabled(config.hdrEnabled_);
    IRRender::setExposure(config.exposure_);
    IRRender::setSkyIntensity(config.skyIntensity_);
    IRRender::setSkyColor(config.skyColor_);

    IRRender::setDebugOverlay(
        sceneState().cliOverlay_ == IRRender::DebugOverlayMode::NONE ? config.overlay_
                                                                     : sceneState().cliOverlay_
    );

    if (isShowcase()) {
        registerSettings(sceneState().lights_);
    }
}

inline void initCommands() {
    if (isShowcase()) {
        IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    } else {
        IRPrefab::Camera::registerStandardKeyboardCommands();
    }
    IRCommand::registerCaptureCommands();
    // Culling-minimap visibility toggle. F11 matches shape_debug's
    // binding.
    IRCommand::createCommand<IRCommand::TOGGLE_CULLING_MINIMAP>(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kKeyButtonF11
    );
    if (isShowcase()) {
        IRPrefab::Presentation::registerCommands();
    }
}

// DOMAIN-STATE emission hook: `AutoScreenshotConfig::onCaptureFrame_`
// callback wired below. Fires once per shot, on the settled capture frame,
// after the frame's render systems (including COMPUTE_LIGHT_VOLUME) have
// already run — so every value read here reflects what was actually
// rendered. Emits one machine-readable log line per shot (the same
// `IR_LOG_INFO` precedent as the `GUI-ASSERT` lines in
// `gui_test_assertions.hpp`) for the light-verify harness to
// parse; format is the contract, so changing it means updating every parser.
//
// Main canvas only (matches the minimap's scope) — `lightGatherRecords`
// already reads back COMPUTE_LIGHT_VOLUME's own per-canvas gather, so a
// multi-canvas demo would need one call per canvas; none of the lighting
// demos have more than the main canvas today.
inline void logDomainState(int shotIndex) {
    const char *label = (sceneState().activeShots_ != nullptr)
                            ? sceneState().activeShots_[shotIndex].label_
                            : "unknown";

    const ivec3 anchor = IRRender::getLightAnchorFreeze().anchor_;
    const ivec3 windowLo = anchor - ivec3(kLightVolumeHalfExtent);
    const ivec3 windowHi = anchor + ivec3(kLightVolumeHalfExtent - 1);

    std::string lights = "[";
    const auto &records =
        IRSystem::lightGatherRecords(IRSystem::findSystem(IRSystem::COMPUTE_LIGHT_VOLUME));
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto &r = records[i];
        const char *state =
            r.state_ == IRSystem::LightGatherState::SEEDED_FULL           ? "SEEDED_FULL"
            : r.state_ == IRSystem::LightGatherState::BOUNDARY_DISCOUNTED ? "BOUNDARY_DISCOUNTED"
            : r.state_ == IRSystem::LightGatherState::BOUNDARY_RELOCATED  ? "BOUNDARY_RELOCATED"
            : r.state_ == IRSystem::LightGatherState::SKIPPED_OCCLUDED    ? "SKIPPED_OCCLUDED"
                                                                          : "SKIPPED";
        char entry[64];
        std::snprintf(
            entry,
            sizeof(entry),
            "%s%llu:%s:%.3f",
            i == 0 ? "" : ",",
            static_cast<unsigned long long>(r.entity_),
            state,
            r.residual_
        );
        lights += entry;
    }
    lights += "]";

    const auto &gpu = IRRender::gpuStageTiming();
    IR_LOG_INFO(
        "DOMAIN-STATE shot={} anchor={},{},{} window={},{},{}..{},{},{} lights={} "
        "feeder={:.1f},{:.1f}..{:.1f},{:.1f} casters={}",
        label,
        anchor.x,
        anchor.y,
        anchor.z,
        windowLo.x,
        windowLo.y,
        windowLo.z,
        windowHi.x,
        windowHi.y,
        windowHi.z,
        lights,
        gpu.shadowFeederMin_.x,
        gpu.shadowFeederMin_.y,
        gpu.shadowFeederMax_.x,
        gpu.shadowFeederMax_.y,
        gpu.worldPlacedCasterCount_
    );

    // --hover-sweep: reposition the cube for the NEXT shot here,
    // not the current one — this hook fires right after the current shot's
    // screenshot is requested, and the cycling system takes one more tick to
    // advance currentShot_ before it starts the next shot's settle window
    // (engine/video/src/auto_screenshot.cpp), so the move lands a full settle
    // window ahead of the next capture.
    if (sceneState().hoverSweep_) {
        constexpr int n = sizeof(kHoverSweepHeights) / sizeof(kHoverSweepHeights[0]);
        const int nextIndex = shotIndex + 1;
        if (nextIndex < n) {
            IREntity::setComponent(
                sceneState().hoverSweepCube_,
                C_LocalTransform{vec3(
                    kHoverSweepXY.x,
                    kHoverSweepXY.y,
                    hoverSweepZ(kHoverSweepHeights[nextIndex])
                )}
            );
        }
    }
}

// The default view goes last, so a harness reaches it at capture offset -1
// whatever table it follows. The sweep tables stay as they are: every shot in
// them needs a light-verify baseline.
inline void
appendDefaultView(IRVideo::AutoScreenshotConfig &screenshotConfig, const DemoConfig &config) {
    std::vector<IRVideo::AutoScreenshotShot> &shots = sceneState().showcaseShots_;
    shots.assign(screenshotConfig.shots_, screenshotConfig.shots_ + screenshotConfig.numShots_);
    shots.push_back(defaultView(config));
    screenshotConfig.shots_ = shots.data();
    screenshotConfig.numShots_ = static_cast<int>(shots.size());
}

inline void initSystems(const DemoConfig &config) {
    if (isShowcase()) {
        IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());
    }

    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate(
        {.omit_ = {
             IRSystem::LOD_UPDATE,
             IRSystem::REBUILD_GRID_VOXELS,
             IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
         }}
    );
    for (IRSystem::SystemId system : IRPrefab::Fog::revealSystems()) {
        IRSystem::insertBefore(updatePipeline, IRSystem::UPDATE_VOXEL_SET_CHILDREN, system);
    }
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    std::vector<IRPrefab::Pipeline::Stage> litStages = {
        IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>(),
    };
    if (config.enableFog_) {
        litStages.push_back(IRPrefab::Pipeline::stage<IRSystem::FOG_TO_TRIXEL>());
    }
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::worldRender(litStages));

    // Demo-supplied tick (e.g. animated sun direction). Runs first in the
    // render pipeline so subsequent systems pick up the updated state.
    if (config.tickFn_) {
        IRSystem::SystemId tickId =
            IRSystem::createFrameSystem("LightingDemoTick", [tick = config.tickFn_]() { tick(); });
        renderPipeline.push_front(tickId);
    }

    // The perf-stats overlay burns live wall-clock FPS / GPU-stage timings
    // into the frame. Those digits are non-deterministic (RENDER deltaTime and
    // the GPU timer queries are wall-clock), so leaving the overlay on during an
    // --auto-screenshot capture would pollute a render-verify baseline and flake
    // its pixel-diff run-to-run. Suppress it while capturing; a fixture's
    // interactive and headless timing runs (sceneState().autoWarmupFrames_ == 0)
    // still get it. A showcase never does: its viewer has the suite's frame-rate
    // readout, and raw stage rows would cover the settings menu.
    if (sceneState().autoWarmupFrames_ == 0 && !isShowcase()) {
        renderPipeline.push_back(IRSystem::createSystem<IRSystem::PERF_STATS_OVERLAY>());
    }
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    std::vector<IRPrefab::Pipeline::Stage> presentStages = {
        IRPrefab::Pipeline::stage<IRSystem::DEBUG_OVERLAY>(),
    };
    if (isShowcase()) {
        renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
        presentStages.push_back(IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>());
    }
    auto presentTail = IRPrefab::Pipeline::present({.with_ = presentStages});
    // The minimap draws through the IRDebug queue; DEBUG_OVERLAY flushes and clears it.
    IRSystem::insertBefore(
        presentTail,
        IRSystem::DEBUG_OVERLAY,
        IRSystem::System<IRSystem::DEBUG_CULLING_MINIMAP>::create({
            // The minimap reads these systems' own state back — per-light
            // gather records and world-placed casters.
            .lightVolumeSystemId_ = IRSystem::findSystem(IRSystem::COMPUTE_LIGHT_VOLUME),
            .bakeSunShadowSystemId_ = IRSystem::findSystem(IRSystem::BAKE_SUN_SHADOW_MAP),
        })
    );
    renderPipeline.splice(renderPipeline.end(), presentTail);
    // A live debug aid: never in a capture, and hidden in a showcase until F11
    // asks for it. A fixture's interactive run opens with it.
    IRRender::setCullingMinimapEnabled(sceneState().autoWarmupFrames_ == 0 && !isShowcase());

    if (sceneState().autoWarmupFrames_ > 0) {
        IRVideo::AutoScreenshotConfig screenshotConfig{};
        screenshotConfig.warmupFrames_ = sceneState().autoWarmupFrames_;
        screenshotConfig.settleFrames_ = 3;
        if (sceneState().hoverSweep_) {
            constexpr std::size_t n = sizeof(kHoverSweepHeights) / sizeof(kHoverSweepHeights[0]);
            const vec2 hoverCameraIso =
                -IRMath::pos3DtoPos2DIso(vec3(kHoverSweepXY.x, kHoverSweepXY.y, 0.0f));
            sceneState().hoverSweepShots_.build(
                n,
                [&](std::size_t) {
                    return IRVideo::AutoScreenshotShot{4.0f, hoverCameraIso, 0.0f};
                },
                [](std::size_t i, char *buf, std::size_t size) {
                    std::snprintf(
                        buf,
                        size,
                        "hover_h%03d",
                        static_cast<int>(kHoverSweepHeights[i])
                    );
                }
            );
            screenshotConfig.shots_ = sceneState().hoverSweepShots_.shots_.data();
            screenshotConfig.numShots_ =
                static_cast<int>(sceneState().hoverSweepShots_.shots_.size());
        } else if (sceneState().lightDomainMatrix_) {
            // Zoom x yaw x pan-distance domain matrix. Pan reuses the boundary
            // sweep's calibration (see kSweepDistances below): in-window,
            // clamped-edge band, and out-of-reach. Bounded to 4x3x3 = 36 shots
            // (light-verify's own budget note: keep the matrix under ~45).
            constexpr float kMatrixZooms[] = {1.0f, 2.0f, 4.0f, 8.0f};
            constexpr float kMatrixYawDegrees[] = {0.0f, 30.0f, 45.0f};
            constexpr float kMatrixPanDistances[] = {0.0f, 70.0f, 110.0f};
            constexpr const char *kMatrixPanNames[] = {"inwin", "band", "beyond"};
            constexpr std::size_t kNumYaws =
                sizeof(kMatrixYawDegrees) / sizeof(kMatrixYawDegrees[0]);
            constexpr std::size_t kNumPans =
                sizeof(kMatrixPanDistances) / sizeof(kMatrixPanDistances[0]);
            constexpr std::size_t kNumZooms = sizeof(kMatrixZooms) / sizeof(kMatrixZooms[0]);
            sceneState().domainMatrixShots_.build(
                kNumZooms * kNumYaws * kNumPans,
                [&](std::size_t i) {
                    const std::size_t zoomIdx = i / (kNumYaws * kNumPans);
                    const std::size_t rem = i % (kNumYaws * kNumPans);
                    const std::size_t yawIdx = rem / kNumPans;
                    const std::size_t panIdx = rem % kNumPans;
                    const vec3 anchorTarget = vec3(
                        kEmissiveLightPos.x + kMatrixPanDistances[panIdx],
                        kEmissiveLightPos.y,
                        0.0f
                    );
                    return IRVideo::AutoScreenshotShot{
                        kMatrixZooms[zoomIdx],
                        -IRMath::pos3DtoPos2DIso(anchorTarget),
                        IRMath::radians(kMatrixYawDegrees[yawIdx])
                    };
                },
                [&](std::size_t i, char *buf, std::size_t size) {
                    const std::size_t zoomIdx = i / (kNumYaws * kNumPans);
                    const std::size_t rem = i % (kNumYaws * kNumPans);
                    const std::size_t yawIdx = rem / kNumPans;
                    const std::size_t panIdx = rem % kNumPans;
                    std::snprintf(
                        buf,
                        size,
                        "domain_z%d_yaw%d_%s",
                        static_cast<int>(kMatrixZooms[zoomIdx]),
                        static_cast<int>(kMatrixYawDegrees[yawIdx]),
                        kMatrixPanNames[panIdx]
                    );
                }
            );
            screenshotConfig.shots_ = sceneState().domainMatrixShots_.shots_.data();
            screenshotConfig.numShots_ =
                static_cast<int>(sceneState().domainMatrixShots_.shots_.size());
        } else if (sceneState().lightBoundarySweep_) {
            // World-X distances from the emissive light to the camera anchor.
            // With the light's radius r and the volume half-extent 64:
            // 0/40 stay in-window (identical full-strength field), 70 seeds
            // the clamped edge at residual 1 − 6·step, 88 at 1 − 24·step,
            // and 110 is out of residual reach (correctly dark).
            constexpr float kSweepDistances[] = {0.0f, 40.0f, 70.0f, 88.0f, 110.0f};
            sceneState().boundarySweepShots_.build(
                sizeof(kSweepDistances) / sizeof(kSweepDistances[0]),
                [&](std::size_t i) {
                    const vec3 anchorTarget =
                        vec3(kEmissiveLightPos.x + kSweepDistances[i], kEmissiveLightPos.y, 0.0f);
                    return IRVideo::AutoScreenshotShot{
                        2.0f,
                        -IRMath::pos3DtoPos2DIso(anchorTarget),
                        0.0f
                    };
                },
                [&](std::size_t i, char *buf, std::size_t size) {
                    std::snprintf(
                        buf,
                        size,
                        "light_boundary_d%03d",
                        static_cast<int>(kSweepDistances[i])
                    );
                }
            );
            screenshotConfig.shots_ = sceneState().boundarySweepShots_.shots_.data();
            screenshotConfig.numShots_ =
                static_cast<int>(sceneState().boundarySweepShots_.shots_.size());
        } else if (config.shots_ != nullptr) {
            // Per-demo shot table (e.g. the spot demo's yaw sweep).
            screenshotConfig.shots_ = config.shots_;
            screenshotConfig.numShots_ = config.numShots_;
        } else {
            IRVideo::setAutoScreenshotShots(screenshotConfig, kShots);
        }
        const bool sweeping = sceneState().hoverSweep_ || sceneState().lightDomainMatrix_ ||
                              sceneState().lightBoundarySweep_;
        if (isShowcase() && !sweeping) {
            appendDefaultView(screenshotConfig, config);
        }
        sceneState().activeShots_ = screenshotConfig.shots_;
        screenshotConfig.onCaptureFrame_ = &logDomainState;
        renderPipeline.push_back(IRVideo::createAutoScreenshotSystem(screenshotConfig));
    }
    if (isShowcase()) {
        IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);
    }

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

} // namespace detail

inline int run(int argc, char **argv, const DemoConfig &config) {
    detail::registerArgs();
    IREngine::init(argc, argv);
    detail::readArgs();
    IR_LOG_INFO("Starting creation: {}", config.name_);
    IREngine::enableFrameTiming(true);
    detail::initSystems(config);
    detail::initCommands();
    detail::initEntities(config);
    if (detail::sceneState().initialZoom_ > 0.0f) {
        IRRender::setCameraZoom(detail::sceneState().initialZoom_);
    } else if (detail::isShowcase()) {
        IRPrefab::Presentation::applyDefaultView(detail::defaultView(config));
    }
    IREngine::gameLoop();
    return 0;
}

} // namespace IRLightingDemo

#endif /* LIGHTING_DEMO_SCENE_H */
