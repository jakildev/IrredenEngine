#include "shape_debug_args.hpp"

#include <irreden/ir_args.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/common/settings_registry.hpp>
#include <irreden/common/sim_clock.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace IRShapeDebug {
namespace {

// The one scene a run builds and captures. readCliArgs resolves it from
// kSceneSelectors before engine init and rejects a command line naming more
// than one selector, so initEntities and initSystems dispatch on this value
// alone. Modifiers (--viewport-lod-swap, --gather-filter-fixture, the camera
// sweeps, the glitch and post-effects fixtures) refine a scene and are not
// selectors.
// Keep CONTINUOUS_ZOOM_GUI_TEST the last enumerator.
constexpr int kSceneCount = static_cast<int>(Scene::CONTINUOUS_ZOOM_GUI_TEST) + 1;

enum class SelectorKind {
    FLAG,         // a bare switch
    VALUE,        // a value-taking arg, selected when given
    ENUM_NOT_OFF, // an enum arg whose "off" value selects nothing
};

struct SceneSelector {
    const char *flag_;
    Scene scene_;
    SelectorKind kind_;
};

constexpr std::array kSceneSelectors{
    SceneSelector{"--rotation-pick-test", Scene::ROTATION_PICK, SelectorKind::ENUM_NOT_OFF},
    SceneSelector{"--sdf-voxel-scene", Scene::SDF_VOXEL, SelectorKind::ENUM_NOT_OFF},
    SceneSelector{"--moving-caster", Scene::MOVING_CASTER, SelectorKind::FLAG},
    SceneSelector{"--voxel-entity-cube", Scene::VOXEL_ENTITY_CUBE, SelectorKind::FLAG},
    SceneSelector{"--native-text-sample", Scene::NATIVE_TEXT_SAMPLE, SelectorKind::FLAG},
    SceneSelector{"--native-text-fallback", Scene::NATIVE_TEXT_FALLBACK, SelectorKind::FLAG},
    SceneSelector{"--text-size-sample", Scene::TEXT_SIZE_SAMPLE, SelectorKind::FLAG},
    SceneSelector{"--voxel-text-sample", Scene::VOXEL_TEXT_SAMPLE, SelectorKind::FLAG},
    SceneSelector{"--canvas-image-sample", Scene::CANVAS_IMAGE_SAMPLE, SelectorKind::FLAG},
    SceneSelector{
        "--framebuffer-image-sample", Scene::FRAMEBUFFER_IMAGE_SAMPLE, SelectorKind::FLAG
    },
    SceneSelector{"--image-rotation-sample", Scene::IMAGE_ROTATION_SAMPLE, SelectorKind::FLAG},
    SceneSelector{"--viewport-portrait", Scene::VIEWPORT_PORTRAIT, SelectorKind::FLAG},
    SceneSelector{"--ao-contact-probe", Scene::AO_CONTACT_PROBE, SelectorKind::FLAG},
    SceneSelector{"--cull-evict-test", Scene::CULL_EVICT_TEST, SelectorKind::FLAG},
    SceneSelector{"--lod-scene", Scene::LOD_SCENE, SelectorKind::FLAG},
    SceneSelector{"--lod-zoom-profile", Scene::LOD_ZOOM_PROFILE, SelectorKind::FLAG},
    SceneSelector{"--lod-dense-swap", Scene::LOD_DENSE_SWAP, SelectorKind::FLAG},
    SceneSelector{"--load-prefab", Scene::LOAD_PREFAB, SelectorKind::VALUE},
    SceneSelector{"--pivot-verify", Scene::PIVOT_VERIFY, SelectorKind::ENUM_NOT_OFF},
    SceneSelector{"--zoom-calibration", Scene::ZOOM_CALIBRATION, SelectorKind::FLAG},
    SceneSelector{"--zoom-sweep", Scene::ZOOM_SWEEP, SelectorKind::VALUE},
    SceneSelector{"--pivot-focus-demo", Scene::PIVOT_FOCUS_DEMO, SelectorKind::FLAG},
    SceneSelector{"--gpu-voxel-smoke", Scene::GPU_VOXEL_SMOKE, SelectorKind::FLAG},
    SceneSelector{"--gui-test", Scene::GUI_TEST, SelectorKind::FLAG},
    SceneSelector{
        "--continuous-zoom-gui-test", Scene::CONTINUOUS_ZOOM_GUI_TEST, SelectorKind::FLAG
    },
};

constexpr bool everySceneHasOneSelector() {
    for (int scene = static_cast<int>(Scene::DEFAULT) + 1; scene < kSceneCount; ++scene) {
        int count = 0;
        for (const SceneSelector &selector : kSceneSelectors) {
            count += static_cast<int>(selector.scene_) == scene ? 1 : 0;
        }
        if (count != 1) {
            return false;
        }
    }
    return kSceneSelectors.size() == static_cast<std::size_t>(kSceneCount) - 1;
}
static_assert(everySceneHasOneSelector(), "every non-default Scene needs exactly one selector");

// CLI enum values, indexed by their C++ enum. Registration and readCliArgs
// share each table, so the accepted strings and the decode cannot drift.
template <typename Enum, std::size_t N>
Enum enumFromArg(const std::array<const char *, N> &names, std::string_view value) {
    for (std::size_t i = 0; i < N; ++i) {
        if (value == names[i]) {
            return static_cast<Enum>(i);
        }
    }
    IR_ASSERT(false, "IRArgs accepted a value outside the registered enum set");
    return static_cast<Enum>(0);
}

constexpr std::array<const char *, 9> kPivotVerifyBlockNames{
    "off",
    "focus-ctr",
    "focus-off",
    "center-column",
    "center-depth",
    "background-center",
    "center-axis",
    "cursor-latch",
    "acquire-continuity",
};

constexpr std::array<const char *, 5> kRotationPickModeNames{"off", "gui", "sweep", "tie", "cube"};
constexpr std::array<const char *, 3> kSdfVoxelModeNames{"off", "direct", "baked"};
constexpr std::array<const char *, 3> kSdfVoxelPoseNames{"rest", "root", "parented"};
constexpr std::array<const char *, 3> kSdfVoxelPresentationNames{"grid", "detached", "revoxelized"};

bool sceneSelectorGiven(const IRArgs::Parser &args, const SceneSelector &selector) {
    switch (selector.kind_) {
    case SelectorKind::FLAG:
        return args.getFlag(selector.flag_);
    case SelectorKind::VALUE:
        return args.wasProvided(selector.flag_);
    case SelectorKind::ENUM_NOT_OFF:
        return args.getEnum(selector.flag_) != "off";
    }
    return false;
}

// Every given selector is counted, including one another selector's scene
// already builds, so a conflict is reported rather than resolved by order.
bool resolveScene(const IRArgs::Parser &args, ShapeDebugState &state) {
    std::string given;
    int count = 0;
    for (const SceneSelector &selector : kSceneSelectors) {
        if (!sceneSelectorGiven(args, selector)) {
            continue;
        }
        state.scene_ = selector.scene_;
        given += count == 0 ? "" : ", ";
        given += selector.flag_;
        ++count;
    }
    if (count > 1) {
        IR_LOG_ERROR("more than one scene flag: {}; pass at most one", given);
        return false;
    }
    return true;
}

// Re-apply the debug tint to every live SDF shape. `--depth-color` and
// `--checkerboard` bake their flag into `C_ShapeDescriptor` at creation; the
// flags are read by the shader every frame, so rewriting them here flips the
// tint live with no entity churn.
//
// Voxel-pool shapes (`--spin-shape-voxel`) are NOT re-tinted: their tint is
// baked into per-voxel colors by `applyCheckerboard` / `applyDepthColor`, and
// reverting needs each set's pre-tint base color, which the demo does not
// retain. The default scene is SDF, which is what these two settings drive.
void applyTintFlags(ShapeDebugState &state) {
    IREntity::forEachComponent<C_ShapeDescriptor>([&state](EntityId &, C_ShapeDescriptor &desc) {
        desc.flags_ &= ~(IRRender::SHAPE_FLAG_DEPTH_COLOR | IRRender::SHAPE_FLAG_CHECKERBOARD);
        if (state.depthColor_) {
            desc.flags_ |= IRRender::SHAPE_FLAG_DEPTH_COLOR;
        } else if (state.checkerboard_) {
            desc.flags_ |= IRRender::SHAPE_FLAG_CHECKERBOARD;
        }
    });
}

} // namespace

