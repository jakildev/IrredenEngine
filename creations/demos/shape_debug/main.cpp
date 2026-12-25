#include <irreden/ir_args.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/canvas_draw.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/shape_sample_probe.hpp>
#include <irreden/math/sdf.hpp>
#include <irreden/asset/voxel_set_format.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/script/prefab_api.hpp>
#include "glitch_fixture.hpp"
#include "glitch_subject_fixture.hpp"
#include "post_effects_fixture.hpp"
#include "recorder_frame_fixture.hpp"
#include "lod_scene.hpp"
#include "lod_zoom_profile_scene.hpp"
#include "sdf_voxel_scene.hpp"
#include "gui_test/gui_shot_tests.hpp"
#include "gui_test/lod_prefab_scenes.hpp"
#include "gui_test/pointer_pick_fixtures.hpp"
#include "gui_test/screen_probe.hpp"
#include "shape_debug_args.hpp"
#include "shape_debug_capture.hpp"
#include "shape_debug_state.hpp"
#include "shape_debug_verification.hpp"
#include "scenes/scenes.hpp"

#include <cstdio>
#include <iterator>
#include <stdexcept>
#include <vector>
#include <irreden/common/components/component_auto_spin_lua.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>

#include <irreden/update/systems/system_auto_spin_local_transform.hpp>
#include <irreden/update/systems/system_prefab_lod_parts.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/render/systems/system_gate_voxel_sets_by_lod.hpp>
#include <irreden/render/systems/system_entity_canvas_to_framebuffer.hpp>
#include <irreden/render/systems/system_propagate_canvas_rotation.hpp>
#include <irreden/voxel/systems/system_rebuild_detached_voxels.hpp>
#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/render/systems/system_update_voxel_positions_gpu.hpp>
#include <irreden/render/systems/system_update_joint_matrices.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_build_distance_hiz.hpp>
#include <irreden/render/systems/system_canvas_draw.hpp>
#include <irreden/render/systems/system_resolve_per_axis_screen_depth.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/systems/system_compute_light_volume.hpp>
#include <irreden/render/systems/system_debug_culling_minimap.hpp>
#include <irreden/render/systems/system_debug_overlay.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>
#include <irreden/render/systems/system_framebuffer_to_screen.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_screen_text_to_framebuffer.hpp>
#include <irreden/render/systems/system_widget_apply_text_input.hpp>
#include <irreden/render/systems/system_widget_render_text_input.hpp>
#include <irreden/render/systems/system_sprites_to_screen.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/cursor_pivot.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/perf_hud.hpp>
#include <irreden/render/settings_menu.hpp>
#include <irreden/render/text_scale_setting.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/widgets.hpp>
#include <irreden/render/components/component_text_style.hpp>
#include <irreden/render/systems/system_image_to_framebuffer.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/systems/system_auto_yaw_rotate.hpp>
#include <irreden/render/systems/system_sync_viewport_subjects.hpp>
#include <irreden/render/systems/system_viewport_to_framebuffer.hpp>

#include <irreden/common/command_suite_capture.hpp>
#include <irreden/render/commands/command_toggle_culling_freeze.hpp>
#include <irreden/render/commands/command_toggle_culling_minimap.hpp>

