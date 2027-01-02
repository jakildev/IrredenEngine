#include "shape_debug_capture.hpp"

#include "glitch_fixture.hpp"
#include "gui_test/lod_prefab_scenes.hpp"
#include "gui_test/pointer_pick_fixtures.hpp"
#include "lod_scene.hpp"
#include "lod_zoom_profile_scene.hpp"
#include "post_effects_fixture.hpp"
#include "scenes/scenes.hpp"
#include "sdf_voxel_scene.hpp"
#include "shape_debug_args.hpp"
#include "shape_debug_verification.hpp"
#include "sweep_shots.hpp"

#include <irreden/ir_args.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>

#include <cstdio>
#include <iterator>
#include <string_view>

namespace {

using namespace IRShapeDebug;

// Framebuffer pixels at the 1280x720 game resolution; on a HiDPI host these
// crops land in the upper-left quadrant of the capture.
constexpr IRVideo::RoiCrop kCropsZoom4Origin[] = {
    {520, 280, 128, 128, "center_cube_top"},
    {220, 280, 128, 128, "left_cube_silhouette"},
    {820, 280, 128, 128, "right_cube_silhouette"},
};

constexpr IRVideo::RoiCrop kCropsZoom8Origin[] = {
    {520, 280, 128, 128, "center_cube_top"},
    {300, 400, 128, 128, "lower_left_face"},
};

// Framebuffer pixels of a 2560x1440 HiDPI capture, unlike the tables above.
constexpr IRVideo::RoiCrop kCropsPivotPillar[] = {
    {1130, 460, 300, 520, "pivot_pillar_center"},
};

constexpr int kDefaultViewIndex = 1;
constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "zoom1_origin"},
    {2.0f, vec2(0, 0), 0.0f, "zoom2_origin"},
    {4.0f, vec2(0, 0), 0.0f, "zoom4_origin", kCropsZoom4Origin, std::size(kCropsZoom4Origin)},
    {1.0f, vec2(1, 0), 0.0f, "zoom1_odd_offset"},
    {8.0f, vec2(0, 0), 0.0f, "zoom8_origin", kCropsZoom8Origin, std::size(kCropsZoom8Origin)},
    {4.0f, vec2(3, 5), 0.0f, "zoom4_offset_3_5"},
    {16.0f, vec2(0, 0), 0.0f, "zoom16_lod_fine_sphere"},
    {1.0f, vec2(16, -16), 0.0f, "lod_swap_zoom1_cube"},
    {2.0f, vec2(16, -16), 0.0f, "lod_swap_zoom2_cube"},
    {4.0f, vec2(16, -16), 0.0f, "lod_swap_zoom4_cone"},
    {8.0f, vec2(16, -16), 0.0f, "lod_swap_zoom8_cone"},
    {16.0f, vec2(16, -16), 0.0f, "lod_swap_zoom16_sphere"},
    {4.0f, vec2(0, 0), IRMath::kHalfPi, "zoom4_yaw90"},
    {4.0f, vec2(0, 0), IRMath::kPi, "zoom4_yaw180"},
    {4.0f, vec2(0, 0), 3.0f * IRMath::kHalfPi, "zoom4_yaw270"},
    {4.0f, vec2(0, 0), IRMath::kQuarterPi, "zoom4_yaw45_inter_cardinal"},
    {8.0f,
     vec2(0, 0),
     IRMath::kPi,
     "zoom8_yaw180",
     kCropsZoom8Origin,
     std::size(kCropsZoom8Origin)},
    {4.0f, vec2(16, 16), 0.0f, "zoom4_pan16_yaw0_pivot"},
    {4.0f, vec2(16, 16), IRMath::kHalfPi, "zoom4_pan16_yaw90_pivot"},
    {4.0f, vec2(16, 16), IRMath::kPi, "zoom4_pan16_yaw180_pivot"},
    {4.0f, vec2(16, 16), IRMath::kQuarterPi, "zoom4_pan16_yaw45_pivot"},
};