void registerCliArgs(ShapeDebugState &) {
    IRArgs::Parser &args = IREngine::args();
    args.numbers(
        "--shape-sample-probe",
        "Read one retained main-canvas owner at screenshot X Y on the first auto capture",
        2
    );
    args.string(
        "--shape-sample-probe-output",
        "JSON output for the first capture only",
        "shape-sample-probe.json"
    );
    args.flag("--ao-contact-probe", "Isolate a voxel inside corner and convex cube for AO");
    args.flag("--no-ao", "Disable ambient occlusion for lighting isolation");
    args.flag("--no-shadows", "Disable sun shadows for lighting isolation");
    args.flag("--no-local-lights", "Disable local lights for lighting isolation");
    args.flag(
        "--surface-lighting",
        "Force continuous per-axis surface lighting on (the default without a fog "
        "pass; overrides IR_PERAXIS_SURFACE_LIGHTING=0)"
    );
    args.flag("--depth-color", "Tint each voxel by local iso-depth (front=red, back=blue)");
    args.flag("--checkerboard", "Tint alternating voxels darker (flickers; off by default)");
    args.flag("--occlusion-cull", "Enable exact current-frame cardinal voxel occlusion culling");
    args.flag("--no-occlusion-cull", "Disable cardinal voxel occlusion culling");
    args.flag("--gpu-voxel-smoke", "Spawn one cube routed through the GPU voxel-position prepass");
    args.flag("--pivot-focus-demo", "Yaw sweep pinning the pivot on a tall pillar (#1921)");
    args.flag("--skin-smoke", "Spawn one 2-bone rigged voxel bar skinned via binding-17 (#1605)");
    args.flag(
        "--voxel-entity-cube",
        "Replace the scene + capture table with a cube of single-voxel entities beside its "
        "voxel-set twin, captured at inter-cardinal yaws; needs --auto-screenshot"
    );
    args.flag(
        "--moving-caster",
        "Voxel cube over a voxel floor, falling a quarter voxel per capture shot"
    );
    args.flag(
        "--lod-scene",
        "Shared prefab assets, resident/lazy parts and moving attached LOD variants"
    );
    args.enumValue(
        "--sdf-voxel-scene",
        "Matched lit primitives using direct SDF or baked ordinary voxel assets",
        kSdfVoxelModeNames,
        "off"
    );
    args.flag("--sdf-voxel-blockers", "Add external voxel casters to --sdf-voxel-scene");
    args.enumValue(
        "--sdf-voxel-pose",
        "SDF/voxel subjects at rest or at equivalent rotated root/parented poses",
        kSdfVoxelPoseNames,
        "rest"
    );
    args.enumValue(
        "--sdf-voxel-presentation",
        "Baked occupancy presentation: shared GRID, rigid source faces, or detached revoxelization",
        kSdfVoxelPresentationNames,
        "grid"
    );
    args.integer("--sdf-voxel-density", "Authored bake samples per world cell (1 or 2)", 1);
    args.integer("--sdf-voxel-copies", "Repeated four-subject groups (1, 4, or 16)", 1);
    args.flag("--sdf-voxel-overlap", "Overlap repeated subject groups instead of spacing them");
    args.flag("--sdf-voxel-motion", "Continuously rotate roots or their shared parent");
    args.enumValue(
        "--glitch-test",
        "Framebuffer glitch fixture "
        "(none|standard-off|off|tear|hold|split|bars|cells|depth-tear|depth-hold|hold-divisor|all)",
        {"none",
         "standard-off",
         "off",
         "tear",
         "hold",
         "split",
         "bars",
         "cells",
         "depth-tear",
         "depth-hold",
         "hold-divisor",
         "all"},
        "none"
    );
    args.enumValue(
        "--post-effects-test",
        "Framebuffer post-effects fixture (none|standard-off|off|blur|bloom|grade|all)",
        {"none", "standard-off", "off", "blur", "bloom", "grade", "all"},
        "none"
    );
    args.enumValue(
        "--glitch-subject-test",
        "Canvas-space subject glitch fixture (none|standard-off|off|tear|hold|split|echo|dissolve|"
        "depth|spill-far-off|spill-far-on|spill-near-off|spill-near-on|choreography|all)",
        {"none",
         "standard-off",
         "off",
         "tear",
         "hold",
         "split",
         "echo",
         "dissolve",
         "depth",
         "spill-far-off",
         "spill-far-on",
         "spill-near-off",
         "spill-near-on",
         "choreography",
         "all"},
        "none"
    );
    args.number(
        "--glitch-subject-yaw",
        "Camera Z-yaw in degrees for the subject-glitch fixture (0 or 22.5)",
        0.0f
    );
    args.flag("--pan-sweep", "Fine fixed-yaw camera-pan jitter sweep (#1944)");
    args.flag("--yaw-sweep", "Fine fixed-position camera-yaw jitter sweep (#1944)");
    args.number("--yaw-sweep-lo", "First --yaw-sweep yaw in radians", 0.05f);
    args.number("--yaw-sweep-hi", "Last --yaw-sweep yaw in radians", 0.70f);
    args.enumValue(
        "--pivot-verify",
        "Rotation-pivot invariance sweep block "
        "(off|focus-ctr|focus-off|center-column|center-depth|background-center|center-axis"
        "|cursor-latch|acquire-continuity)",
        kPivotVerifyBlockNames,
        "off"
    );
    args.flag(
        "--pivot-verify-sdf",
        "Render the --pivot-verify probe via the SDF solver instead of the voxel pool"
    );
    args.flag(
        "--cursor-pivot-indicator",
        "Show the cursor-pivot marker at the latched point (--pivot-verify cursor-latch)"
    );
    args.number(
        "--zoom",
        "Initial camera zoom (snapped to nearest power of two unless --zoom-continuous)",
        0.0f
    );
    args.flag(
        "--zoom-continuous",
        "Put the camera on the continuous zoom policy: any zoom in range, no power-of-two snap"
    );
    args.flag(
        "--zoom-calibration",
        "Replace the scene with the continuous-zoom calibration cube (implied by --zoom-sweep)"
    );
    args.flag(
        "--gather-filter-fixture",
        "With --zoom-sweep or --zoom-calibration: the gather-filter fixture (checker bodies in "
        "each presentation, an SDF box, a touching pair, one voxel, a thin detached bar) instead "
        "of the cube"
    );
    args.numbers(
        "--zoom-sweep",
        "Zoom sweep <from> <to> <count> on the calibration cube at a fixed off-origin camera; "
        "add --pan-sweep to pan across it as well; needs --auto-screenshot",
        3
    );
    args.flag(
        "--continuous-zoom-gui-test",
        "Replace the capture table with the fractional-zoom picking GUI test (continuous zoom "
        "2.5); needs --auto-screenshot"
    );
    args.enumValue(
        "--rotation-pick-test",
        "Rotating hover validation",
        kRotationPickModeNames,
        "off"
    );
    args.flag(
        "--capture-pose-write-frame",
        "With --gui-test, --continuous-zoom-gui-test or --rotation-pick-test gui, also capture "
        "the frame each shot's pose is written on"
    );
    args.flag(
        "--late-camera-write-test",
        "Write the camera between the voxel stage and the composite on scheduled frames and "
        "check the overflow rejection's latch and stand-down; exits 2 on failure"
    );
    args.string("--debug-overlay", "Debug overlay mode (e.g. none, depth, normals)", "none");
    args.number("--yaw", "Initial camera Z-yaw in radians", 0.0f);
    args.flag(
        "--pivot-origin",
        "Force the legacy world-origin Z-yaw pivot; interactive orbit switches to camera center"
    );
    args.flag("--cull-validate", "Frozen-cull free-fly validation sweep (#1438)");
    args.string(
        "--load-prefab",
        "Replace the scene + capture table with this prefab manifest (exe-relative path) "
        "spawned at the origin, captured at zoom 1x / 4x / 16x; needs --auto-screenshot",
        ""
    );
    args.string(
        "--load-vxs",
        "Path to a DENSE-mode .vxs to load and render alongside fixtures (a "
        "<base>_frame_<N>.vxs path loads the whole animation)",
        ""
    );
    args.number(
        "--vxs-frame",
        "Pin the loaded .vxs animation to this frame instead of playing "
        "it back (#766)",
        -1.0f
    );
    args.optionalInt(
        "--spin-yaw",
        "Drive camera Z-yaw (deg/sec live, default 30; shot-count across one rotation when "
        "combined with --auto-screenshot)",
        30
    );
    args.string(
        "--spin-shape",
        "Spawn a single named shape centred at origin instead of the full fixture scene (#1922)",
        ""
    );
    args.flag("--spin-shape-voxel", "Render the --spin-shape via the voxel-pool twin, not the SDF");
    args.flag("--spin-shape-floor", "Add an isolated floor receiver to --spin-shape");
    args.flag(
        "--gui-test",
        "Replace the capture table with the headless help-overlay GUI test (#2550); "
        "needs --auto-screenshot"
    );
    args.flag(
        "--cull-evict-test",
        "Replace the scene + capture table with the #2830 cull-invalidation fixture: two "
        "occupancy poses alternated in place at a fixed cardinal camera; needs --auto-screenshot"
    );
    args.flag(
        "--lod-dense-swap",
        "Replace the scene + capture table with two co-located DENSE voxel sets on disjoint LOD "
        "bands, captured on either side of the swap; needs --auto-screenshot"
    );
    args.flag(
        "--lod-zoom-profile",
        "Replace the scene + capture table with the authored LOD threshold / hysteresis fixture: "
        "variant pairs in every output mode under fractional zoom, plus two portraits; needs "
        "--auto-screenshot"
    );
    args.flag(
        "--viewport-portrait",
        "Replace the scene + capture table with the secondary-viewport fixture: a world cube at "
        "zoom 1 and its GUI-pinned portrait at zoom 16"
    );
    args.flag(
        "--text-size-sample",
        "Replace the scene + capture table with both GUI glyph sets side by side: the character "
        "sheet and one of each text widget per size, over an empty world"
    );
    args.flag(
        "--native-text-sample",
        "Draw exact 12/24 px BDF strikes and an opaque-cover ordering fixture"
    );
    args.flag(
        "--native-text-fallback",
        "Draw bitmap and outline text through both fallback directions"
    );
    args.integer(
        "--text-scale",
        "Pin native text at this whole text scale (0 follows the display; -1 keeps the config)",
        -1
    );
    args.flag(
        "--voxel-text-sample",
        "Replace the scene + capture table with isometric voxel GUI text in each facing and "
        "face-colour style, over an empty world"
    );
    args.flag(
        "--canvas-image-sample",
        "Replace the scene + capture table with canvas-draw images: the probe image whole, "
        "cropped, as mosaics and posterized, and one behind a world cube under voxel text"
    );
    args.flag(
        "--canvas-image-pan",
        "With --canvas-image-sample, stretch the centre image over the whole canvas and move its "
        "crop every frame"
    );
    args.string(
        "--canvas-image-file",
        "With --canvas-image-sample, the image file to draw (exe-relative or absolute path)",
        ""
    );
    args.flag(
        "--recorder-frame-probe",
        "With --auto-record <N>: number every render's picture, pulse the framebuffer glitch "
        "pass, and check that each recorded frame holds its own render (exit 0 PASS / 2 FAIL)"
    );
    args.flag(
        "--framebuffer-image-sample",
        "Replace the scene + capture table with images drawn into the main framebuffer per "
        "framebuffer pixel: a fine-detail probe beside its canvas-draw copy, a mosaic, a "
        "posterized tint, one behind a world cube under canvas text and two in front of it"
    );
    args.flag(
        "--image-rotation-sample",
        "Replace the scene + capture table with turned images: the probe at several angles on a "
        "canvas-draw layer and again on the framebuffer path, and three overlapping turned "
        "images behind a world cube"
    );
    args.numbers(
        "--framebuffer-size",
        "Resize the logical window to produce the requested framebuffer width and height",
        2
    );
    args.flag(
        "--viewport-lod-swap",
        "With --viewport-portrait: the subject is a coarse/fine pair on disjoint LOD bands; the "
        "world draws the coarse variant and the portrait the fine one"
    );
    args.number(
        "--viewport-yaw",
        "Z-yaw in radians of the --viewport-portrait camera (the world camera is unaffected)",
        0.0f
    );
}