namespace {

using namespace IRShapeDebug;

ShapeDebugState g_state;

// The zoom-calibration cube, alone or under a zoom sweep.
bool zoomCalibrationScene() {
    return g_state.scene_ == Scene::ZOOM_CALIBRATION || g_state.scene_ == Scene::ZOOM_SWEEP;
}

// The scenes whose entity setup is the default shape set, where --spin-shape
// replaces that set with one shape.
bool spinShapeScene() {
    return g_state.scene_ == Scene::DEFAULT || g_state.scene_ == Scene::GUI_TEST ||
           g_state.scene_ == Scene::CONTINUOUS_ZOOM_GUI_TEST;
}

// The image-rotation sample draws into the framebuffer-image scene.
bool framebufferImageScene() {
    return g_state.scene_ == Scene::FRAMEBUFFER_IMAGE_SAMPLE ||
           g_state.scene_ == Scene::IMAGE_ROTATION_SAMPLE;
}

// Sim rate in effect before the PAUSE SIMULATION setting was flipped on, so
// unpausing restores it instead of hard-resetting to 1x — the contract
// `System<SETTINGS_MENU>::destroyMenu()` keeps for its own pause path, and this
// demo is the reference other creations copy the setter shape from.
// Explicit enable pairs with --no-occlusion-cull for verification.
// --skin-smoke: spawn one 2-bone rigged voxel bar skinned through the
// binding-17 bone→slot seed path, with the second joint posed off its bind
// pose. Off by default so the standard scene stays byte-identical; the visible
// bend at the bar's midpoint is direct proof the per-voxel slots route through
// the joint skin matrices (a rigid entity transform cannot bend a set).
// --pivot-origin: force RotationPivotMode::ORIGIN (the
// world-origin pivot) instead of the CAMERA_CENTER engine default. Lets the
// same panned+rotated shot list be captured in both modes for an A/B compare —
// CAMERA_CENTER pins the focused content at screen center, ORIGIN swings it in
// an arc. Off by default so the demo exercises the shipped default.
// --load-vxs <path>: load a DENSE-mode .vxs and render it alongside the built-in
// shape fixtures. Empty = not requested. When the path names one file of a
// `<base>_frame_<N>.vxs` set (what the voxel editor writes for a multi-frame
// animation), every sibling frame loads and the set plays back.
// --vxs-frame <N>: pin a multi-frame set to frame N instead of playing it back,
// so a screenshot names the pose it captured. Negative = play back.

// --spin-yaw [deg/sec]: drive the camera's Z-yaw at a constant
// rate so the cardinal/residual rebracket can be eyeballed (live) or sampled
// at N evenly-spaced angles (auto-screenshot). 0 = flag not requested.
// In auto-screenshot + spin-yaw mode, --auto-screenshot's value is
// reinterpreted as "shot count across one rotation"; default 24 → every 15°
// which hits every cardinal (0/90/180/270°) and every rebracket (45/135/...).

// --spin-shape <name>: spawn a single shape centred at the origin (so
// camera Z-yaw-about-origin keeps it screen-centred) instead of the full
// side-by-side fixture scene — the per-shape isolation the temporal-jitter
// sweep harness (scripts/dev/shape-rotate-jitter-sweep) needs. Empty = full
// scene (default, byte-identical). --spin-shape-voxel renders the voxel-pool
// twin instead of the SDF solver, so both render paths can be scored.
// Centred ROI crop attached to every --spin-shape sweep shot so the jitter
// metric decodes a small PNG per frame — a full-framebuffer 100+-frame sweep
// is otherwise minutes of pure-Python PNG decode. Sized from the live
// framebuffer at sweep-build time; one shared crop suffices because the single
// shape stays screen-centred under yaw-about-origin.

// Dynamic shot table populated at startup when --spin-yaw + --auto-screenshot
// are both set. Lives at namespace scope so the pointer handed to
// IRVideo::AutoScreenshotConfig outlives the game loop. The label strings
// are backed by a parallel buffer so each AutoScreenshotShot::label_ pointer
// remains stable.

// --cull-validate: frozen-cull free-fly validation harness. Requires
// --auto-screenshot. Builds a paired live/frozen camera sweep — a live
// (cull-tracking) pass followed by a frozen pass over the SAME poses with the
// cull pinned at a deliberately wide reference. Pairwise-diffing the on-screen
// region of cv_live_NNN vs cv_frozen_NNN proves the live cull never drops
// on-screen content under yaw + camera movement. Same stable-storage discipline
// as the spin-yaw buffers above.

// --pivot-focus-demo: spawn a tall, off-center voxel pillar and drive a
// yaw sweep that pins the camera Z-yaw pivot on the pillar's TRUE-depth center
// via AutoScreenshotShot::pivotFocusWorld_. With the focus set the pillar
// rotates in place — it stays at screen center across the whole sweep,
// including its z>0 body. Add --pivot-origin for the A/B where the z=0
// screen-center pivot swings it in an arc. Requires --auto-screenshot. Same
// stable-storage discipline as the buffers above.

const char *pivotVerifyBlockName() {
    return pivotVerifyBlockName(g_state.pivotVerifyBlock_);
}
// --capture-pose-write-frame: the GUI-test cyclers also capture the frame each
// shot's pose is written on (IRVideo::GuiTestConfig::capturePoseWriteFrame_).

// --lod-zoom-profile: see lod_zoom_profile_scene.hpp.

// --viewport-portrait: a secondary-viewport fixture. One blue voxel cube and
// one orange decoy sit in the world at zoom 1; a viewport pinned to a GUI
// rectangle on the right views only the blue cube, through its own camera at
// zoom 16. The second shot yaws the WORLD camera a quarter turn — the portrait
// must not move. The sun, ambient and albedo are the values
// scripts/render-detached-lighting-metric.py computes its expected face
// colours from, so that oracle reads the portrait region directly.
// --viewport-lod-swap (with --viewport-portrait): the subject is two co-located
// variants on disjoint LOD bands, both tagged. The world at zoom 1 draws the
// coarse orange cube; the portrait at zoom 16 draws the fine blue ball. The
// cube's edges reach past the ball, so a portrait that stacked both — its own
// tier ignored — shows an orange cube with the ball's faces inset.

// --text-scale: -1 keeps the config's text scale.

// The cover keeps a 2-texel margin round the hidden run at any text scale.
void queueNativeTextSampleCover(IRRender::RectFillScratch &scratch) {
    auto &canvas = IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui"));
    const ivec2 origin = canvas.size_ / 2 + ivec2(-80, 40);
    const IRPrefab::Text::TextSpec hidden = IRPrefab::Text::resolve(
        {.font_ = IRPrefab::Text::builtinFont(), .sizePx_ = kNativeTextHiddenSizePx}
    );
    const IRPrefab::GuiRect cover{
        origin - ivec2(2),
        IRMath::max(
            ivec2(100, 30),
            IRPrefab::Text::measure(kNativeTextHiddenRun, hidden).size_ + ivec2(4)
        )
    };
    IRRender::fillRect(
        canvas,
        cover.pos_,
        cover.size_,
        Color{40, 60, 80, 255},
        IRRender::kWidgetBackgroundDistance,
        scratch
    );
    IRPrefab::Text::queueCover(cover);
    IRPrefab::Text::queue(
        "After gj 09",
        origin + ivec2(1),
        {.font_ = IRPrefab::Text::builtinFont(), .sizePx_ = 12},
        Color{20, 255, 80, 255}
    );
}
// --text-size-sample: an empty world under both glyph sets side by side on the
// GUI canvas — LARGE in the left column, SMALL in the right. Each column is
// the full character sheet as fontSize-1 free text, then a label, a button, a
// slider with its readout, a checkbox and an open dropdown in that size.
// --voxel-text-sample: an empty world under isometric voxel GUI text — each
// facing, explicit and shaded face colours, two voxel sizes and a centred
// line.
// --canvas-image-sample: a canvas-draw layer of image draws around a world
// cube. In the centre, the image at the BEHIND depth, so the cube covers it,
// under FRONT voxel text that covers both, with an inset image painted over
// its corner. Across the top, the image whole, cropped, as a 4-texel and a
// 12-texel mosaic, and posterized under a tint.
// --canvas-image-pan stretches the centre image over the whole canvas and
// moves its crop every frame, so everything else paints over a moving image.
// --canvas-image-file draws another image file in place of the probe.

// --recorder-frame-probe: see recorder_frame_fixture.hpp.
// --framebuffer-image-sample: images drawn into the main framebuffer, one
// sample per framebuffer pixel, around a world cube. Top left, a probe of
// one-pixel detail at one framebuffer pixel per image pixel, through a
// canvas-draw layer (CANVAS) and through the framebuffer (FRAMEBUFFER): a
// layer texel is two pixels wide, so the layer's copy loses the vertical
// lines, the checker and the lettering. Top right, the colour probe on the
// framebuffer path as a mosaic and posterized under a tint. In the centre, the
// colour probe at the BEHIND depth, so the cube covers it and BEHIND canvas
// text paints over it. Over the cube's corner, a crop and a tinted copy at the
// FRONT depth, the later call on top where they meet, under FRONT canvas text.

// --image-rotation-sample: the --framebuffer-image-sample scene's cube, layer
// and colour probe, with every image turned about its box's centre. Top row,
// the probe on the canvas-draw layer at four angles, one of them a mosaic, and
// a cropped quarter turn; bottom row, the same boxes on the framebuffer path,
// so each pair has one silhouette although a layer texel is two pixels wide.
// In the centre, three overlapping turned framebuffer images at the BEHIND
// depth: the later call on top where they meet, the cube in front of all three.
// --load-prefab <path>: the scene is the prefab manifest at <path> (exe-relative)
// spawned at the origin, so each shot shows the parts its LOD bands select at
// that zoom. Empty = not requested. The manifest is evaluated in the World's
// Lua state, which the binding registration in main() hands over at init.
// --pivot-verify cursor-latch state: the focus the cursor latched, resolved
// once from the real castVoxelRay path and held for the rest of the sweep (the
// mouse-DOWN latch policy — a pivot that re-follows the live cursor would feed
// back into the rotation it controls).
// --cursor-pivot-indicator: also spawn the drag marker at the latched point,
// so the cursor-latch capture doubles as the indicator's ENABLED-path test
// (docs/agents/VALIDATION.md §"Default-off features need a positive enabled-path
// test"). A headless run cannot synthesize the Ctrl+Shift+middle-drag chord —
// GuiInputEvent carries no key modifiers — so this drives the same
// IRPrefab::CursorPivot calls the drag makes, minus the button state machine.
// Off by default: the marker is extra silhouette, and cursor-latch's reported
// centroid deviation should measure the probe alone.

// Per-frame hook for the cursor-latch block (GuiTestConfig::onAssertFrame_,
// fired every frame a shot is live). Three jobs, in order:
//
//  1. Park the synthetic cursor on the viewport-center anchor's screen pixel.
//     The pixel is derived from the live camera terms via
//     worldPos3DToMouseScreenPx rather than hard-coded as "framebuffer / 2",
//     so it survives retina scaling and letterboxing. The anchor is at iso
//     depth 0 and is NOT the expected answer — the answer is the surface the
//     ray through it first meets.
//  2. Latch ONCE, on the first shot's capture frame: by then the injected
//     cursor has landed and the scene has settled, so castVoxelRay sees what a
//     real click would. Shot 0 is yaw 0, where the pivot correction is the
//     identity, so nothing is mis-rendered before the latch exists.
//  3. Re-assert the latched focus every frame — applyShotCameraState clears it
//     at every shot boundary, and it cannot ride the shot table because the
//     point is not known until runtime.
void cursorLatchOnFrame(int shotIndex, bool isCaptureFrame) {
    if (!g_state.cursorLatchResolved_) {
        IRInput::injectMouseMove(IRRender::worldPos3DToMouseScreenPx(kPivotVerifyDefaultAnchor));
        if (!isCaptureFrame) {
            return;
        }
        g_state.cursorLatchFocus_ = IRPrefab::CursorPivot::resolveFocusWorld();
        g_state.cursorLatchResolved_ = true;
        IRPrefab::CursorPivot::showIndicator(
            g_state.cursorLatchIndicator_,
            g_state.cursorLatchFocus_
        );
    }
    IRRender::setRotationPivotFocus(g_state.cursorLatchFocus_);
    if (isCaptureFrame) {
        logPivotFocusAssert(g_state, shotIndex);
    }
}

// --pan-sweep: hold yaw + zoom fixed and step the camera iso
// position in fine sub-trixel increments across ~2 trixels, capturing one frame
// per step. A static scene must translate SMOOTHLY across the sweep — any
// per-frame +/-1px oscillation as the camera crosses a trixel boundary is the
// anti-vibration jitter (the sub-pixel decomposition disagreeing with the
// integer canvas placement). Defaults to yaw 45 deg (residual != 0 → per-axis
// composite active) so it exercises rotation; override with --yaw. Requires
// --auto-screenshot (its value sets the step count, min 2).

// --yaw-sweep: hold camera position + zoom fixed and step the
// camera Z-yaw in fine increments, capturing one frame per step. The companion
// to --pan-sweep: it exercises jitter during ROTATION (the effective camera iso
// changes via the RotationPivotMode drift-cancel as yaw advances, so the per-axis
// composite's camera-offset decomposition is swept). The range stays inside ONE
// cardinal quadrant (residual yaw 0..π/4, constant visible-face triplet) so a
// Z-yaw-invariant probe (a vertical cylinder) has a stable silhouette and any
// per-frame centroid wobble is jitter, not a face-triplet flip. Requires
// --auto-screenshot. --yaw-sweep-lo / --yaw-sweep-hi narrow the range to scan a
// half-open raster tie pose.

// --zoom-continuous: put the camera on the continuous zoom policy before any
// zoom is applied, so --zoom and every shot's zoom land unsnapped.

// --gather-filter-fixture: with the zoom calibration, replace its cube with the
// unlit gather-filter fixture (initGatherFilterFixture) that
// `render-continuous-zoom-metric.py filter` grades. Every owner's palette
// lies off the checker's r+g+b plane, so a colour mixed across owners is
// distinguishable from one mixed inside a body.

// One retained owner readback on the first settled capture, before the spin advances.

// --zoom-sweep <from> <to> <count>: hold the camera at kZoomCalibrationCamera
// and step the requested zoom linearly across <count> shots. With
// --zoom-continuous the subject must grow smoothly; without it the same
// requests snap, which is the sweep's own negative control. Combined with
// --pan-sweep the camera also pans half a cell across the sweep. Requires
// --auto-screenshot.

void onShapeDebugCaptureFrame(int shotIndex) {
    if (zoomCalibrationScene())
        logZoomCalibrationState(shotIndex);
    if (g_state.shapeSampleProbe_ && !g_state.shapeSampleProbeAttempted_) {
        g_state.shapeSampleProbeAttempted_ = true;
        g_state.shapeSampleProbePassed_ = IRPrefab::ShapeSampleProbe::writeFirstCapture(
            g_state.shapeSampleProbePixel_,
            g_state.shapeSampleProbeOutput_
        );
    }
}

void onPostEffectsCaptureFrame(int) {
    IRShapeDebug::PostEffectsFixture::logProbe("capture", g_state.postEffectsMode_, true);
}

void onGlitchSubjectCaptureFrame(int shotIndex) {
    g_state.glitchSubject_.logCapture(shotIndex);
}

void onCullValidateCaptureFrame(int shotIndex) {
    logCullValidateState(g_state, shotIndex);
}

void onPivotFocusCaptureFrame(int shotIndex) {
    logPivotFocusAssert(g_state, shotIndex);
}

// The capture frame of shot i places the caster for shot i + 1, which then
// settles before its own capture.
void onMovingCasterCaptureFrame(int shotIndex) {
    IREntity::getComponent<C_LocalTransform>(g_state.movingCasterEntity_).translation_ =
        kMovingCasterStart + kMovingCasterStep * static_cast<float>(shotIndex + 1);
}

void onLodSceneCaptureFrame(int shotIndex) {
    g_state.lodSceneState_.capture(shotIndex);
}

void onLodZoomProfileCaptureFrame(int shotIndex) {
    g_state.lodZoomProfileState_.capture(shotIndex);
}

void onRotationPickAssertFrame(int shotIndex, bool isCaptureFrame) {
    onRotationPickGuiFrame(g_state, shotIndex, isCaptureFrame);
}

void onCullEvictCaptureAssertFrame(int shotIndex, bool isCaptureFrame) {
    onCullEvictAssertFrame(g_state, shotIndex, isCaptureFrame);
}

void onHelpOverlayCaptureAssertFrame(int shotIndex, bool isCaptureFrame) {
    onHelpOverlayAssertFrame(g_state, shotIndex, isCaptureFrame);
}

void onContinuousZoomCaptureAssertFrame(int shotIndex, bool isCaptureFrame) {
    onContinuousZoomGuiAssertFrame(g_state, shotIndex, isCaptureFrame);
}

bool resizeWindowForFramebuffer(ivec2 requestedSize) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        ivec2 windowSize{0};
        ivec2 framebufferSize{0};
        IRWindow::getWindowSize(windowSize);
        IRWindow::getFramebufferSize(framebufferSize);
        if (framebufferSize == requestedSize) {
            IR_LOG_INFO(
                "Framebuffer fixture size: {}x{} (window {}x{})",
                framebufferSize.x,
                framebufferSize.y,
                windowSize.x,
                windowSize.y
            );
            return true;
        }
        if (windowSize.x <= 0 || windowSize.y <= 0 || framebufferSize.x <= 0 ||
            framebufferSize.y <= 0) {
            break;
        }
        const ivec2 correctedWindowSize{
            IRMath::max(
                1,
                IRMath::round(
                    static_cast<float>(requestedSize.x) * static_cast<float>(windowSize.x) /
                    static_cast<float>(framebufferSize.x)
                )
            ),
            IRMath::max(
                1,
                IRMath::round(
                    static_cast<float>(requestedSize.y) * static_cast<float>(windowSize.y) /
                    static_cast<float>(framebufferSize.y)
                )
            ),
        };
        IRWindow::setWindowSize(correctedWindowSize);
        IRWindow::getWindow().pollEvents();
    }

    ivec2 framebufferSize{0};
    IRWindow::getFramebufferSize(framebufferSize);
    IR_LOG_ERROR(
        "Could not produce requested framebuffer fixture size {}x{}; got {}x{}",
        requestedSize.x,
        requestedSize.y,
        framebufferSize.x,
        framebufferSize.y
    );
    return false;
}

} // namespace