constexpr IRVideo::AutoScreenshotShot kAoContactShots[] = {
    {4.0f, vec2(0.0f), 0.0f, "ao_contact_yaw0"},
    {4.0f, vec2(0.0f), IRMath::kPi / 12.0f, "ao_contact_yaw15"},
    {4.0f, vec2(0.0f), IRMath::kPi / 6.0f, "ao_contact_yaw30"},
    {4.0f, vec2(0.0f), IRMath::kQuarterPi, "ao_contact_yaw45"},
    {4.0f, vec2(0.0f), IRMath::kPi / 3.0f, "ao_contact_yaw60"},
    {4.0f, vec2(0.0f), 5.0f * IRMath::kPi / 12.0f, "ao_contact_yaw75"},
    {4.0f, vec2(0.0f), IRMath::kHalfPi, "ao_contact_yaw90"},
    {4.0f, vec2(0.0f), IRMath::kPi, "ao_contact_yaw180"},
    {4.0f, vec2(0.0f), 3.0f * IRMath::kHalfPi, "ao_contact_yaw270"},
};

constexpr IRVideo::AutoScreenshotShot kMovingCasterShots[] = {
    {2.0f, vec2(0.0f), 0.0f, "moving_caster_0"},
    {2.0f, vec2(0.0f), 0.0f, "moving_caster_1"},
    {2.0f, vec2(0.0f), 0.0f, "moving_caster_2"},
    {2.0f, vec2(0.0f), 0.0f, "moving_caster_3"},
    {2.0f, vec2(0.0f), 0.0f, "moving_caster_4"},
    {2.0f, vec2(0.0f), 0.0f, "moving_caster_5"},
    {2.0f, vec2(0.0f), 0.0f, "moving_caster_6"},
    {2.0f, vec2(0.0f), 0.0f, "moving_caster_7"},
    {2.0f, vec2(0.0f), 0.0f, "moving_caster_8"},
};

constexpr IRVideo::AutoScreenshotShot kVoxelEntityCubeShots[] = {
    {2.0f, vec2(0.0f), 0.35f, "voxel_entity_cube_zoom2_yaw20"},
    {4.0f, vec2(0.0f), 0.35f, "voxel_entity_cube_zoom4_yaw20"},
    {2.0f, vec2(0.0f), 0.7f, "voxel_entity_cube_zoom2_yaw40"},
    {2.0f, vec2(0.0f), 0.0f, "voxel_entity_cube_zoom2_yaw0"},
};

constexpr IRVideo::AutoScreenshotShot kViewportPortraitShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "portrait_world_z1"},
    {1.0f, vec2(0, 0), IRMath::kHalfPi, "portrait_world_z1_world_yaw90"},
};

constexpr IRVideo::AutoScreenshotShot kViewportLodSwapShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "portrait_lod_swap_z1"},
};

constexpr IRVideo::AutoScreenshotShot kNativeTextSampleShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "native_text_sample"},
    {1.0f, vec2(0, 0), 0.0f, "native_text_32px"},
};
constexpr IRVideo::AutoScreenshotShot kNativeTextSampleScale2Shots[] = {
    {1.0f, vec2(0, 0), 0.0f, "native_text_sample_scale2"},
    {1.0f, vec2(0, 0), 0.0f, "native_text_32px_scale2"},
};
constexpr IRVideo::AutoScreenshotShot kNativeTextSampleScale3Shots[] = {
    {1.0f, vec2(0, 0), 0.0f, "native_text_sample_scale3"},
};
constexpr IRVideo::AutoScreenshotShot kNativeTextFallbackShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "native_text_fallback"},
};

constexpr IRVideo::AutoScreenshotShot kTextSizeSampleShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "text_size_sample"},
};
constexpr IRVideo::AutoScreenshotShot kVoxelTextSampleShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "voxel_text_sample"},
};
constexpr IRVideo::AutoScreenshotShot kCanvasImageSampleShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "canvas_image_sample"},
};
constexpr IRVideo::AutoScreenshotShot kFramebufferImageSampleShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "framebuffer_image_sample"},
};
constexpr IRVideo::AutoScreenshotShot kImageRotationSampleShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "image_rotation_sample"},
};

bool sceneSweepsCamera(Scene scene) {
    return scene == Scene::PIVOT_FOCUS_DEMO || scene == Scene::PIVOT_VERIFY ||
           scene == Scene::ZOOM_SWEEP;
}

