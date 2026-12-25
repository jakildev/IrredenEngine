#include "pointer_pick_fixtures.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <algorithm>
#include <array>
#include <cstddef>

namespace IRShapeDebug {
namespace {

// Renders a sample may wait for its own pick record before it counts as a
// miss. A run where no record ever arrives must still FAIL inside fleet-run's
// 180 s timeout: 288 cube samples x this budget renders.
constexpr int kRotationPickWaitBudget = 16;

namespace LateCameraWrite {
constexpr int kFirstWriteFrame = 40;
// From kFirstWriteFrame: a write on a rejecting frame, one inside its
// stand-down window, and one after the refilled window has expired.
constexpr std::array<int, 3> kWriteOffsets = {0, 4, 16};
constexpr int kStandDown = IRComponents::C_PerAxisTrixelCanvases::kRejectionStandDownFrames;
static_assert(kWriteOffsets[1] > kWriteOffsets[0] && kWriteOffsets[1] < kStandDown);
static_assert(kWriteOffsets[2] > kWriteOffsets[1] + kStandDown);
constexpr int kCheckFromFrame = kFirstWriteFrame - 8;
constexpr int kLastFrame = kFirstWriteFrame + kWriteOffsets[2] + kStandDown + 2;
constexpr float kYawStep = 0.05f;

} // namespace LateCameraWrite

// The voxel raster is centered on its authored cell; +Z points down.
// Continuous-yaw probes use an independent forward projection, so this
// oracle also runs against the renderer without its yaw-aware cursor helper.
ivec2 rotationPickScreenPixel(vec3 world) {
    const float yaw = IRPrefab::Camera::getYaw();
    if (IRPrefab::Camera::computeYawSplit(yaw).second == 0.0f) {
        return IRRender::worldPos3DToMouseScreenPx(
            kHoverParityVoxelWorld + vec3(0.0f, 0.0f, -0.375f)
        );
    }
    const vec2 iso = IRMath::pos3DtoPos2DIsoYawed(world, yaw);
    const vec2 screen =
        iso + IRRender::getEffectiveCameraIso() +
        IRRender::getMainCanvasSizeTrixels() / IRRender::getCameraZoom() / vec2(2.0f);
    return IRMath::roundVec(
        IRInput::getMousePosition() +
        IRRender::framebufferPxToWindowPoints(
            screen * IRRender::getTriangleStepSizeScreen() - IRRender::getMousePositionOutputView()
        )
    );
}

void buildRotationPickSamples(ShapeDebugState &state) {
    const auto &cubeTargets = state.rotationPick_.cubeTargets_;
    if (state.rotationPickMode_ == RotationPickMode::TIE ||
        state.rotationPickMode_ == RotationPickMode::CUBE) {
        for (int group = 0; group < 4; ++group) {
            const int degrees = kRotationPickDegrees[group * 2];
            IRPrefab::Camera::setYaw(IRMath::radians(static_cast<float>(degrees)));
            if (state.rotationPickMode_ == RotationPickMode::CUBE) {
                for (const auto &[world, entity] : cubeTargets) {
                    state.rotationPick_.samples_.push_back(
                        {degrees, rotationPickScreenPixel(world), entity, group}
                    );
                }
                continue;
            }
            ivec2 low(1000000), high(-1000000);
            for (int corner = 0; corner < 8; ++corner) {
                const auto pixel = rotationPickScreenPixel(
                    kHoverParityVoxelWorld +
                    vec3(corner & 1, (corner >> 1) & 1, (corner >> 2) & 1) - vec3(0.5f)
                );
                low = IRMath::min(low, pixel);
                high = IRMath::max(high, pixel);
            }
            for (int y = low.y; y <= high.y; ++y) {
                for (int x = low.x; x <= high.x; ++x) {
                    state.rotationPick_.samples_.push_back(
                        {degrees, ivec2(x, y), state.rotationPick_.entity_, group}
                    );
                }
            }
        }
    }
    IRPrefab::Camera::setYaw(0.0f);
}

} // namespace

void initRotationPickFixture(ShapeDebugState &state) {
    IRRender::setSubdivisionMode(IRRender::SubdivisionMode::NONE);
    IRRender::setCameraZoom(kHoverParityZoom);
    IRRender::setCameraPosition2DIso(-IRMath::pos3DtoPos2DIso(kRotationPickAim));
    IRRender::setRotationPivotFocus(kRotationPickAim);
    auto &cubeTargets = state.rotationPick_.cubeTargets_;
    if (state.rotationPickMode_ == RotationPickMode::CUBE) {
        IRRender::setCameraZoom(8.0f);
        const vec3 focus = kVoxelEntityCubeOrigin + vec3(3.0f) + kVoxelEntityCubeTwinOffset * 0.5f;
        IRRender::setCameraPosition2DIso(-IRMath::pos3DtoPos2DIso(focus));
        IRRender::setRotationPivotFocus(focus);
        for (int z = 0; z < kVoxelEntityCubeSize; ++z) {
            for (int y = 0; y < kVoxelEntityCubeSize; ++y) {
                for (int x = 0; x < kVoxelEntityCubeSize; ++x) {
                    const vec3 origin = kVoxelEntityCubeOrigin + vec3(x, y, z);
                    const auto entity = createCornerVoxel(origin, kVoxelEntityCubeColor);
                    if (z == 0)
                        cubeTargets.emplace_back(origin + vec3(0.0f, 0.0f, -0.5f), entity);
                }
            }
        }
        const auto twin = IREntity::createEntity(
            C_LocalTransform{kVoxelEntityCubeOrigin + kVoxelEntityCubeTwinOffset},
            C_VoxelSetNew{ivec3(kVoxelEntityCubeSize), kVoxelEntityCubeColor, EntityAnchor::CORNER}
        );
        for (int y = 0; y < kVoxelEntityCubeSize; ++y) {
            for (int x = 0; x < kVoxelEntityCubeSize; ++x) {
                cubeTargets.emplace_back(
                    kVoxelEntityCubeOrigin + kVoxelEntityCubeTwinOffset + vec3(x, y, -0.5f),
                    twin
                );
            }
        }
    } else {
        if (state.rotationPickMode_ == RotationPickMode::TIE) {
            for (int group = 0; group < 4; ++group) {
                const float yaw =
                    IRMath::radians(static_cast<float>(kRotationPickDegrees[group * 2]));
                const auto cardinal =
                    IRMath::rasterYawCardinalIndex(IRPrefab::Camera::computeYawSplit(yaw).first);
                const ivec3 offset = IRMath::rotateCardinalZInvI(ivec3(-1), cardinal);
                IR_ASSERT(
                    IRMath::pos3DtoPos2DIso(IRMath::rotateCardinalZ(offset, cardinal)) == ivec2(0),
                    "tie fixture nearer voxel must share the farther voxel's cardinal store cell"
                );
                state.rotationPick_.tiePositions_[group] = kHoverParityVoxelWorld + vec3(offset);
            }
            state.rotationPick_.nearer_ =
                createCornerVoxel(state.rotationPick_.tiePositions_[0], kHoverParityColor);
        }
        state.rotationPick_.entity_ = createCornerVoxel(kHoverParityVoxelWorld, kHoverParityColor);
        if (state.rotationPickMode_ == RotationPickMode::TIE) {
            const auto other = createCornerVoxel(kHoverParityVoxelWorld, kHoverParityColor);
            if (IREntity::getComponent<C_VoxelSetNew>(other).voxelStartIdx_ <
                IREntity::getComponent<C_VoxelSetNew>(state.rotationPick_.entity_).voxelStartIdx_) {
                state.rotationPick_.entity_ = other;
            }
            // A later private-pool upload must not replace main-pool overflow owners.
            auto privateCanvas = IRPrefab::EntityCanvas::createWithVoxelPool(
                "rotationPickPrivate",
                ivec2(16),
                ivec3(4),
                true
            );
            privateCanvas.visible_ = false;
            IREntity::createEntity(
                privateCanvas,
                C_VoxelSetNew{
                    ivec3(4),
                    kHoverParityColor,
                    EntityAnchor::CORNER,
                    privateCanvas.canvasEntity_
                }
            );
        }
    }
    state.rotationPick_.assertion_[0] =
        IRPrefab::GuiTest::hoveredEntityId(state.rotationPick_.entity_, "rotation_pick_owner", 3);
    IRPrefab::Camera::setYaw(0.0f);
}

void onRotationPickGuiFrame(ShapeDebugState &state, int index, bool capture) {
    IRInput::injectMouseMove(rotationPickScreenPixel(kRotationPickAim));
    IRPrefab::GuiTest::onFrame(
        state.rotationPick_.latch_,
        index,
        capture,
        state.rotationPick_.shots_[index].render_.label_,
        state.rotationPick_.assertion_,
        1
    );
}

void tickRotationPickSweep(ShapeDebugState &state) {
    if (state.rotationPick_.frame_ < 0) {
        IRPrefab::Camera::setYaw(0.0f);
        IRInput::injectMouseMove(rotationPickScreenPixel(kRotationPickAim));
        ++state.rotationPick_.frame_;
        return;
    }
    if (state.rotationPick_.frame_ == 0 && state.rotationPick_.samples_.empty())
        buildRotationPickSamples(state);
    const bool sweep = state.rotationPickMode_ == RotationPickMode::SWEEP;
    const bool tie = state.rotationPickMode_ == RotationPickMode::TIE;
    const int count = sweep ? 360 : static_cast<int>(state.rotationPick_.samples_.size());
    if (state.rotationPick_.samplePending_) {
        // One read serves both the completion test and the grade: each read
        // drains the readback ring, so a second read may see a newer record.
        const IRRender::MouseTrixelPick pick = IRRender::getMouseTrixelPick();
        const bool completed = pick.frameId_ >= state.rotationPick_.sampleFrameId_;
        // The pose is held while waiting: every frame from the sample's own
        // frame on renders it, so any record at or after that frame grades it.
        if (!completed && state.rotationPick_.sampleWait_ < kRotationPickWaitBudget) {
            ++state.rotationPick_.sampleWait_;
            return;
        }
        state.rotationPick_.samplePending_ = false;
        state.rotationPick_.maxWait_ =
            IRMath::max(state.rotationPick_.maxWait_, state.rotationPick_.sampleWait_);
        state.rotationPick_.totalWait_ += state.rotationPick_.sampleWait_;
        state.rotationPick_.sampleWait_ = 0;
        const int previous = state.rotationPick_.frame_ - 1;
        const auto actual = pick.entity_;
        const auto expected =
            sweep ? state.rotationPick_.entity_ : state.rotationPick_.samples_[previous].expected_;
        const bool graded = completed && !pick.stale_;
        bool hit = graded && actual == expected;
        if (tie && graded) {
            const int group = state.rotationPick_.samples_[previous].group_;
            if (actual == state.rotationPick_.nearer_)
                ++state.rotationPick_.nearerHits_[group];
            if (actual == state.rotationPick_.entity_)
                ++state.rotationPick_.fartherHits_[group];
            if (actual == IREntity::kNullEntity)
                ++state.rotationPick_.backgroundHits_[group];
            hit = actual == IREntity::kNullEntity || actual == state.rotationPick_.nearer_ || hit;
        }
        if (!completed)
            ++state.rotationPick_.timeouts_;
        if (hit) {
            ++state.rotationPick_.hits_;
        } else {
            if (state.rotationPick_.misses_ < 12) {
                if (!completed) {
                    IR_LOG_ERROR(
                        "ROTATION-PICK timeout sample={} expected={} sample_frame={} "
                        "newest_frame={}",
                        previous,
                        expected,
                        state.rotationPick_.sampleFrameId_,
                        pick.frameId_
                    );
                } else if (pick.stale_) {
                    IR_LOG_ERROR(
                        "ROTATION-PICK stale sample={} expected={} actual={} frame={}",
                        previous,
                        expected,
                        actual,
                        pick.frameId_
                    );
                } else {
                    IR_LOG_ERROR(
                        "ROTATION-PICK miss sample={} expected={} actual={}",
                        previous,
                        expected,
                        actual
                    );
                }
            }
            ++state.rotationPick_.misses_;
        }
    }
    if (state.rotationPick_.frame_ == count) {
        state.rotationPickPassed_ = state.rotationPick_.hits_ == count;
        if (tie) {
            for (int group = 0; group < 4; ++group) {
                IR_LOG_INFO(
                    "ROTATION-PICK tie yaw={} nearer={} farther={} background={}",
                    kRotationPickDegrees[group * 2],
                    state.rotationPick_.nearerHits_[group],
                    state.rotationPick_.fartherHits_[group],
                    state.rotationPick_.backgroundHits_[group]
                );
                state.rotationPickPassed_ = state.rotationPickPassed_ &&
                                            state.rotationPick_.nearerHits_[group] > 0 &&
                                            state.rotationPick_.fartherHits_[group] > 0;
            }
        }
        IR_LOG_INFO(
            "ROTATION-PICK waits max={} total={} timeouts={}",
            state.rotationPick_.maxWait_,
            state.rotationPick_.totalWait_,
            state.rotationPick_.timeouts_
        );
        IR_LOG_INFO(
            "ROTATION-PICK {} frames={} hits={} misses={} result={}",
            sweep ? "sweep"
            : tie ? "tie"
                  : "cube",
            count,
            state.rotationPick_.hits_,
            state.rotationPick_.misses_,
            state.rotationPickPassed_ ? "PASS" : "FAIL"
        );
        IRWindow::closeWindow();
        return;
    }
    const int index = IRMath::max(state.rotationPick_.frame_, 0);
    const int degree = sweep ? index : state.rotationPick_.samples_[index].yawDegrees_;
    const float yaw = IRMath::radians(static_cast<float>(degree));
    IRPrefab::Camera::setYaw(yaw);
    if (tie) {
        const int group = state.rotationPick_.samples_[index].group_;
        const vec3 position = state.rotationPick_.tiePositions_[group];
        if (state.rotationPick_.tieGroup_ != group) {
            IREntity::getComponent<C_LocalTransform>(state.rotationPick_.nearer_).translation_ =
                position;
            state.rotationPick_.tieGroup_ = group;
        }
        // UPDATE must propagate the new pose before this render can grade a sample.
        if (IREntity::getComponent<C_WorldTransform>(state.rotationPick_.nearer_).translation_ !=
            position)
            return;
    }
    IRInput::injectMouseMove(
        sweep ? rotationPickScreenPixel(kRotationPickAim)
              : state.rotationPick_.samples_[index].cursor_
    );
    // Samples advance per render, independently of the fixed INPUT cadence.
    IRInput::getInputManager().tick();
    IRInput::getInputManager().advanceInputState(IRTime::Events::RENDER);
    state.rotationPick_.sampleFrameId_ = IRRender::device()->presentingFrameId();
    state.rotationPick_.samplePending_ = true;
    ++state.rotationPick_.frame_;
}

// ---------------------------------------------------------------------------
// Late camera write recovery (--late-camera-write-test)
// ---------------------------------------------------------------------------
// The ordering contract puts every camera write ahead of
// VOXEL_TO_TRIXEL_STAGE_1. This fixture breaks it on purpose: a system spliced
// ahead of TRIXEL_TO_FRAMEBUFFER moves the yaw on scheduled frames, and a probe
// after the composite checks the overflow rejection's recovery every frame. A
// frame that rejected is drawn at the placement its faces were tested at, the
// next kRejectionStandDownFrames frames keep the full lane, a write inside that
// window refills it, and a write after it expires latches again. Images are
// not graded.
void writeLateCamera(ShapeDebugState &state) {
    using namespace LateCameraWrite;
    LateCameraWriteState &s = state.lateCameraWrite_;
    ++s.frame_;
    const int offset = s.frame_ - kFirstWriteFrame;
    s.wroteThisFrame_ =
        std::find(kWriteOffsets.begin(), kWriteOffsets.end(), offset) != kWriteOffsets.end();
    if (s.wroteThisFrame_) {
        ++s.writes_;
        IRPrefab::Camera::setYaw(kLateCameraBaseYaw + kYawStep * static_cast<float>(s.writes_));
    }
}

void probeLateCamera(ShapeDebugState &state) {
    using namespace LateCameraWrite;
    LateCameraWriteState &s = state.lateCameraWrite_;
    if (s.frame_ < kCheckFromFrame) {
        return;
    }
    auto perAxis = IREntity::getComponentOptional<IRComponents::C_PerAxisTrixelCanvases>(
        IRRender::getCanvas("main")
    );
    if (!perAxis.has_value() || !(*perAxis.value()).isAllocated()) {
        IR_LOG_ERROR("LateCameraWrite frame {}: the per-axis set is not live", s.frame_);
        ++s.failures_;
        IRWindow::closeWindow();
        return;
    }
    const IRComponents::C_PerAxisTrixelCanvases &axes = *perAxis.value();
    // Stage 1 either rejected or spent one stand-down frame; the composite
    // then refilled the window if this frame's pose was written after stage 1.
    const bool expectTested = s.expectedStandDown_ == 0;
    if (!expectTested) {
        --s.expectedStandDown_;
    }
    if (s.wroteThisFrame_) {
        s.expectedStandDown_ = kStandDown;
        if (!expectTested) {
            s.refilled_ = true;
        } else if (s.writes_ == 1) {
            s.latched_ = true;
        } else {
            s.relatched_ = true;
        }
    }
    const bool ok = axes.scatterPlacementTested_ == expectTested &&
                    axes.rejectionStandDownFrames_ == s.expectedStandDown_;
    IR_LOG_INFO(
        "LateCameraWrite frame {}: write={} drawnAtTestedPlacement={} standDown={} "
        "(expected {} / {}) {}",
        s.frame_,
        s.wroteThisFrame_,
        axes.scatterPlacementTested_,
        axes.rejectionStandDownFrames_,
        expectTested,
        s.expectedStandDown_,
        ok ? "ok" : "MISMATCH"
    );
    if (!ok) {
        ++s.failures_;
    }
    if (s.frame_ >= kLastFrame) {
        IR_LOG_INFO(
            "LateCameraWrite: failures={} latched={} refilled={} relatched={} writes={}",
            s.failures_,
            s.latched_,
            s.refilled_,
            s.relatched_,
            s.writes_
        );
        IRWindow::closeWindow();
    }
}

bool lateCameraWritePassed(const ShapeDebugState &state) {
    const LateCameraWriteState &s = state.lateCameraWrite_;
    return s.failures_ == 0 && s.latched_ && s.refilled_ && s.relatched_ &&
           s.frame_ >= LateCameraWrite::kLastFrame;
}

// The GUI-test cyclers spliced ahead of TRIXEL_TO_FRAMEBUFFER write each shot's
// pose between VOXEL_TO_TRIXEL_STAGE_1 and the composite, outside the camera
// ordering contract, so those modes keep the full overflow lane for the whole
// run. The voxel system must exist already: the setter changes nothing before.
void keepFullOverflowLaneForGuiCycler() {
    [[maybe_unused]] const bool applied =
        IRPrefab::PerAxisCanvas::setOverflowRejectionEnabled(false);
    IR_ASSERT(applied, "VOXEL_TO_TRIXEL_STAGE_1 must be created before the GUI-test opt-out");
}

} // namespace IRShapeDebug