void initSystems();
void initCommands();
void initEntities();
int main(int argc, char **argv) {
    registerCliArgs(g_state);
    IREngine::args().parse(argc, argv);
    if (!readCliArgs(g_state)) {
        return 2;
    }
    if (IREngine::args().wasProvided("--glitch-subject-yaw") &&
        IREngine::args().wasProvided("--yaw")) {
        IR_LOG_ERROR("--glitch-subject-yaw cannot be combined with --yaw");
        return 2;
    }
    if (g_state.glitchSubject_.yawDegrees_ != 0.0f && g_state.glitchSubject_.yawDegrees_ != 22.5f) {
        IR_LOG_ERROR("--glitch-subject-yaw labels require exactly 22.5 degrees (or 0)");
        return 2;
    }
    if ((IREngine::args().wasProvided("--yaw-sweep-lo") ||
         IREngine::args().wasProvided("--yaw-sweep-hi")) &&
        !g_state.yawSweep_) {
        IR_LOG_ERROR("--yaw-sweep-lo / --yaw-sweep-hi require --yaw-sweep");
        return 2;
    }
    if (!(g_state.yawSweepLo_ >= 0.0f && g_state.yawSweepLo_ < g_state.yawSweepHi_ &&
          g_state.yawSweepHi_ < IRMath::kQuarterPi)) {
        IR_LOG_ERROR(
            "--yaw-sweep range {}->{} rad must satisfy 0 <= lo < hi < pi/4",
            g_state.yawSweepLo_,
            g_state.yawSweepHi_
        );
        return 2;
    }
    if (IREngine::args().wasProvided("--framebuffer-size") &&
        g_state.requestedFramebufferSize_ == ivec2(0)) {
        IR_LOG_ERROR("--framebuffer-size requires two positive integer dimensions");
        return 2;
    }
    // Scene parameters are validated against the resolved scene; the selector
    // count already rejected every second scene.
    const bool sdfVoxelScene = g_state.scene_ == Scene::SDF_VOXEL;
    const int sdfVoxelDensity = IREngine::args().getInt("--sdf-voxel-density");
    const int sdfVoxelCopies = IREngine::args().getInt("--sdf-voxel-copies");
    if (((IREngine::args().getFlag("--sdf-voxel-blockers") ||
          g_state.sdfVoxelPose_ != IRShapeDebug::SdfVoxelScene::Pose::REST ||
          g_state.sdfVoxelPresentation_ != IRShapeDebug::SdfVoxelScene::Presentation::GRID ||
          sdfVoxelDensity != 1 || sdfVoxelCopies != 1 ||
          IREngine::args().getFlag("--sdf-voxel-overlap") ||
          IREngine::args().getFlag("--sdf-voxel-motion")) &&
         !sdfVoxelScene) ||
        (sdfVoxelScene && (g_state.cullValidate_ || g_state.panSweep_ || g_state.yawSweep_ ||
                           g_state.shapeSampleProbe_ || !g_state.loadVxsPath_.empty() ||
                           !g_state.spinShapeType_.empty() || g_state.depthColor_ ||
                           g_state.checkerboard_ || g_state.skinSmoke_ ||
                           (g_state.autoWarmupFrames_ > 0 && g_state.spinYawDegPerSec_ > 0.0f)))) {
        IR_LOG_ERROR(
            "--sdf-voxel-scene requires an isolated scene; blockers/pose require that scene"
        );
        return 2;
    }
    if (sdfVoxelScene && ((sdfVoxelDensity != 1 && sdfVoxelDensity != 2) ||
                          (sdfVoxelCopies != 1 && sdfVoxelCopies != 4 && sdfVoxelCopies != 16))) {
        IR_LOG_ERROR(
            "--sdf-voxel-density requires 1 or 2; --sdf-voxel-copies requires 1, 4, or 16"
        );
        return 2;
    }
    if (g_state.sdfVoxelMode_ == SdfVoxelMode::DIRECT &&
        (g_state.sdfVoxelPresentation_ != IRShapeDebug::SdfVoxelScene::Presentation::GRID ||
         sdfVoxelDensity != 1)) {
        IR_LOG_ERROR(
            "Detached presentation and authored density are occupancy-only controls; use "
            "--sdf-voxel-scene baked"
        );
        return 2;
    }
    if (sdfVoxelScene) {
        g_state.pivotOrigin_ = true;
    }
    if (g_state.scene_ == Scene::LOD_SCENE &&
        (g_state.cullValidate_ || g_state.spinYawDegPerSec_ > 0.0f || g_state.panSweep_ ||
         g_state.yawSweep_ || g_state.shapeSampleProbe_ || !g_state.loadVxsPath_.empty() ||
         !g_state.spinShapeType_.empty())) {
        IR_LOG_ERROR("--lod-scene cannot be combined with another scene or capture override");
        return 2;
    }
    if (g_state.scene_ == Scene::LOD_ZOOM_PROFILE &&
        (g_state.panSweep_ || g_state.yawSweep_ || g_state.autoWarmupFrames_ <= 0)) {
        IR_LOG_ERROR(
            "--lod-zoom-profile needs --auto-screenshot and cannot be combined with another "
            "scene or capture override"
        );
        return 2;
    }
    if (g_state.shapeSampleProbe_ &&
        (g_state.shapeSampleProbePixel_.x < 0 || g_state.autoWarmupFrames_ <= 0)) {
        IR_LOG_ERROR(
            "--shape-sample-probe requires integer screenshot coordinates and --auto-screenshot"
        );
        return 2;
    }

    if (IREngine::args().getFlag("--spin-shape-floor")) {
        if (g_state.spinShapeType_.empty()) {
            IR_LOG_ERROR("--spin-shape-floor requires --spin-shape");
            return 2;
        }
        if (!spinShapeScene()) {
            IR_LOG_ERROR("--spin-shape-floor cannot be combined with another scene override");
            return 2;
        }
    }

    IREngine::registerLuaBindings([](IRScript::LuaScript &lua) {
        lua.bindLuaSettings();
        g_state.settingsLua_ = &lua;
        if (g_state.scene_ == Scene::GUI_TEST) {
            bindEventCursorPickProbe(g_state, lua);
        }
        if (g_state.scene_ == Scene::LOAD_PREFAB || g_state.scene_ == Scene::LOD_SCENE) {
            lua.bindLuaDrivenEcs();
            // The engine components a manifest's `components` may name.
            lua.registerTypeFromTraits<IRComponents::C_AutoSpin>();
            g_state.prefabLua_ = &lua;
        }
    });
    IREngine::init(argv[0]);
    if (g_state.requestedFramebufferSize_ != ivec2(0) &&
        !resizeWindowForFramebuffer(g_state.requestedFramebufferSize_)) {
        return 2;
    }

    // --spin-yaw + --auto-screenshot: reinterpret the screenshot value as
    // "shots across one rotation", and use a small internal warmup. This is
    // the regression-detection mode — N static frames at evenly-spaced yaws
    // so a render-verify diff can pinpoint the angle a glitch appears at.
    if (g_state.spinYawDegPerSec_ > 0.0f && g_state.autoWarmupFrames_ > 0) {
        g_state.spinYawShotCount_ = g_state.autoWarmupFrames_;
        g_state.autoWarmupFrames_ = 10;
        IR_LOG_INFO(
            "Spin-yaw: warmup reset to 10 frames (--auto-screenshot value {} reinterpreted as shot "
            "count)",
            g_state.spinYawShotCount_
        );
    }

    IR_LOG_INFO("Starting creation: shape_debug");
    initSystems();
    initCommands();
    initEntities();
    SceneBuilder scenes{g_state};
    scenes.initGlitchFixture();
    scenes.initGlitchSubjectFixture();
    scenes.initPostEffectsFixture();
    if (g_state.recorderFrameProbe_) {
        g_state.recorderFrame_.init(g_state.autoRecordFrames_);
    }
    // After initEntities: the tint setters re-apply over the shapes it created.
    registerDemoSettings(g_state);
    IRPrefab::Text::registerTextScaleSetting();
    if (g_state.textScale_ >= 0) {
        IRPrefab::Text::setTextScale(g_state.textScale_);
    }
    if (g_state.zoomContinuous_) {
        IRPrefab::Camera::setZoomContinuous(true);
        IR_LOG_INFO("Camera zoom policy: continuous (--zoom-continuous)");
    }
    if (g_state.initialZoom_ > 0.0f) {
        IRRender::setCameraZoom(g_state.initialZoom_);
        vec2 actualZoom = IRRender::getCameraZoom();
        IR_LOG_INFO(
            "Initial zoom: requested={}, getCameraZoom()={}, effective_subdivisions={} ({})",
            g_state.initialZoom_,
            actualZoom.x,
            IRRender::getVoxelRenderEffectiveSubdivisions(),
            g_state.zoomContinuous_ ? "continuous policy, stored as requested"
                                    : "snapped to nearest power of two"
        );
    }
    if (g_state.debugOverlay_ != IRRender::DebugOverlayMode::NONE) {
        IRRender::setDebugOverlay(g_state.debugOverlay_);
    }
    if (IREngine::args().getFlag("--no-occlusion-cull")) {
        IRRender::setVoxelOcclusionCullEnabled(false);
    }
    if (g_state.occlusionCull_) {
        IRRender::setVoxelOcclusionCullEnabled(true);
    }
    if (g_state.initialYawRadians_ != 0.0f) {
        IRPrefab::Camera::setYaw(g_state.initialYawRadians_);
        IR_LOG_INFO(
            "Initial camera Z-yaw: {} rad ({} deg)",
            g_state.initialYawRadians_,
            g_state.initialYawRadians_ * IRMath::degrees(1.0f)
        );
    }
    if (g_state.initialYawSet_) {
        IRPrefab::Camera::setYaw(g_state.initialYaw_);
        IR_LOG_INFO("Initial yaw: {} rad", g_state.initialYaw_);
    }
    if (g_state.pivotOrigin_) {
        IRRender::setRotationPivotMode(IRRender::RotationPivotMode::ORIGIN);
        IR_LOG_INFO(
            "RotationPivotMode: ORIGIN (--pivot-origin) — Z-yaw pivots about the world origin"
        );
    }
    if (g_state.cullValidate_) {
        // The cull viewport also drives the sun-shadow-feeder AABB
        // (shadowFeederCullViewport), so a frozen wide cull bakes *different*
        // shadows than the live cull — a confound that otherwise dominates the
        // live-vs-frozen diff. Disabling sun shadows leaves the cull's only
        // on-screen effect as which voxels rasterize, so the diff isolates
        // voxel retention. (The interactive F10 path keeps shadows.)
        IRRender::setSunShadowsEnabled(false);
        IR_LOG_INFO(
            "Cull-validate: sun shadows disabled to isolate voxel retention from "
            "shadow-feeder coupling"
        );
    }
    if (g_state.lateCameraWriteTest_ && !g_state.initialYawSet_) {
        IRPrefab::Camera::setYaw(kLateCameraBaseYaw);
    }
    IREngine::gameLoop();
    if (g_state.recorderFrameProbe_) {
        if (!g_state.recorderFrame_.verdictLogged_) {
            g_state.recorderFrame_.logVerdict();
        }
        return g_state.recorderFrame_.passed() ? 0 : 2;
    }
    if (g_state.lateCameraWriteTest_)
        return lateCameraWritePassed(g_state) ? 0 : 2;
    if (g_state.rotationPickMode_ != RotationPickMode::OFF &&
        g_state.rotationPickMode_ != RotationPickMode::GUI)
        return g_state.rotationPickPassed_ ? 0 : 2;
    return g_state.shapeSampleProbe_ &&
                   (!g_state.shapeSampleProbeAttempted_ || !g_state.shapeSampleProbePassed_)
               ? 2
               : 0;
}