constexpr bool captureFixtureOutranksScene(Scene scene) {
    switch (scene) {
    case Scene::PIVOT_FOCUS_DEMO:
    case Scene::PIVOT_VERIFY:
    case Scene::ZOOM_SWEEP:
    case Scene::SDF_VOXEL:
    case Scene::VOXEL_ENTITY_CUBE:
    case Scene::AO_CONTACT_PROBE:
    case Scene::MOVING_CASTER:
        return false;
    case Scene::DEFAULT:
    case Scene::ROTATION_PICK:
    case Scene::ZOOM_CALIBRATION:
    case Scene::GPU_VOXEL_SMOKE:
    case Scene::CULL_EVICT_TEST:
    case Scene::GUI_TEST:
    case Scene::CONTINUOUS_ZOOM_GUI_TEST:
    case Scene::LOD_SCENE:
    case Scene::LOD_ZOOM_PROFILE:
    case Scene::LOD_DENSE_SWAP:
    case Scene::VIEWPORT_PORTRAIT:
    case Scene::NATIVE_TEXT_FALLBACK:
    case Scene::NATIVE_TEXT_SAMPLE:
    case Scene::TEXT_SIZE_SAMPLE:
    case Scene::VOXEL_TEXT_SAMPLE:
    case Scene::CANVAS_IMAGE_SAMPLE:
    case Scene::IMAGE_ROTATION_SAMPLE:
    case Scene::FRAMEBUFFER_IMAGE_SAMPLE:
    case Scene::LOAD_PREFAB:
        return true;
    }
    return false;
}

bool setCaptureFixtureShots(
    ShapeDebugState &state, IRVideo::AutoScreenshotConfig &cfg, const CaptureCallbacks &callbacks
) {
    if (GlitchFixture::shot(state.glitchMode_) != nullptr &&
        state.glitchMode_ != GlitchFixture::Mode::NONE &&
        state.glitchMode_ != GlitchFixture::Mode::STANDARD_OFF) {
        cfg.shots_ = GlitchFixture::shot(state.glitchMode_);
        cfg.numShots_ = 1;
        cfg.onCaptureFrame_ = [](int) { GlitchFixture::logProbe("capture", true); };
        return true;
    }
    if (PostEffectsFixture::captures(state.postEffectsMode_)) {
        cfg.shots_ = PostEffectsFixture::shot(state.postEffectsMode_);
        cfg.numShots_ = 1;
        cfg.onCaptureFrame_ = callbacks.postEffectsCapture_;
        return true;
    }
    if (state.glitchSubject_.captures()) {
        cfg.shots_ = state.glitchSubject_.shots(cfg.numShots_);
        if (cfg.numShots_ == 1) {
            cfg.settleFrames_ = GlitchSubjectFixture::kSettleFrames;
        }
        cfg.onCaptureFrame_ = callbacks.glitchSubjectCapture_;
        return true;
    }
    return false;
}

} // namespace

const IRVideo::AutoScreenshotShot &IRShapeDebug::defaultViewShot() {
    static_assert(std::string_view{kShots[kDefaultViewIndex].label_} == "zoom2_origin");
    return kShots[kDefaultViewIndex];
}