// Absent value flags preserve the demo defaults. This runs before World
// construction so invalid combinations cannot leave a partially initialized engine.
bool readCliArgs(ShapeDebugState &state) {
    const IRArgs::Parser &args = IREngine::args();
    if (!resolveScene(args, state)) {
        return false;
    }

    state.shapeSampleProbe_ = args.wasProvided("--shape-sample-probe");
    if (state.shapeSampleProbe_) {
        const auto &pixel = args.getFloats("--shape-sample-probe");
        // Stay inside exactly representable integer float coordinates before conversion.
        if (pixel[0] >= 0 && pixel[1] >= 0 && pixel[0] < 16777216 && pixel[1] < 16777216 &&
            IRMath::floor(pixel[0]) == pixel[0] && IRMath::floor(pixel[1]) == pixel[1])
            state.shapeSampleProbePixel_ = ivec2(pixel[0], pixel[1]);
        state.shapeSampleProbeOutput_ = args.getString("--shape-sample-probe-output");
    }
    state.autoWarmupFrames_ = args.autoScreenshotWarmupFrames();
    state.autoRecordFrames_ = args.autoRecordFrames();
    state.depthColor_ = args.getFlag("--depth-color");
    state.checkerboard_ = args.getFlag("--checkerboard");
    state.occlusionCull_ = args.getFlag("--occlusion-cull");
    state.skinSmoke_ = args.getFlag("--skin-smoke");
    state.glitchMode_ = IRShapeDebug::GlitchFixture::info(args.getEnum("--glitch-test")).mode_;
    state.postEffectsMode_ =
        IRShapeDebug::PostEffectsFixture::info(args.getEnum("--post-effects-test")).mode_;
    state.glitchSubject_.mode_ =
        IRShapeDebug::GlitchSubjectFixture::info(args.getEnum("--glitch-subject-test")).mode_;
    state.glitchSubject_.yawDegrees_ = args.getFloat("--glitch-subject-yaw");
    if (state.glitchSubject_.yawDegrees_ != 0.0f) {
        state.initialYawRadians_ = IRMath::radians(state.glitchSubject_.yawDegrees_);
    }
    state.panSweep_ = args.getFlag("--pan-sweep");
    state.yawSweep_ = args.getFlag("--yaw-sweep");
    state.yawSweepLo_ = args.getFloat("--yaw-sweep-lo");
    state.yawSweepHi_ = args.getFloat("--yaw-sweep-hi");
    state.pivotVerifyBlock_ =
        enumFromArg<PivotVerifyBlock>(kPivotVerifyBlockNames, args.getEnum("--pivot-verify"));
    state.pivotVerifySdf_ = args.getFlag("--pivot-verify-sdf");
    state.textScale_ = args.getInt("--text-scale");
    state.canvasImagePan_ = args.getFlag("--canvas-image-pan");
    state.recorderFrameProbe_ = args.getFlag("--recorder-frame-probe");
    if (args.wasProvided("--canvas-image-file")) {
        state.canvasImagePath_ = args.getString("--canvas-image-file");
    }
    if (args.wasProvided("--framebuffer-size")) {
        const std::vector<float> &size = args.getFloats("--framebuffer-size");
        if (size[0] > 0.0f && size[1] > 0.0f && IRMath::floor(size[0]) == size[0] &&
            IRMath::floor(size[1]) == size[1]) {
            state.requestedFramebufferSize_ = ivec2(size[0], size[1]);
        }
    }
    state.viewportLodSwap_ =
        state.scene_ == Scene::VIEWPORT_PORTRAIT && args.getFlag("--viewport-lod-swap");
    state.cursorPivotIndicator_ = args.getFlag("--cursor-pivot-indicator");
    state.capturePoseWriteFrame_ = args.getFlag("--capture-pose-write-frame");
    state.lateCameraWriteTest_ = args.getFlag("--late-camera-write-test");
    state.rotationPickMode_ =
        enumFromArg<RotationPickMode>(kRotationPickModeNames, args.getEnum("--rotation-pick-test"));
    state.sdfVoxelMode_ =
        enumFromArg<SdfVoxelMode>(kSdfVoxelModeNames, args.getEnum("--sdf-voxel-scene"));
    state.sdfVoxelPose_ = enumFromArg<IRShapeDebug::SdfVoxelScene::Pose>(
        kSdfVoxelPoseNames,
        args.getEnum("--sdf-voxel-pose")
    );
    state.sdfVoxelPresentation_ = enumFromArg<IRShapeDebug::SdfVoxelScene::Presentation>(
        kSdfVoxelPresentationNames,
        args.getEnum("--sdf-voxel-presentation")
    );
    state.zoomContinuous_ =
        args.getFlag("--zoom-continuous") || state.scene_ == Scene::CONTINUOUS_ZOOM_GUI_TEST;
    if (args.wasProvided("--zoom-sweep")) {
        const std::vector<float> &sweep = args.getFloats("--zoom-sweep");
        state.zoomSweepFrom_ = sweep[0];
        state.zoomSweepTo_ = sweep[1];
        state.zoomSweepCount_ = IRMath::max(2, static_cast<int>(sweep[2]));
    }
    state.gatherFilterFixture_ =
        (state.scene_ == Scene::ZOOM_CALIBRATION || state.scene_ == Scene::ZOOM_SWEEP) &&
        args.getFlag("--gather-filter-fixture");

    if (args.wasProvided("--zoom")) {
        const float zoom = args.getFloat("--zoom");
        if (zoom > 0.0f) {
            state.initialZoom_ = zoom;
        }
    }
    if (args.wasProvided("--debug-overlay")) {
        state.debugOverlay_ =
            IRRender::debugOverlayModeFromString(args.getString("--debug-overlay").c_str());
    }
    if (args.wasProvided("--yaw")) {
        const float yaw = args.getFloat("--yaw");
        state.initialYawRadians_ = yaw;
        state.initialYaw_ = yaw;
        state.initialYawSet_ = true;
    }
    state.pivotOrigin_ = args.getFlag("--pivot-origin");
    state.cullValidate_ = args.getFlag("--cull-validate");
    if (args.wasProvided("--load-prefab")) {
        state.loadPrefabPath_ = args.getString("--load-prefab");
    }
    if (args.wasProvided("--load-vxs")) {
        state.loadVxsPath_ = args.getString("--load-vxs");
    }
    if (args.wasProvided("--vxs-frame")) {
        state.vxsFrame_ = static_cast<int>(args.getFloat("--vxs-frame"));
    }
    // --spin-yaw: 0 (disabled) when absent, else the rate (30 if bare). The
    // optional value reads as an int — fractional deg/sec is truncated.
    if (args.wasProvided("--spin-yaw")) {
        state.spinYawDegPerSec_ = static_cast<float>(args.getInt("--spin-yaw"));
    }
    if (args.wasProvided("--spin-shape")) {
        state.spinShapeType_ = args.getString("--spin-shape");
    }
    state.spinShapeVoxel_ = args.getFlag("--spin-shape-voxel");
    return true;
}