namespace {

std::vector<IRPrefab::Pipeline::Stage> presentStages() {
    using IRPrefab::Pipeline::stage;
    std::vector<IRPrefab::Pipeline::Stage> stages{
        stage<IRSystem::DEBUG_OVERLAY>(),
        stage<IRSystem::SPRITE_TO_SCREEN>(),
    };
    if (g_state.scene_ == Scene::NATIVE_TEXT_SAMPLE ||
        g_state.scene_ == Scene::NATIVE_TEXT_FALLBACK || g_state.scene_ == Scene::GUI_TEST) {
        // The framebuffer pass draws the text while the GUI is pixelated.
        stages.push_back(stage<IRSystem::SCREEN_TEXT_TO_FRAMEBUFFER>());
        stages.push_back(stage<IRSystem::SCREEN_TEXT>());
    }
    if (g_state.gatherFilterFixture_ || g_state.scene_ == Scene::LOD_ZOOM_PROFILE) {
        stages.push_back(stage<IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER>());
    }
    return stages;
}

bool activeCanvasUsesLighting() {
    switch (g_state.scene_) {
    case Scene::ROTATION_PICK:
    case Scene::NATIVE_TEXT_SAMPLE:
    case Scene::NATIVE_TEXT_FALLBACK:
    case Scene::TEXT_SIZE_SAMPLE:
    case Scene::VOXEL_TEXT_SAMPLE:
    case Scene::PIVOT_VERIFY:
    case Scene::PIVOT_FOCUS_DEMO:
        return false;
    case Scene::ZOOM_CALIBRATION:
    case Scene::ZOOM_SWEEP:
        return g_state.gatherFilterFixture_;
    default:
        return true;
    }
}

} // namespace