void IRShapeDebug::appendAutoScreenshotSystem(
    ShapeDebugState &state,
    std::list<IRSystem::SystemId> &renderPipeline,
    const CaptureCallbacks &callbacks
) {
    IRVideo::AutoScreenshotConfig cfg{};
    cfg.warmupFrames_ = state.autoWarmupFrames_;
    cfg.settleFrames_ = 3;
    if (state.scene_ == Scene::ZOOM_CALIBRATION || state.scene_ == Scene::ZOOM_SWEEP ||
        state.shapeSampleProbe_) {
        cfg.onCaptureFrame_ = callbacks.shapeDebugCapture_;
    }
    bool useGuiTestCycler = false;
    if (state.cullValidate_) {
        const float sweepZoom = state.initialZoom_ > 0.0f ? state.initialZoom_ : 4.0f;
        constexpr int kYawSteps = 8;
        // The freeze reference (zoom 1 at the origin) sees every sweep pose, so a
        // frozen frame is the ground truth for the live frame at the same pose:
        // live shot i pairs with frozen shot i + posesPerPhase + 1.
        const vec2 kPanOffsets[] = {vec2(12, 0), vec2(-12, 0), vec2(0, 12), vec2(0, -12)};
        constexpr int kNumPans = std::size(kPanOffsets);
        const int posesPerPhase = kYawSteps + kNumPans;
        const int totalShots = posesPerPhase * 2 + 2;
        state.cullValidateShotLabels_.reserve(totalShots);
        state.cullValidateShots_.reserve(totalShots);

        const auto emitShot = [&](float zoom,
                                  vec2 camera,
                                  float yaw,
                                  const char *format,
                                  int index,
                                  IRVideo::CullAction action) {
            auto &label = state.cullValidateShotLabels_.emplace_back();
            std::snprintf(label.data(), label.size(), format, index);
            IRVideo::AutoScreenshotShot shot{};
            shot.zoom_ = zoom;
            shot.cameraIso_ = camera;
            const vec3 onDepth0 = IRMath::isoPixelToPos3D(-camera, 0.0f);
            shot.pivotFocusWorld_ = IRMath::isoDepthShift(onDepth0, -onDepth0.z);
            shot.hasPivotFocus_ = true;
            shot.yawRadians_ = yaw;
            shot.label_ = label.data();
            shot.cullAction_ = action;
            state.cullValidateShots_.push_back(shot);
        };

        const auto emitPhase = [&](const char *format) {
            for (int i = 0; i < kYawSteps; ++i) {
                const float yaw =
                    (static_cast<float>(i) / static_cast<float>(kYawSteps)) * IRMath::kTwoPi;
                emitShot(sweepZoom, vec2(0, 0), yaw, format, i, IRVideo::CullAction::NONE);
            }
            for (int i = 0; i < kNumPans; ++i) {
                emitShot(
                    sweepZoom,
                    kPanOffsets[i],
                    IRMath::kQuarterPi,
                    format,
                    kYawSteps + i,
                    IRVideo::CullAction::NONE
                );
            }
        };

        emitPhase("cv_live_%03d");
        emitShot(1.0f, vec2(0, 0), 0.0f, "cv_freeze_ref_%03d", 0, IRVideo::CullAction::FREEZE);
        emitPhase("cv_frozen_%03d");
        emitShot(sweepZoom, vec2(0, 0), 0.0f, "cv_unfreeze_%03d", 0, IRVideo::CullAction::UNFREEZE);

        cfg.shots_ = state.cullValidateShots_.data();
        cfg.numShots_ = static_cast<int>(state.cullValidateShots_.size());
        cfg.onCaptureFrame_ = callbacks.cullValidateCapture_;
        IR_LOG_INFO(
            "Cull-validate sweep: {} poses/phase, {} total shots (live + frozen) at zoom={}",
            posesPerPhase,
            cfg.numShots_,
            sweepZoom
        );
    } else if (state.spinYawDegPerSec_ > 0.0f) {
        const float sweepZoom = state.initialZoom_ > 0.0f ? state.initialZoom_ : 4.0f;
        const int numShots = IRMath::max(2, state.spinYawShotCount_);
        const bool useSpinShapeCrop = !state.spinShapeType_.empty();
        if (useSpinShapeCrop) {
            ivec2 framebuffer{0, 0};
            IRWindow::getFramebufferSize(framebuffer);
            const int side = IRMath::max(64, IRMath::min(framebuffer.x, framebuffer.y) / 2);
            state.spinShapeCrop_ =
                {(framebuffer.x - side) / 2, (framebuffer.y - side) / 2, side, side, "center"};
        }
        emitSweepShots(
            state.spinYawShots_,
            state.spinYawShotLabels_,
            numShots,
            [numShots](auto &label, int i) {
                std::snprintf(label.data(), label.size(), "spin_yaw_%03d_of_%03d", i, numShots);
            },
            [&](int i) {
                const float yaw =
                    (static_cast<float>(i) / static_cast<float>(numShots)) * IRMath::kTwoPi;
                IRVideo::AutoScreenshotShot shot{sweepZoom, vec2(0, 0), yaw};
                if (useSpinShapeCrop) {
                    shot.crops_ = &state.spinShapeCrop_;
                    shot.numCrops_ = 1;
                }
                return shot;
            }
        );
        cfg.shots_ = state.spinYawShots_.data();
        cfg.numShots_ = static_cast<int>(state.spinYawShots_.size());
        if (IREngine::args().getFlag("--spin-shape-floor")) {
            cfg.onCaptureFrame_ = [](int shotIndex) {
                const vec2 step = IRRender::getTriangleStepSizeScreen();
                const ivec2 viewport = IRRender::getViewport();
                const vec2 camera = IRRender::getEffectiveCameraIso();
                IR_LOG_INFO(
                    "SHADOW-FOOTPRINT shot={} subdivisions={} step={},{} viewport={},{} "
                    "camera={},{}",
                    shotIndex,
                    IRRender::getVoxelRenderEffectiveSubdivisions(),
                    step.x,
                    step.y,
                    viewport.x,
                    viewport.y,
                    camera.x,
                    camera.y
                );
            };
        }
        IR_LOG_INFO(
            "Spin-yaw sweep: {} shots across one rotation at zoom={}",
            cfg.numShots_,
            sweepZoom
        );
    } else if (state.panSweep_ && !sceneSweepsCamera(state.scene_)) {
        const float sweepZoom = state.initialZoom_ > 0.0f ? state.initialZoom_ : 4.0f;
        const float sweepYaw = state.initialYawSet_ ? state.initialYaw_ : IRMath::kQuarterPi;
        const int numShots =
            IRMath::max(2, state.autoWarmupFrames_ > 0 ? state.spinYawShotCount_ : 24);
        const vec2 base = vec2(16.0f, 16.0f);
        emitSweepShots(
            state.panSweepShots_,
            state.panSweepShotLabels_,
            numShots,
            [numShots](auto &label, int i) {
                std::snprintf(label.data(), label.size(), "pan_sweep_%03d_of_%03d", i, numShots);
            },
            [&](int i) {
                const float t = static_cast<float>(i) / static_cast<float>(numShots - 1);
                IRVideo::AutoScreenshotShot shot{};
                shot.zoom_ = sweepZoom;
                shot.cameraIso_ = base + vec2(2.0f * t, 0.0f);
                shot.yawRadians_ = sweepYaw;
                return shot;
            }
        );
        cfg.shots_ = state.panSweepShots_.data();
        cfg.numShots_ = static_cast<int>(state.panSweepShots_.size());
        IR_LOG_INFO(
            "Pan-sweep: {} shots, cameraIso ({},{})->({},{}) at yaw={} rad zoom={}",
            cfg.numShots_,
            base.x,
            base.y,
            base.x + 2.0f,
            base.y,
            sweepYaw,
            sweepZoom
        );
    } else if (state.yawSweep_ && !sceneSweepsCamera(state.scene_)) {
        const float sweepZoom = state.initialZoom_ > 0.0f ? state.initialZoom_ : 4.0f;
        constexpr int kNumShots = 24;
        emitSweepShots(
            state.yawSweepShots_,
            state.yawSweepShotLabels_,
            kNumShots,
            [](auto &label, int i) {
                std::snprintf(label.data(), label.size(), "yaw_sweep_%03d_of_%03d", i, kNumShots);
            },
            [&](int i) {
                const float t = static_cast<float>(i) / static_cast<float>(kNumShots - 1);
                IRVideo::AutoScreenshotShot shot{};
                shot.zoom_ = sweepZoom;
                shot.cameraIso_ = vec2(0.0f, 0.0f);
                shot.yawRadians_ = state.yawSweepLo_ + (state.yawSweepHi_ - state.yawSweepLo_) * t;
                return shot;
            }
        );
        cfg.shots_ = state.yawSweepShots_.data();
        cfg.numShots_ = static_cast<int>(state.yawSweepShots_.size());
        IR_LOG_INFO(
            "Yaw-sweep: {} shots, yaw {}->{} rad at cameraIso (0,0) zoom={}",
            cfg.numShots_,
            state.yawSweepLo_,
            state.yawSweepHi_,
            sweepZoom
        );
    } else if (
        !captureFixtureOutranksScene(state.scene_) || !setCaptureFixtureShots(state, cfg, callbacks)
    ) {
        switch (state.scene_) {
        case Scene::PIVOT_FOCUS_DEMO: {
            const float sweepZoom = state.initialZoom_ > 0.0f ? state.initialZoom_ : 4.0f;
            const vec2 centerPan = -IRMath::pos3DtoPos2DIso(kPivotPillarCenter);
            const float yaws[] =
                {0.0f, IRMath::kHalfPi, IRMath::kPi, 3.0f * IRMath::kHalfPi, IRMath::kQuarterPi};
            emitSweepShots(
                state.pivotFocusShots_,
                state.pivotFocusShotLabels_,
                static_cast<int>(std::size(yaws)),
                [](auto &label, int i) {
                    std::snprintf(label.data(), label.size(), "pivot_focus_yaw_%03d", i);
                },
                [&](int i) {
                    IRVideo::AutoScreenshotShot shot{};
                    shot.zoom_ = sweepZoom;
                    shot.cameraIso_ = centerPan;
                    shot.yawRadians_ = yaws[i];
                    shot.crops_ = kCropsPivotPillar;
                    shot.numCrops_ = std::size(kCropsPivotPillar);
                    shot.pivotFocusWorld_ = kPivotPillarCenter;
                    shot.hasPivotFocus_ = true;
                    return shot;
                }
            );
            cfg.shots_ = state.pivotFocusShots_.data();
            cfg.numShots_ = static_cast<int>(state.pivotFocusShots_.size());
            IR_LOG_INFO(
                "Pivot-focus demo: {} yaw shots pinned on pillar ({}, {}, {}) at zoom={}",
                cfg.numShots_,
                kPivotPillarCenter.x,
                kPivotPillarCenter.y,
                kPivotPillarCenter.z,
                sweepZoom
            );
            break;
        }
        case Scene::PIVOT_VERIFY: {
            const float sweepZoom = state.initialZoom_ > 0.0f ? state.initialZoom_ : 4.0f;
            const bool explicitFocus = state.pivotVerifyBlock_ == PivotVerifyBlock::FOCUS_CTR ||
                                       state.pivotVerifyBlock_ == PivotVerifyBlock::FOCUS_OFF;
            vec2 pan;
            if (explicitFocus) {
                pan = -IRMath::pos3DtoPos2DIso(kPivotPillarCenter);
                if (state.pivotVerifyBlock_ == PivotVerifyBlock::FOCUS_OFF) {
                    pan += kPivotVerifyOffCenterIso;
                }
            } else {
                pan = pivotVerifyDefaultPan();
            }
            const float sweepYaws[] = {
                0.0f,
                IRMath::kPi / 6.0f,
                IRMath::kQuarterPi,
                IRMath::kHalfPi,
                2.0f * IRMath::kPi / 3.0f,
                IRMath::kPi,
                IRMath::kPi + IRMath::kQuarterPi,
                3.0f * IRMath::kHalfPi,
                IRMath::kTwoPi - IRMath::kQuarterPi
            };
            const float baseYaw = pivotVerifyBaseYaw(state);
            const float acquireYaws[] = {
                baseYaw,
                baseYaw,
                baseYaw + kPivotVerifyAcquireYawStep,
                baseYaw + 2.0f * kPivotVerifyAcquireYawStep
            };
            const vec2 acquirePans[] = {pan + kPivotVerifyAcquireBackgroundIso, pan, pan, pan};
            const bool acquireBlock =
                state.pivotVerifyBlock_ == PivotVerifyBlock::ACQUIRE_CONTINUITY;
            const float *yaws = acquireBlock ? acquireYaws : sweepYaws;
            const int numShots = acquireBlock ? static_cast<int>(std::size(acquireYaws))
                                              : static_cast<int>(std::size(sweepYaws));
            emitSweepShots(
                state.pivotVerifyShots_,
                state.pivotVerifyShotLabels_,
                numShots,
                [&](auto &label, int i) {
                    std::snprintf(
                        label.data(),
                        label.size(),
                        "pv_%s_yaw_%03d",
                        pivotVerifyBlockName(state.pivotVerifyBlock_),
                        i
                    );
                },
                [&](int i) {
                    IRVideo::AutoScreenshotShot shot{};
                    shot.zoom_ = sweepZoom;
                    shot.cameraIso_ = acquireBlock ? acquirePans[i] : pan;
                    shot.yawRadians_ = yaws[i];
                    if (explicitFocus) {
                        shot.pivotFocusWorld_ = kPivotPillarCenter;
                        shot.hasPivotFocus_ = true;
                    }
                    return shot;
                }
            );
            cfg.shots_ = state.pivotVerifyShots_.data();
            cfg.numShots_ = static_cast<int>(state.pivotVerifyShots_.size());
            cfg.onCaptureFrame_ = callbacks.pivotFocusCapture_;
            useGuiTestCycler = state.pivotVerifyBlock_ == PivotVerifyBlock::CURSOR_LATCH;
            // The cursor-latch hook injects the cursor from live camera terms, so
            // these shots carry no input table.
            if (useGuiTestCycler) {
                state.cursorLatchShots_.reserve(state.pivotVerifyShots_.size());
                for (const IRVideo::AutoScreenshotShot &shot : state.pivotVerifyShots_) {
                    state.cursorLatchShots_.push_back(IRVideo::GuiTestShot{shot, nullptr, 0});
                }
            }
            const vec3 probeCenter = pivotVerifyProbeCenter(state);
            IR_LOG_INFO(
                "Pivot-verify block '{}': {} yaw shots, pan ({},{}), probe ({},{},{}) at zoom={}",
                pivotVerifyBlockName(state.pivotVerifyBlock_),
                cfg.numShots_,
                pan.x,
                pan.y,
                probeCenter.x,
                probeCenter.y,
                probeCenter.z,
                sweepZoom
            );
            break;
        }
        case Scene::ZOOM_SWEEP: {
            const float sweepYaw = state.initialYawSet_ ? state.initialYaw_ : 0.0f;
            const int numShots = state.zoomSweepCount_;
            // Half a cell keeps the calibration cube's near edge clear of a raster
            // tie in every graded shot.
            const vec2 pan = state.panSweep_ ? vec2(0.5f, 0.0f) : vec2(0.0f);
            emitSweepShots(
                state.zoomSweepShots_,
                state.zoomSweepShotLabels_,
                numShots,
                [numShots](auto &label, int i) {
                    std::snprintf(
                        label.data(),
                        label.size(),
                        "zoom_sweep_%03d_of_%03d",
                        i,
                        numShots
                    );
                },
                [&](int i) {
                    const float t = static_cast<float>(i) / static_cast<float>(numShots - 1);
                    IRVideo::AutoScreenshotShot shot{};
                    shot.zoom_ =
                        state.zoomSweepFrom_ + (state.zoomSweepTo_ - state.zoomSweepFrom_) * t;
                    shot.cameraIso_ = kZoomCalibrationCamera + pan * t;
                    shot.yawRadians_ = sweepYaw;
                    return shot;
                }
            );
            cfg.shots_ = state.zoomSweepShots_.data();
            cfg.numShots_ = static_cast<int>(state.zoomSweepShots_.size());
            IR_LOG_INFO(
                "Zoom-sweep: {} shots, zoom {}->{} at cameraIso ({},{})->({},{}) yaw={} rad, "
                "policy={}",
                cfg.numShots_,
                state.zoomSweepFrom_,
                state.zoomSweepTo_,
                kZoomCalibrationCamera.x,
                kZoomCalibrationCamera.y,
                kZoomCalibrationCamera.x + pan.x,
                kZoomCalibrationCamera.y + pan.y,
                sweepYaw,
                state.zoomContinuous_ ? "continuous" : "snapped"
            );
            break;
        }
        case Scene::SDF_VOXEL:
            if (state.sdfVoxelPose_ == SdfVoxelScene::Pose::REST) {
                IRVideo::setAutoScreenshotShots(cfg, SdfVoxelScene::shots_);
            } else {
                IRVideo::setAutoScreenshotShots(cfg, SdfVoxelScene::posedShots_);
            }
            break;
        case Scene::VOXEL_ENTITY_CUBE:
            IRVideo::setAutoScreenshotShots(cfg, kVoxelEntityCubeShots);
            break;
        case Scene::AO_CONTACT_PROBE:
            IRVideo::setAutoScreenshotShots(cfg, kAoContactShots);
            break;
        case Scene::MOVING_CASTER:
            IRVideo::setAutoScreenshotShots(cfg, kMovingCasterShots);
            cfg.onCaptureFrame_ = callbacks.movingCasterCapture_;
            break;
        case Scene::LOD_SCENE:
            IRVideo::setAutoScreenshotShots(cfg, LodScene::shots_);
            cfg.settleFrames_ = IRConstants::kPrefabPartsTierSettleTicks + 12;
            cfg.onCaptureFrame_ = callbacks.lodSceneCapture_;
            break;
        case Scene::LOD_ZOOM_PROFILE:
            IRVideo::setAutoScreenshotShots(cfg, LodZoomProfileScene::shots_);
            cfg.onCaptureFrame_ = callbacks.lodZoomProfileCapture_;
            break;
        case Scene::LOD_DENSE_SWAP:
            cfg.shots_ = lodDenseSwapShots().data();
            cfg.numShots_ = static_cast<int>(lodDenseSwapShots().size());
            break;
        case Scene::VIEWPORT_PORTRAIT:
            if (state.viewportLodSwap_) {
                IRVideo::setAutoScreenshotShots(cfg, kViewportLodSwapShots);
            } else {
                IRVideo::setAutoScreenshotShots(cfg, kViewportPortraitShots);
            }
            break;
        case Scene::NATIVE_TEXT_FALLBACK:
            IRVideo::setAutoScreenshotShots(cfg, kNativeTextFallbackShots);
            break;
        case Scene::NATIVE_TEXT_SAMPLE:
            if (state.textScale_ == 2) {
                IRVideo::setAutoScreenshotShots(cfg, kNativeTextSampleScale2Shots);
                cfg.onCaptureFrame_ = [](int shotIndex) {
                    if (shotIndex == 0) {
                        addNativeTextStrikeSample(16);
                    }
                };
            } else if (state.textScale_ == 3) {
                IRVideo::setAutoScreenshotShots(cfg, kNativeTextSampleScale3Shots);
            } else {
                IRVideo::setAutoScreenshotShots(cfg, kNativeTextSampleShots);
                cfg.onCaptureFrame_ = [](int shotIndex) {
                    if (shotIndex == 0) {
                        addNativeTextStrikeSample(32);
                    }
                };
            }
            break;
        case Scene::TEXT_SIZE_SAMPLE:
            IRVideo::setAutoScreenshotShots(cfg, kTextSizeSampleShots);
            break;
        case Scene::VOXEL_TEXT_SAMPLE:
            IRVideo::setAutoScreenshotShots(cfg, kVoxelTextSampleShots);
            break;
        case Scene::CANVAS_IMAGE_SAMPLE:
            IRVideo::setAutoScreenshotShots(cfg, kCanvasImageSampleShots);
            break;
        case Scene::IMAGE_ROTATION_SAMPLE:
            IRVideo::setAutoScreenshotShots(cfg, kImageRotationSampleShots);
            break;
        case Scene::FRAMEBUFFER_IMAGE_SAMPLE:
            IRVideo::setAutoScreenshotShots(cfg, kFramebufferImageSampleShots);
            break;
        case Scene::LOAD_PREFAB:
            buildLoadPrefabShots(state);
            cfg.shots_ = state.loadPrefabShots_.data();
            cfg.numShots_ = static_cast<int>(state.loadPrefabShots_.size());
            // The parts follow a tier change once the tier has settled and their
            // spawns have flushed.
            cfg.settleFrames_ = IRConstants::kPrefabPartsTierSettleTicks + 3;
            break;
        case Scene::DEFAULT:
        case Scene::ROTATION_PICK:
        case Scene::ZOOM_CALIBRATION:
        case Scene::GPU_VOXEL_SMOKE:
        case Scene::CULL_EVICT_TEST:
        case Scene::GUI_TEST:
        case Scene::CONTINUOUS_ZOOM_GUI_TEST:
            IRVideo::setAutoScreenshotShots(cfg, kShots);
            break;
        }
    }
    // Ahead of the cycler, so the tracker reads a frame before the next shot's
    // pose lands.
    if (pivotVerifyIsDefaultBlock(state)) {
        renderPipeline.push_back(
            IRSystem::createFrameSystem("ShapeDebugPivotFocusTrack", [&state]() {
                trackPivotFocusFrame(state);
            })
        );
    }
    if (useGuiTestCycler) {
        IRVideo::GuiTestConfig guiCfg{};
        guiCfg.warmupFrames_ = cfg.warmupFrames_;
        guiCfg.settleFrames_ = cfg.settleFrames_;
        guiCfg.shots_ = state.cursorLatchShots_.data();
        guiCfg.numShots_ = static_cast<int>(state.cursorLatchShots_.size());
        guiCfg.onAssertFrame_ = callbacks.cursorLatchAssert_;
        renderPipeline.push_back(IRVideo::createGuiTestSystem(guiCfg));
    } else {
        renderPipeline.push_back(IRVideo::createAutoScreenshotSystem(cfg));
    }
}