void registerDemoSettings(ShapeDebugState &state) {
    IRPrefab::Settings::registerEnum(
        "ROTATION PIVOT",
        {"ORIGIN", "CAMERA CENTER"},
        [] { return static_cast<int>(IRRender::getRotationPivotMode()); },
        [](int mode) {
            IRRender::setRotationPivotMode(static_cast<IRRender::RotationPivotMode>(mode));
        },
        "Rotate around the world origin or the center of the view."
    );
    // Labels are indexed by DebugOverlayMode, so the order here is the enum's
    // order, not a display preference.
    IRPrefab::Settings::registerEnum(
        "DEBUG OVERLAY",
        {"NONE",
         "AO",
         "LIGHT LEVEL",
         "SHADOW",
         "PER AXIS ID",
         "PER AXIS ORIGIN",
         "UNLIT",
         "PER AXIS MARGIN"},
        [] { return static_cast<int>(IRRender::getDebugOverlay()); },
        [](int mode) { IRRender::setDebugOverlay(static_cast<IRRender::DebugOverlayMode>(mode)); },
        "Inspect ambient occlusion, lighting, shadows or depth."
    );
    // Depth-color and checkerboard are mutually exclusive on the CLI path
    // (if/else); the setters keep that invariant rather than letting the menu
    // reach a combination the flag path cannot express.
    IRPrefab::Settings::registerBool(
        "DEPTH COLOR",
        [&state] { return state.depthColor_; },
        [&state](bool on) {
            state.depthColor_ = on;
            if (on) {
                state.checkerboard_ = false;
            }
            applyTintFlags(state);
        },
        "Color SDF shapes by depth instead of using the checkerboard."
    );
    IRPrefab::Settings::registerBool(
        "CHECKERBOARD",
        [&state] { return state.checkerboard_; },
        [&state](bool on) {
            state.checkerboard_ = on;
            if (on) {
                state.depthColor_ = false;
            }
            applyTintFlags(state);
        },
        "Show a checkerboard on SDF shapes instead of depth colors."
    );
    // Pause is a registered setting rather than the menu's `pauseSimWhileOpen_`
    // flag: exposing it as a row makes it observable (the GUI test asserts the
    // clock actually stopped), and the two would otherwise both write the clock.
    IRPrefab::Settings::registerBool(
        "PAUSE SIMULATION",
        [] { return IRSim::isPaused(); },
        [&state](bool paused) {
            if (!paused) {
                IRSim::setTimeScale(state.timeScaleBeforePause_);
                return;
            }
            // Guarded so a redundant pause (an external writer zeroed the clock
            // first) cannot latch 0 as the rate to come back to.
            if (!IRSim::isPaused()) {
                state.timeScaleBeforePause_ = IRSim::timeScale();
            }
            IRSim::pause();
        },
        "Stop the simulation clock while keeping the camera controls active."
    );
    if (state.scene_ != Scene::GUI_TEST) {
        return;
    }
    if (state.settingsLua_ == nullptr) {
        throw std::logic_error("IRShapeDebug Lua settings binding was not installed");
    }
    auto luaSetting = state.settingsLua_->lua().safe_script(
        R"lua(
        shapeDebugLuaSetting = false
        IRSettings.registerBool(
            'LUA SETTING',
            function() return shapeDebugLuaSetting end,
            function(value) shapeDebugLuaSetting = value end,
            'Toggle the Lua test value through the settings menu.'
        )
    )lua",
        sol::script_pass_on_error
    );
    if (!luaSetting.valid()) {
        throw std::runtime_error(
            std::string{"IRShapeDebug Lua setting registration failed: "} +
            sol::error{luaSetting}.what()
        );
    }
}

const char *pivotVerifyBlockName(PivotVerifyBlock block) {
    return kPivotVerifyBlockNames[static_cast<std::size_t>(block)];
}

} // namespace IRShapeDebug