void initSystems() {
    const CaptureCallbacks captureCallbacks{
        &onShapeDebugCaptureFrame,
        &onPostEffectsCaptureFrame,
        &onGlitchSubjectCaptureFrame,
        &onCullValidateCaptureFrame,
        &onPivotFocusCaptureFrame,
        &onMovingCasterCaptureFrame,
        &onLodSceneCaptureFrame,
        &onLodZoomProfileCaptureFrame,
        &cursorLatchOnFrame,
        &onRotationPickAssertFrame,
        &onCullEvictCaptureAssertFrame,
        &onHelpOverlayCaptureAssertFrame,
        &onContinuousZoomCaptureAssertFrame,
    };
    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate(
        {.with_ = {IRPrefab::Pipeline::stage<IRSystem::GATE_VOXEL_SETS_BY_LOD>()}}
    );
    if (g_state.scene_ == Scene::LOD_ZOOM_PROFILE) {
        // The fixture's DETACHED and DETACHED_REVOXELIZE pairs draw through
        // their own canvases.
        updatePipeline.push_back(IRSystem::createSystem<IRSystem::PROPAGATE_CANVAS_ROTATION>());
        updatePipeline.push_back(IRSystem::createSystem<IRSystem::REBUILD_DETACHED_VOXELS>());
    }
    if (g_state.scene_ == Scene::LOAD_PREFAB || g_state.scene_ == Scene::LOD_SCENE ||
        IREngine::args().getFlag("--sdf-voxel-motion")) {
        // After LOD_UPDATE, so the parts follow this tick's tier, and before
        // PROPAGATE_TRANSFORM, so a part spawned this tick is placed this tick
        // and a part's spin reaches its world transform the tick it turns.
        IRSystem::insertBefore(
            updatePipeline,
            IRSystem::PROPAGATE_TRANSFORM,
            IRSystem::createSystem<IRSystem::PREFAB_LOD_PARTS>()
        );
        IRSystem::insertBefore(
            updatePipeline,
            IRSystem::PROPAGATE_TRANSFORM,
            IRSystem::createSystem<IRSystem::AUTO_SPIN_LOCAL_TRANSFORM>()
        );
    }
    // --load-vxs animation playback: swap the next frame's voxels
    // into the loaded set on a fixed tick cadence derived from the asset's own
    // FPS. Registered whenever a set was requested for playback — the entity
    // does not exist yet (initEntities runs after this), so the frame count is
    // not knowable here; the tick no-ops for a single-frame asset.
    //
    // Pushed to the FRONT: the swap has to land before UPDATE_VOXEL_SET_CHILDREN
    // and the grid rebuilds run, so everything downstream sees one pose for the
    // whole tick. Appended at the end instead, the frame that swaps renders the
    // arriving colours against the departing pose's uploaded state and captures
    // as a blend of the two.
    //
    // The swap targets one known entity, so it is a frame system rather than a
    // per-entity tick (.claude/rules/cpp-ecs.md, alternative 3).
    if (!g_state.loadVxsPath_.empty() && g_state.vxsFrame_ < 0) {
        updatePipeline.push_front(IRSystem::createFrameSystem("ShapeDebugVxsPlayback", []() {
            SceneBuilder{g_state}.tickVxsPlayback();
        }));
    }
    if (g_state.gatherFilterFixture_) {
        updatePipeline.push_back(IRSystem::createSystem<IRSystem::REBUILD_DETACHED_VOXELS>());
        updatePipeline.push_back(IRSystem::createSystem<IRSystem::PROPAGATE_CANVAS_ROTATION>());
    }
    if (g_state.scene_ == Scene::GUI_TEST) {
        updatePipeline.push_front(IRSystem::createFrameSystem("PresentedPickDestroyFixture", [] {
            destroyPresentedPickFixtureOnUpdate(g_state);
        }));
    }
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);
    // Settings menu rides the INPUT pipeline: polling the widgets in INPUT
    // means a toggle applies before the same frame renders.
    std::list<IRSystem::SystemId> inputPipeline = IRPrefab::SettingsMenu::inputSystems();
    if (g_state.scene_ == Scene::GUI_TEST) {
        inputPipeline.push_back(IRSystem::createSystem<IRSystem::ENTITY_HOVER_DETECT>());
        inputPipeline.push_back(IRSystem::createSystem<IRSystem::WIDGET_APPLY_TEXT_INPUT>());
    }
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    // --spin-yaw live mode: drive the camera each frame. In auto-screenshot
    // mode the per-shot setYaw() supplies the rotation instead — running both
    // would double-rotate between shots and break the "evenly-spaced" contract.
    if (g_state.spinYawDegPerSec_ > 0.0f &&
        g_state.autoWarmupFrames_ == 0) { // == 0: no auto-screenshot requested
        const float radPerFrame =
            IRMath::radians(g_state.spinYawDegPerSec_) / static_cast<float>(IRConstants::kFPS);
        renderPipeline.push_front(IRSystem::createSystem<IRSystem::AUTO_YAW_ROTATE>(radPerFrame));
        IR_LOG_INFO(
            "Spin-yaw live: {} deg/sec ({} rad/frame at {} fps)",
            g_state.spinYawDegPerSec_,
            radPerFrame,
            IRConstants::kFPS
        );
    }
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::worldRender(
            {
                // The joint upload and the voxel-position prepass dispatch
                // nothing until a voxel set opts in (--skin-smoke).
                IRPrefab::Pipeline::stage<IRSystem::UPDATE_JOINT_MATRICES>(),
                IRPrefab::Pipeline::stage<IRSystem::UPDATE_VOXEL_POSITIONS_GPU>(),
                IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>(),
                IRPrefab::Pipeline::stage<IRSystem::RESOLVE_PER_AXIS_SCREEN_DEPTH>(),
                IRPrefab::Pipeline::stage<IRSystem::COMPUTE_DISTANCE_HIZ>(),
            },
            {.attachLighting_ = activeCanvasUsesLighting()}
        )
    );

    // Captured for the culling minimap's light + caster domains. The suite
    // registered both systems while preserving their create dependencies.
    const IRSystem::SystemId bakeSunShadowMapId =
        IRSystem::findSystem(IRSystem::BAKE_SUN_SHADOW_MAP);
    const IRSystem::SystemId computeLightVolumeId =
        IRSystem::findSystem(IRSystem::COMPUTE_LIGHT_VOLUME);
    // Registry-driven command help overlay, F1. TEXT_TO_TRIXEL first —
    // shape_debug had no GUI text before, and the overlay needs its GUI-canvas
    // clear plus the shared text GPU resources. Both land before
    // TRIXEL_TO_FRAMEBUFFER composites the gui canvas. The overlay is hidden by
    // default and an empty gui canvas composites to nothing, so `--auto-screenshot`
    // captures stay byte-identical.
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    if (g_state.scene_ == Scene::NATIVE_TEXT_SAMPLE) {
        auto scratch = std::make_unique<IRRender::RectFillScratch>();
        const auto system =
            IRSystem::createFrameSystem("NativeTextSampleCover", [params = scratch.get()]() {
                queueNativeTextSampleCover(*params);
            });
        IRSystem::setSystemParams(system, std::move(scratch));
        renderPipeline.push_back(system);
    }
    // Player-facing frame-rate HUD, F3, bottom-right; ahead of the help
    // overlay so an open command list paints over everything else.
    renderPipeline.splice(renderPipeline.end(), IRPrefab::PerfHud::systems());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::HelpOverlay::systems());
    // Settings-menu widgets draw on the same GUI canvas, after the
    // overlay so an open menu paints over it. Both are default-off and own no
    // entities until opened, so captures stay byte-identical.
    std::list<IRSystem::SystemId> menuRenderSystems = IRPrefab::SettingsMenu::renderSystems();
    if (g_state.scene_ == Scene::GUI_TEST) {
        // The native widget fixture's text input; the dropdown renderer stays last.
        menuRenderSystems.insert(
            std::prev(menuRenderSystems.end()),
            IRSystem::createSystem<IRSystem::WIDGET_RENDER_TEXT_INPUT>()
        );
    }
    renderPipeline.splice(renderPipeline.end(), menuRenderSystems);
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({.with_ = presentStages()})
    );
    // The minimap draws through the IRDebug queue; DEBUG_OVERLAY flushes and clears it.
    IRSystem::insertBefore(
        renderPipeline,
        IRSystem::DEBUG_OVERLAY,
        IRSystem::System<IRSystem::DEBUG_CULLING_MINIMAP>::create({
            .lightVolumeSystemId_ = computeLightVolumeId,
            .bakeSunShadowSystemId_ = bakeSunShadowMapId,
        })
    );
    if (g_state.scene_ == Scene::CANVAS_IMAGE_SAMPLE) {
        // The draws are queued, then flushed, immediately before the composite.
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createFrameSystem("ShapeDebugCanvasImageSample", []() {
                SceneBuilder{g_state}.queueCanvasImageSample();
            })
        );
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createSystem<IRSystem::CANVAS_DRAW>()
        );
    }
    if (framebufferImageScene()) {
        // The layer's draws flush immediately before the composite; the
        // framebuffer images land on the composite's depth right after it.
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createFrameSystem("ShapeDebugFramebufferImageSample", []() {
                SceneBuilder{g_state}.queueFramebufferImageSample();
            })
        );
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createSystem<IRSystem::CANVAS_DRAW>()
        );
        IRSystem::insertAfter(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createSystem<IRSystem::IMAGE_TO_FRAMEBUFFER>()
        );
    }
    if (g_state.scene_ == Scene::VIEWPORT_PORTRAIT || g_state.scene_ == Scene::LOD_ZOOM_PROFILE) {
        // The sync feeds the viewport's pool before the voxel raster reads it;
        // the composite lands on top of the world + GUI composite.
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::VOXEL_TO_TRIXEL_STAGE_1,
            IRSystem::createSystem<IRSystem::SYNC_VIEWPORT_SUBJECTS>()
        );
        IRSystem::insertAfter(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createSystem<IRSystem::VIEWPORT_TO_FRAMEBUFFER>()
        );
    }
    if (g_state.recorderFrameProbe_) {
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createFrameSystem("ShapeDebugRecorderFrameProbe", []() {
                g_state.recorderFrame_.queueFrame();
            })
        );
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createSystem<IRSystem::CANVAS_DRAW>()
        );
    }
    if (g_state.glitchMode_ != IRShapeDebug::GlitchFixture::Mode::NONE ||
        g_state.recorderFrameProbe_) {
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::FRAMEBUFFER_TO_SCREEN,
            IRSystem::createSystem<IRSystem::FRAMEBUFFER_GLITCH>()
        );
    }
    if (g_state.glitchSubject_.mode_ != IRShapeDebug::GlitchSubjectFixture::Mode::NONE) {
        // Immediately before the composite: shape_debug registers no fog, so
        // lighting is the last main-canvas colour producer.
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createSystem<IRSystem::TRIXEL_GLITCH>()
        );
        // Capture runs only: the probes read the canvas back, which a profiled
        // run must not pay for.
        if (g_state.glitchSubject_.captures() && g_state.autoWarmupFrames_ > 0) {
            IRSystem::insertBefore(
                renderPipeline,
                IRSystem::TRIXEL_GLITCH,
                IRSystem::createFrameSystem("ShapeDebugGlitchSubjectPreProbe", []() {
                    g_state.glitchSubject_.preGlitchFrame();
                })
            );
            IRSystem::insertAfter(
                renderPipeline,
                IRSystem::TRIXEL_GLITCH,
                IRSystem::createFrameSystem("ShapeDebugGlitchSubjectPostProbe", []() {
                    g_state.glitchSubject_.postGlitchFrame();
                })
            );
        }
        if (g_state.glitchSubject_.mode_ ==
                IRShapeDebug::GlitchSubjectFixture::Mode::CHOREOGRAPHY &&
            IRSystem::findSystem(IRSystem::FRAMEBUFFER_GLITCH) == IRSystem::kNullSystemId) {
            IRSystem::insertBefore(
                renderPipeline,
                IRSystem::FRAMEBUFFER_TO_SCREEN,
                IRSystem::createSystem<IRSystem::FRAMEBUFFER_GLITCH>()
            );
        }
    }
    if (g_state.postEffectsMode_ != IRShapeDebug::PostEffectsFixture::Mode::NONE) {
        // After the glitch pass when a glitch fixture registered one: the
        // post effects read whatever is presented when they run.
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::FRAMEBUFFER_TO_SCREEN,
            IRSystem::createSystem<IRSystem::FRAMEBUFFER_POST_EFFECTS>()
        );
    }
    // The interactive minimap is not part of captures or timed scene work.
    IRRender::setCullingMinimapEnabled(
        g_state.autoWarmupFrames_ == 0 && g_state.autoRecordFrames_ == 0 &&
        IREngine::args().autoProfileFrames() == 0
    );

    const int autoProfileFrames = IREngine::args().autoProfileFrames();
    if (autoProfileFrames > 0) {
        IRSystem::SystemId autoProfileId =
            IRSystem::createFrameSystem("AutoProfile", [autoProfileFrames]() {
                ++g_state.autoProfileCount_;
                if (g_state.autoProfileCount_ >= autoProfileFrames) {
                    if (g_state.sdfVoxelMemory_.has_value()) {
                        const auto process = IRProfile::processMemoryStats();
                        const auto gpu = IRRender::device()->gpuMemoryStats();
                        std::printf(
                            "SDF-RESIDENCY process_after_scene_bytes=%zu "
                            "process_final_bytes=%zu process_peak_bytes=%zu "
                            "gpu_process_allocated_bytes=%zu gpu_device_capacity_bytes=%zu "
                            "gpu_device_available_bytes=%zu\n",
                            g_state.sdfVoxelMemory_->processAfterScene_.residentBytes_,
                            process.residentBytes_,
                            process.peakResidentBytes_,
                            gpu.processAllocatedBytes_,
                            gpu.deviceCapacityBytes_,
                            gpu.deviceAvailableBytes_
                        );
                        std::fflush(stdout);
                    }
                    IRShapeDebug::GlitchFixture::logProbe("profile-end", false);
                    g_state.glitchSubject_.logSystemLine("profile-end");
                    IRShapeDebug::PostEffectsFixture::logProbe(
                        "profile-end",
                        g_state.postEffectsMode_,
                        false
                    );
                }
            });
        renderPipeline.push_back(autoProfileId);
    }

    if (g_state.rotationPickMode_ == RotationPickMode::SWEEP ||
        g_state.rotationPickMode_ == RotationPickMode::TIE ||
        g_state.rotationPickMode_ == RotationPickMode::CUBE) {
        IRInput::beginSyntheticInput();
        renderPipeline.push_front(IRSystem::createFrameSystem("RotationPickSweep", [] {
            tickRotationPickSweep(g_state);
        }));
    }
    if (g_state.rotationPickMode_ == RotationPickMode::GUI) {
        constexpr const char *labels[] = {
            "rotation_20",
            "cardinal_0",
            "rotation_70",
            "cardinal_90",
            "rotation_160",
            "cardinal_180",
            "rotation_250",
            "cardinal_270"
        };
        static_assert(std::size(labels) == kRotationPickDegrees.size());
        for (std::size_t i = 0; i < kRotationPickDegrees.size(); ++i) {
            auto &shot = g_state.rotationPick_.shots_[i].render_;
            shot.zoom_ = kHoverParityZoom;
            shot.cameraIso_ = -IRMath::pos3DtoPos2DIso(kRotationPickAim);
            shot.yawRadians_ = IRMath::radians(static_cast<float>(kRotationPickDegrees[i]));
            shot.label_ = labels[i];
            shot.pivotFocusWorld_ = kRotationPickAim;
            shot.hasPivotFocus_ = true;
        }
        IRVideo::GuiTestConfig cfg{};
        cfg.warmupFrames_ = IRMath::max(g_state.autoWarmupFrames_, 10);
        cfg.settleFrames_ = 5;
        cfg.shots_ = g_state.rotationPick_.shots_.data();
        cfg.numShots_ = static_cast<int>(g_state.rotationPick_.shots_.size());
        cfg.onAssertFrame_ = captureCallbacks.rotationPickAssert_;
        cfg.capturePoseWriteFrame_ = g_state.capturePoseWriteFrame_;
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRVideo::createGuiTestSystem(cfg)
        );
        keepFullOverflowLaneForGuiCycler();
    } else if (g_state.autoWarmupFrames_ > 0) {
        switch (g_state.scene_) {
        case Scene::CULL_EVICT_TEST: {
            IRVideo::GuiTestConfig cfg{};
            cfg.warmupFrames_ = g_state.autoWarmupFrames_;
            // The pose swap lands on a shot's first live frame; the settle window
            // has to be long enough for STAGE_1 to re-derive the bounds and
            // rasterize from them before the capture frame.
            cfg.settleFrames_ = 4;
            const auto shots = cullEvictGuiShots();
            cfg.shots_ = shots.data();
            cfg.numShots_ = static_cast<int>(shots.size());
            cfg.onAssertFrame_ = captureCallbacks.cullEvictAssert_;
            renderPipeline.push_back(IRVideo::createGuiTestSystem(cfg));
            break;
        }
        case Scene::GUI_TEST: {
            IRVideo::GuiTestConfig cfg{};
            cfg.warmupFrames_ = g_state.autoWarmupFrames_;
            cfg.settleFrames_ = 30;
            const auto shots = helpOverlayGuiShots(g_state);
            cfg.shots_ = shots.data();
            cfg.numShots_ = static_cast<int>(shots.size());
            cfg.onAssertFrame_ = captureCallbacks.helpOverlayAssert_;
            cfg.capturePoseWriteFrame_ = g_state.capturePoseWriteFrame_;
            // Ahead of the composite, not at the tail: TRIXEL_TO_FRAMEBUFFER's
            // beginTick resets HoveredEntityIdBuffer for the frame it is about to
            // draw, so a HOVERED_ENTITY_ID read after it sees the reset, never the
            // completed previous frame. Every widget renderer has already run at
            // this point, so the click targets the hook resolves are current.
            IRSystem::insertBefore(
                renderPipeline,
                IRSystem::TRIXEL_TO_FRAMEBUFFER,
                IRVideo::createGuiTestSystem(cfg)
            );
            keepFullOverflowLaneForGuiCycler();
            // At the tail, past every pass that draws to the screen target.
            renderPipeline.push_back(IRSystem::createFrameSystem("GuiTestScreenProbe", []() {
                readScreenProbe(g_state);
            }));
            break;
        }
        case Scene::CONTINUOUS_ZOOM_GUI_TEST: {
            IRVideo::GuiTestConfig cfg{};
            cfg.warmupFrames_ = g_state.autoWarmupFrames_;
            cfg.settleFrames_ = 3;
            const auto shots = continuousZoomGuiShots(g_state);
            cfg.shots_ = shots.data();
            cfg.numShots_ = static_cast<int>(shots.size());
            cfg.onAssertFrame_ = captureCallbacks.continuousZoomAssert_;
            cfg.capturePoseWriteFrame_ = g_state.capturePoseWriteFrame_;
            // Ahead of the composite for the same reason as --gui-test: the hover
            // readback has to be taken before TRIXEL_TO_FRAMEBUFFER resets it.
            IRSystem::insertBefore(
                renderPipeline,
                IRSystem::TRIXEL_TO_FRAMEBUFFER,
                IRVideo::createGuiTestSystem(cfg)
            );
            keepFullOverflowLaneForGuiCycler();
            break;
        }
        default:
            appendAutoScreenshotSystem(g_state, renderPipeline, captureCallbacks);
            break;
        }
    }
    IRVideo::appendAutoRecordIfRequested(renderPipeline, g_state.autoRecordFrames_);
    if (g_state.lateCameraWriteTest_) {
        IRSystem::insertBefore(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createFrameSystem("LateCameraWrite", [] { writeLateCamera(g_state); })
        );
        IRSystem::insertAfter(
            renderPipeline,
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::createFrameSystem("LateCameraWriteProbe", [] { probeLateCamera(g_state); })
        );
    }

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    // Escape opens the settings menu instead of quitting; the menu's
    // QUIT button is the replacement exit, so quitting is two inputs away
    // rather than one. Omitting the one row leaves every other camera binding
    // unchanged.
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    // Interactive cull-freeze toggle: freeze the cull viewport at the
    // current camera pose, then free-fly (WASD pan / mouse drag / scroll zoom,
    // all from standardControlSystems) to see exactly what the frozen cull
    // retains as the camera moves. F10 matches the other demos' binding.
    IRCommand::createCommand<IRCommand::TOGGLE_CULLING_FREEZE>(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kKeyButtonF10
    );
    // Culling-minimap visibility toggle. F11 sits next to F10's
    // freeze toggle — the two are commonly used together (freeze, then
    // inspect the minimap's light/caster domains while free-flying).
    IRCommand::createCommand<IRCommand::TOGGLE_CULLING_MINIMAP>(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kKeyButtonF11
    );
    // F1 lists every command registered above — including the camera bundle
    // and the two culling toggles — with its description.
    IRPrefab::HelpOverlay::registerToggleCommand();
    // F3 shows the frame-rate HUD.
    IRPrefab::PerfHud::registerToggleCommand();
    // Escape opens the settings menu built from registerDemoSettings().
    IRPrefab::SettingsMenu::registerToggleCommand();
    // Rotation-pivot mode cycle: swap which Ctrl+middle-drag chord
    // latches the clicked surface point, so the screen-center default and the
    // cursor latch can be compared live under the SAME gesture instead of
    // across a restart. F9 sits with the other F-key demo toggles.
    IRCommand::createCommand(IRInput::KEY_MOUSE, IRInput::PRESSED, IRInput::kKeyButtonF9, []() {
        const bool cursorLatched = !IRPrefab::Camera::cursorPivotByDefault();
        IRPrefab::Camera::setCursorPivotByDefault(cursorLatched);
        IR_LOG_INFO(
            "[rotation-pivot] Ctrl+middle-drag now rotates about {}; "
            "Ctrl+Shift+middle-drag takes the other.",
            cursorLatched ? "the CURSOR-latched surface point" : "the SCREEN-CENTER default focus"
        );
    });
}
void initEntities() {
    SceneBuilder scenes{g_state};
    switch (g_state.scene_) {
    case Scene::ROTATION_PICK:
        scenes.initRotationPickScene();
        return;
    case Scene::SDF_VOXEL:
        scenes.initSdfVoxelScene();
        return;
    case Scene::MOVING_CASTER:
        scenes.initMovingCasterScene();
        return;
    case Scene::VOXEL_ENTITY_CUBE:
        scenes.initVoxelEntityCubeScene();
        return;
    case Scene::NATIVE_TEXT_SAMPLE:
        scenes.initNativeTextSampleScene();
        return;
    case Scene::NATIVE_TEXT_FALLBACK:
        scenes.initNativeTextFallbackScene();
        return;
    case Scene::TEXT_SIZE_SAMPLE:
        scenes.initTextSizeSampleScene();
        return;
    case Scene::VOXEL_TEXT_SAMPLE:
        scenes.initVoxelTextSampleScene();
        return;
    case Scene::CANVAS_IMAGE_SAMPLE:
        scenes.initCanvasImageSampleScene();
        return;
    case Scene::FRAMEBUFFER_IMAGE_SAMPLE:
    case Scene::IMAGE_ROTATION_SAMPLE:
        scenes.initFramebufferImageSampleScene();
        return;
    case Scene::VIEWPORT_PORTRAIT:
        scenes.initViewportPortraitScene();
        return;
    case Scene::AO_CONTACT_PROBE:
        scenes.initAoContactProbeScene();
        return;
    case Scene::CULL_EVICT_TEST:
        scenes.initCullEvictTestScene();
        return;
    case Scene::LOD_SCENE:
        scenes.initLodScene();
        return;
    case Scene::LOD_ZOOM_PROFILE:
        scenes.initLodZoomProfileScene();
        return;
    case Scene::LOD_DENSE_SWAP:
        scenes.initLodDenseSwapScene();
        return;
    case Scene::LOAD_PREFAB:
        scenes.initLoadPrefabScene();
        return;
    case Scene::PIVOT_VERIFY:
        scenes.initPivotVerifyScene();
        return;
    case Scene::ZOOM_CALIBRATION:
    case Scene::ZOOM_SWEEP:
        scenes.initZoomCalibrationScene();
        return;
    case Scene::PIVOT_FOCUS_DEMO:
        scenes.initPivotFocusScene();
        return;
    case Scene::GPU_VOXEL_SMOKE:
        scenes.initGpuVoxelSmokeScene();
        return;
    case Scene::DEFAULT:
    case Scene::GUI_TEST:
    case Scene::CONTINUOUS_ZOOM_GUI_TEST:
        scenes.initDefaultScene();
        return;
    }
}
