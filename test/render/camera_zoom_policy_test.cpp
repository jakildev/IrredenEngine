#include <gtest/gtest.h>

#include <irreden/ir_constants.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_camera.hpp>
#include <irreden/render/components/component_camera_zoom_frame_state.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/components/component_zoom_level.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/spatial_pivot_state.hpp>
#include <irreden/render/systems/system_sprites_to_screen.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {

using IRComponents::C_Camera;
using IRComponents::C_CameraZoomFrameState;
using IRComponents::C_TrixelCanvasRenderBehavior;
using IRComponents::C_ZoomLevel;
using IRMath::dvec2;
using IRMath::ivec2;
using IRMath::vec2;
using IRRender::SubdivisionMode;
using IRRender::ZoomDensityRounding;

// The named camera entity as the render manager builds it, minus everything
// that needs a GPU: the policy, the zoom value, and the transient frame state.
// The system manager supplies the RENDER event tick a published sample is
// stamped with; an empty RENDER pipeline is enough for a pass to advance it.
class CameraZoomPolicyTest : public testing::Test {
  protected:
    CameraZoomPolicyTest() {
        m_camera = IREntity::createEntity(C_Camera{}, C_ZoomLevel{1.0f}, C_CameraZoomFrameState{});
        IREntity::setName(m_camera, "camera");
        IRSystem::registerPipeline(IRTime::Events::RENDER, {});
    }

    // One RENDER pass with no stage in it: the frame boundary alone.
    void beginRenderFrame() {
        IRSystem::executePipeline(IRTime::Events::RENDER);
    }

    vec2 &zoom() {
        return IREntity::getComponent<C_ZoomLevel>(m_camera).zoom_;
    }

    C_CameraZoomFrameState &frameState() {
        return IREntity::getComponent<C_CameraZoomFrameState>(m_camera);
    }

    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    IREntity::EntityId m_camera = IREntity::kNullEntity;
};

// --- what a zoom write stores ------------------------------------------------

TEST(CameraZoomRequest, SnappedPolicyRoundsToAPowerOfTwo) {
    EXPECT_FLOAT_EQ(IRPrefab::Camera::resolveZoomRequest(2.5f, false), 2.0f);
    EXPECT_FLOAT_EQ(IRPrefab::Camera::resolveZoomRequest(3.0f, false), 4.0f);
    EXPECT_FLOAT_EQ(IRPrefab::Camera::resolveZoomRequest(4.0f, false), 4.0f);
}

TEST(CameraZoomRequest, ContinuousPolicyStoresTheRequestExactly) {
    for (const float requested : {1.0f, 1.37f, 2.5f, 3.3f, 4.0f, 17.25f, 64.0f}) {
        EXPECT_EQ(IRPrefab::Camera::resolveZoomRequest(requested, true), requested);
    }
}

TEST(CameraZoomRequest, BothPoliciesClampToTheEngineRange) {
    const float zoomMin = IRConstants::kTrixelCanvasZoomMin.x;
    const float zoomMax = IRConstants::kTrixelCanvasZoomMax.x;
    for (const bool continuous : {false, true}) {
        EXPECT_FLOAT_EQ(IRPrefab::Camera::resolveZoomRequest(0.2f, continuous), zoomMin);
        EXPECT_FLOAT_EQ(IRPrefab::Camera::resolveZoomRequest(1000.0f, continuous), zoomMax);
    }
}

// --- raster density ----------------------------------------------------------

// A request of 2.5 stores 2 under the snapped policy and 2.5 under the
// continuous one; the density each renders at follows from the stored value.
TEST(CameraZoomDensity, FullModeRoundsUpOnlyUnderTheContinuousPolicy) {
    const vec2 snapped(IRPrefab::Camera::resolveZoomRequest(2.5f, false));
    const vec2 continuous(IRPrefab::Camera::resolveZoomRequest(2.5f, true));
    EXPECT_EQ(
        IRRender::voxelRenderEffectiveSubdivisions(
            SubdivisionMode::FULL,
            1,
            snapped,
            ZoomDensityRounding::NEAREST
        ),
        2
    );
    EXPECT_EQ(
        IRRender::voxelRenderEffectiveSubdivisions(
            SubdivisionMode::FULL,
            1,
            continuous,
            ZoomDensityRounding::UP
        ),
        3
    );
}

// The two rules on the same zoom: the rounding is the policy's, not the
// value's. NEAREST is also what every explicit (secondary viewport) zoom takes.
TEST(CameraZoomDensity, RoundingRulesDifferOnTheSameZoom) {
    const vec2 zoom(2.3f);
    EXPECT_EQ(
        IRRender::voxelRenderEffectiveSubdivisions(
            SubdivisionMode::FULL,
            1,
            zoom,
            ZoomDensityRounding::NEAREST
        ),
        2
    );
    EXPECT_EQ(
        IRRender::voxelRenderEffectiveSubdivisions(
            SubdivisionMode::FULL,
            1,
            zoom,
            ZoomDensityRounding::UP
        ),
        3
    );
    EXPECT_EQ(
        IRRender::voxelRenderEffectiveSubdivisions(
            SubdivisionMode::FULL,
            2,
            zoom,
            ZoomDensityRounding::UP
        ),
        6
    );
}

TEST(CameraZoomDensity, RoundingRulesAgreeAtAPowerOfTwo) {
    for (const float zoom : {1.0f, 2.0f, 4.0f, 8.0f}) {
        EXPECT_EQ(
            IRRender::voxelRenderEffectiveSubdivisions(
                SubdivisionMode::FULL,
                1,
                vec2(zoom),
                ZoomDensityRounding::UP
            ),
            IRRender::voxelRenderEffectiveSubdivisions(
                SubdivisionMode::FULL,
                1,
                vec2(zoom),
                ZoomDensityRounding::NEAREST
            )
        );
    }
}

TEST(CameraZoomDensity, NoneAndPositionOnlyIgnoreTheZoomAndTheRounding) {
    for (const ZoomDensityRounding rounding :
         {ZoomDensityRounding::NEAREST, ZoomDensityRounding::UP}) {
        EXPECT_EQ(
            IRRender::voxelRenderEffectiveSubdivisions(
                SubdivisionMode::NONE,
                4,
                vec2(2.5f),
                rounding
            ),
            1
        );
        EXPECT_EQ(
            IRRender::voxelRenderEffectiveSubdivisions(
                SubdivisionMode::POSITION_ONLY,
                4,
                vec2(2.5f),
                rounding
            ),
            4
        );
    }
}

TEST(CameraZoomDensity, FullModeClampsAtSixteen) {
    EXPECT_EQ(
        IRRender::voxelRenderEffectiveSubdivisions(
            SubdivisionMode::FULL,
            4,
            vec2(7.5f),
            ZoomDensityRounding::UP
        ),
        16
    );
}

// --- policy transitions ------------------------------------------------------

TEST_F(CameraZoomPolicyTest, DefaultsToTheSnappedPolicy) {
    EXPECT_FALSE(IRPrefab::Camera::isZoomContinuous());
    EXPECT_FALSE(C_Camera{}.continuousZoom_);
}

TEST_F(CameraZoomPolicyTest, EnablingKeepsTheStoredZoom) {
    zoom() = vec2(4.0f);
    IRPrefab::Camera::setZoomContinuous(true);
    EXPECT_TRUE(IRPrefab::Camera::isZoomContinuous());
    EXPECT_EQ(zoom(), vec2(4.0f));
}

TEST_F(CameraZoomPolicyTest, DisablingSnapsEachAxisOnItsOwn) {
    IRPrefab::Camera::setZoomContinuous(true);
    zoom() = vec2(2.5f, 6.0f);
    IRPrefab::Camera::setZoomContinuous(false);
    EXPECT_FALSE(IRPrefab::Camera::isZoomContinuous());
    EXPECT_EQ(zoom(), vec2(2.0f, 8.0f));
}

TEST_F(CameraZoomPolicyTest, ARedundantSetLeavesTheZoomAndThePhaseAlone) {
    zoom() = vec2(3.0f, 3.0f);
    IRPrefab::Camera::setZoomContinuous(false);
    EXPECT_EQ(zoom(), vec2(3.0f, 3.0f));

    IRPrefab::Camera::setZoomContinuous(true);
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.5f));
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.7f));
    const dvec2 carried = frameState().sample_.phase_;
    ASSERT_NE(carried, dvec2(0.0));
    IRPrefab::Camera::setZoomContinuous(true);
    EXPECT_EQ(frameState().sample_.phase_, carried);
}

// A stage ahead of the publishing system reads the sample it is about to
// publish, without publishing it.
TEST_F(CameraZoomPolicyTest, TheUpcomingSampleIsTheOneThePrepareThenPublishes) {
    EXPECT_FALSE(IRPrefab::Camera::upcomingZoomFrame(vec2(17.3f), vec2(2.5f)).has_value());

    IRPrefab::Camera::setZoomContinuous(true);
    // No history yet: the first sample starts with a zero phase.
    const auto first = IRPrefab::Camera::upcomingZoomFrame(vec2(17.3f), vec2(2.5f));
    ASSERT_TRUE(first.has_value());
    EXPECT_FALSE(frameState().published_);
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.5f));
    EXPECT_EQ(first->cameraIso_, frameState().sample_.cameraIso_);
    EXPECT_EQ(first->pitch_, frameState().sample_.pitch_);
    EXPECT_EQ(first->phase_, frameState().sample_.phase_);

    // A zoom change carries a phase; the peek leaves the published one alone.
    const dvec2 publishedPhase = frameState().sample_.phase_;
    const auto next = IRPrefab::Camera::upcomingZoomFrame(vec2(17.3f), vec2(2.7f));
    ASSERT_TRUE(next.has_value());
    EXPECT_EQ(frameState().sample_.phase_, publishedPhase);
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.7f));
    EXPECT_NE(frameState().sample_.phase_, dvec2(0.0));
    EXPECT_EQ(next->phase_, frameState().sample_.phase_);
    EXPECT_EQ(next->pitch_, frameState().sample_.pitch_);

    // After the publish, the same pose reads back the published sample.
    const auto same = IRPrefab::Camera::upcomingZoomFrame(vec2(17.3f), vec2(2.7f));
    ASSERT_TRUE(same.has_value());
    EXPECT_EQ(same->phase_, frameState().sample_.phase_);
}

TEST_F(CameraZoomPolicyTest, APolicyChangeDropsTheCarriedPhase) {
    IRPrefab::Camera::setZoomContinuous(true);
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.5f));
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.7f));
    ASSERT_TRUE(frameState().published_);

    IRPrefab::Camera::setZoomContinuous(false);
    EXPECT_FALSE(frameState().published_);
    EXPECT_EQ(frameState().sample_.phase_, dvec2(0.0));

    // Re-enabling starts a fresh history: the first prepared frame has no
    // prior sample to advance from.
    IRPrefab::Camera::setZoomContinuous(true);
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.7f));
    EXPECT_TRUE(frameState().published_);
    EXPECT_EQ(frameState().sample_.phase_, dvec2(0.0));
}

// --- zoom steps --------------------------------------------------------------

TEST_F(CameraZoomPolicyTest, SnappedStepsAreTheComponentMethods) {
    // A directly written anisotropic, non-power-of-two zoom is part of the
    // snapped policy's contract: the step doubles and rounds each axis and
    // never collapses them to one uniform snapped value.
    zoom() = vec2(3.0f, 5.0f);
    IRPrefab::Camera::zoomIn();
    EXPECT_EQ(zoom(), vec2(6.0f, 10.0f));
    IRPrefab::Camera::zoomOut();
    EXPECT_EQ(zoom(), vec2(3.0f, 5.0f));

    C_ZoomLevel reference{vec2(3.0f, 5.0f)};
    reference.zoomOut();
    IRPrefab::Camera::zoomOut();
    EXPECT_EQ(zoom(), reference.zoom_);
}

TEST_F(CameraZoomPolicyTest, ContinuousStepsDoubleAndHalveWithoutRounding) {
    IRPrefab::Camera::setZoomContinuous(true);
    zoom() = vec2(2.5f);
    IRPrefab::Camera::zoomIn();
    EXPECT_EQ(zoom(), vec2(5.0f));
    IRPrefab::Camera::zoomOut();
    IRPrefab::Camera::zoomOut();
    EXPECT_EQ(zoom(), vec2(1.25f));
    IRPrefab::Camera::zoomOut();
    EXPECT_EQ(zoom(), IRConstants::kTrixelCanvasZoomMin);

    zoom() = vec2(40.0f);
    IRPrefab::Camera::zoomIn();
    EXPECT_EQ(zoom(), IRConstants::kTrixelCanvasZoomMax);
}

// --- the published frame -----------------------------------------------------

TEST_F(CameraZoomPolicyTest, SnappedPolicyPublishesNothing) {
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(4.0f));
    EXPECT_FALSE(frameState().published_);
    EXPECT_EQ(IRPrefab::Camera::zoomFrame(vec2(17.3f), vec2(4.0f)), nullptr);
}

TEST_F(CameraZoomPolicyTest, AConsumerGetsNoFrameUntilOneIsPrepared) {
    IRPrefab::Camera::setZoomContinuous(true);
    EXPECT_EQ(IRPrefab::Camera::zoomFrame(vec2(17.3f), vec2(2.5f)), nullptr);

    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.5f));
    const IRMath::CameraRasterPhase *frame = IRPrefab::Camera::zoomFrame(vec2(17.3f), vec2(2.5f));
    ASSERT_NE(frame, nullptr);
    EXPECT_EQ(frame->cameraIso_, dvec2(vec2(17.3f)));
    EXPECT_EQ(frame->pitch_, dvec2(5.0, 2.5));
    EXPECT_EQ(frame->phase_, dvec2(0.0));
}

// A camera write between the prepare and a consumer leaves the sample
// describing a pose the consumer is not placing with; it must fall back to the
// snapped placement.
TEST_F(CameraZoomPolicyTest, AFrameForAnotherPoseIsNotHandedOut) {
    IRPrefab::Camera::setZoomContinuous(true);
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.5f));
    EXPECT_EQ(IRPrefab::Camera::zoomFrame(vec2(17.4f), vec2(2.5f)), nullptr);
    EXPECT_EQ(IRPrefab::Camera::zoomFrame(vec2(17.3f), vec2(2.6f)), nullptr);
    EXPECT_NE(IRPrefab::Camera::zoomFrame(vec2(17.3f), vec2(2.5f)), nullptr);
}

// A frame that runs no prepare must not place from the previous frame's
// sample, even when the camera and the zoom have not moved since.
TEST_F(CameraZoomPolicyTest, AFrameFromAnEarlierRenderTickIsNotHandedOut) {
    const vec2 camera(17.3f);
    const vec2 zoomValue(2.5f);
    IRPrefab::Camera::setZoomContinuous(true);

    beginRenderFrame();
    IRPrefab::Camera::prepareZoomFrame(camera, zoomValue);
    ASSERT_NE(IRPrefab::Camera::zoomFrame(camera, zoomValue), nullptr);

    beginRenderFrame();
    EXPECT_EQ(IRPrefab::Camera::zoomFrame(camera, zoomValue), nullptr);
    EXPECT_TRUE(frameState().published_);

    IRPrefab::Camera::prepareZoomFrame(camera, zoomValue);
    EXPECT_NE(IRPrefab::Camera::zoomFrame(camera, zoomValue), nullptr);
}

// The same boundary through real pipeline stages: a RENDER pipeline replaced
// by one with a consumer and no publisher, then restored.
TEST_F(CameraZoomPolicyTest, APipelineWithoutThePublisherGetsNoFrame) {
    const vec2 camera(17.3f);
    const vec2 zoomValue(2.5f);
    IRPrefab::Camera::setZoomContinuous(true);

    int consumerRuns = 0;
    bool consumerGotFrame = false;
    const IRSystem::SystemId publisher = IRSystem::createSystem<C_Camera>(
        "TestZoomFramePublisher",
        [](C_Camera &) {},
        [camera, zoomValue]() { IRPrefab::Camera::prepareZoomFrame(camera, zoomValue); }
    );
    const IRSystem::SystemId consumer = IRSystem::createSystem<C_Camera>(
        "TestZoomFrameConsumer",
        [](C_Camera &) {},
        [camera, zoomValue, &consumerRuns, &consumerGotFrame]() {
            ++consumerRuns;
            consumerGotFrame = IRPrefab::Camera::zoomFrame(camera, zoomValue) != nullptr;
        }
    );

    IRSystem::registerPipeline(IRTime::Events::RENDER, {publisher, consumer});
    IRSystem::executePipeline(IRTime::Events::RENDER);
    ASSERT_EQ(consumerRuns, 1);
    EXPECT_TRUE(consumerGotFrame);

    IRSystem::registerPipeline(IRTime::Events::RENDER, {consumer});
    IRSystem::executePipeline(IRTime::Events::RENDER);
    ASSERT_EQ(consumerRuns, 2);
    EXPECT_FALSE(consumerGotFrame);

    IRSystem::registerPipeline(IRTime::Events::RENDER, {publisher, consumer});
    IRSystem::executePipeline(IRTime::Events::RENDER);
    ASSERT_EQ(consumerRuns, 3);
    EXPECT_TRUE(consumerGotFrame);
}

// A reader outside the RENDER pipeline runs between two passes and sees the
// sample of the frame on screen.
TEST_F(CameraZoomPolicyTest, AFrameStaysReadableUntilTheNextRenderTick) {
    const vec2 camera(17.3f);
    const vec2 zoomValue(2.5f);
    IRPrefab::Camera::setZoomContinuous(true);
    IRSystem::registerPipeline(IRTime::Events::INPUT, {});

    beginRenderFrame();
    IRPrefab::Camera::prepareZoomFrame(camera, zoomValue);
    IRSystem::executePipeline(IRTime::Events::INPUT);
    EXPECT_NE(IRPrefab::Camera::zoomFrame(camera, zoomValue), nullptr);
}

// The stamp gates readers only. A frame with no prepare leaves the carried
// phase where it was, and the next prepare advances from the last frame that
// had one.
TEST_F(CameraZoomPolicyTest, ASkippedFrameKeepsTheCarriedPhase) {
    const vec2 camera(17.3f);
    IRPrefab::Camera::setZoomContinuous(true);

    beginRenderFrame();
    IRPrefab::Camera::prepareZoomFrame(camera, vec2(2.5f));
    const IRMath::CameraRasterPhase before = frameState().sample_;

    beginRenderFrame();
    beginRenderFrame();
    IRPrefab::Camera::prepareZoomFrame(camera, vec2(2.7f));
    const IRMath::CameraRasterPhase expected =
        IRMath::advanceCameraRasterPhase(before, camera, vec2(2.7f));
    ASSERT_NE(expected.phase_, dvec2(0.0));
    EXPECT_EQ(frameState().sample_.phase_, expected.phase_);
    EXPECT_NE(IRPrefab::Camera::zoomFrame(camera, vec2(2.7f)), nullptr);
}

TEST_F(CameraZoomPolicyTest, ASecondPrepareInOneFrameRepublishesTheSameSample) {
    IRPrefab::Camera::setZoomContinuous(true);
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.5f));
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.7f));
    const IRMath::CameraRasterPhase first = frameState().sample_;
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.7f));
    EXPECT_EQ(frameState().sample_.phase_, first.phase_);
    EXPECT_EQ(frameState().sample_.cameraIso_, first.cameraIso_);
    EXPECT_EQ(frameState().sample_.pitch_, first.pitch_);
}

TEST_F(CameraZoomPolicyTest, APanKeepsThePhaseAndAZoomCarriesIt) {
    IRPrefab::Camera::setZoomContinuous(true);
    IRPrefab::Camera::prepareZoomFrame(vec2(17.3f), vec2(2.5f));
    IRPrefab::Camera::prepareZoomFrame(vec2(18.9f), vec2(2.5f));
    EXPECT_EQ(frameState().sample_.phase_, dvec2(0.0));

    // The update moves the phase by `previous camera * pitch delta`, which
    // leaves `camera * pitch - phase` where it was up to a whole pixel.
    const dvec2 offsetBefore =
        frameState().sample_.cameraIso_ * frameState().sample_.pitch_ - frameState().sample_.phase_;
    IRPrefab::Camera::prepareZoomFrame(vec2(18.9f), vec2(2.7f));
    const dvec2 offsetAfter =
        frameState().sample_.cameraIso_ * frameState().sample_.pitch_ - frameState().sample_.phase_;
    EXPECT_NE(frameState().sample_.phase_, dvec2(0.0));
    for (int axis = 0; axis < 2; ++axis) {
        const double moved = offsetAfter[axis] - offsetBefore[axis];
        EXPECT_NEAR(moved, std::round(moved), 1e-9) << "axis=" << axis;
    }
}

TEST_F(CameraZoomPolicyTest, ScreenResidualFollowsThePublishedFrame) {
    const vec2 camera(17.3f, -4.7f);
    const vec2 zoomValue(2.5f);
    const ivec2 scale(3, 3);
    EXPECT_EQ(
        IRPrefab::Camera::screenResidual(camera, zoomValue, scale),
        IRMath::cameraSubPixelOffsets(camera, zoomValue, scale).screenPxResidual_
    );

    IRPrefab::Camera::setZoomContinuous(true);
    IRPrefab::Camera::prepareZoomFrame(camera, vec2(2.3f));
    IRPrefab::Camera::prepareZoomFrame(camera, zoomValue);
    const IRMath::CameraRasterPhase *frame = IRPrefab::Camera::zoomFrame(camera, zoomValue);
    ASSERT_NE(frame, nullptr);
    const ivec2 published = IRMath::cameraRasterScreenResidual(*frame, scale);
    const ivec2 snapped = IRMath::cameraSubPixelOffsets(camera, zoomValue, scale).screenPxResidual_;
    ASSERT_NE(published, snapped);
    EXPECT_EQ(IRPrefab::Camera::screenResidual(camera, zoomValue, scale), published);

    // A frame with no prepare: the upscale has no sample to read and takes
    // the snapped decomposition, as it does with the policy off.
    beginRenderFrame();
    EXPECT_EQ(IRPrefab::Camera::screenResidual(camera, zoomValue, scale), snapped);
}

TEST(CameraRasterCorrection, SnappedPlacementMatchesTheDisplayedRaster) {
    const vec2 camera(17.25f, -4.75f);
    const vec2 zoomValue(2.5f);
    const ivec2 outputScale(4, 4);

    // The correction is in top-down pixels, so it is the same on every backend.
    const vec2 correction =
        IRMath::cameraRasterCorrectionFramebufferPx(camera, zoomValue, outputScale, nullptr);
    EXPECT_NEAR(correction.x, 0.0f, 1e-6f);
    EXPECT_NEAR(correction.y, -0.5f, 1e-6f);

    const vec2 pitch(IRMath::cameraZoomPitch(zoomValue));
    const vec2 displayed = camera * pitch + correction / vec2(outputScale);
    EXPECT_NEAR(displayed.x, 86.25f, 1e-6f);
    EXPECT_NEAR(displayed.y, -11.875f - 0.5f / 4.0f, 1e-6f);
}

TEST(CameraRasterCorrection, PublishedPhaseMatchesTheDisplayedRaster) {
    const vec2 camera(17.25f, -4.75f);
    const vec2 zoomValue(2.5f);
    const ivec2 outputScale(4, 4);
    const IRMath::CameraRasterPhase frame{
        dvec2(camera),
        IRMath::cameraZoomPitch(zoomValue),
        dvec2(0.125, 0.375),
    };

    const vec2 correction =
        IRMath::cameraRasterCorrectionFramebufferPx(camera, zoomValue, outputScale, &frame);
    EXPECT_NEAR(correction.x, -0.5f, 1e-6f);
    EXPECT_NEAR(correction.y, 0.0f, 1e-6f);

    const vec2 pitch(frame.pitch_);
    const vec2 displayed = camera * pitch + correction / vec2(outputScale);
    EXPECT_NEAR(displayed.x, 86.125f, 1e-6f);
    EXPECT_NEAR(displayed.y, -11.875f, 1e-6f);
}

// --- which canvases the camera places ----------------------------------------

using TrixelToFramebuffer = IRSystem::System<IRSystem::TRIXEL_TO_FRAMEBUFFER>;

C_TrixelCanvasRenderBehavior canvasBehavior(bool useCameraPosition, bool useCameraZoom) {
    C_TrixelCanvasRenderBehavior behavior{};
    behavior.useCameraPositionIso_ = useCameraPosition;
    behavior.useCameraZoom_ = useCameraZoom;
    behavior.parityOffsetIsoX_ = 0.0f;
    behavior.parityOffsetIsoY_ = 0.0f;
    return behavior;
}

IRMath::CameraRasterPhase carriedFrame() {
    const IRMath::CameraRasterPhase first{
        dvec2(vec2(17.3f)),
        IRMath::cameraZoomPitch(vec2(2.3f)),
        dvec2(0.0)
    };
    return IRMath::advanceCameraRasterPhase(first, vec2(17.3f), vec2(2.5f));
}

// The GUI canvas and any fixed overlay ignore the camera. Handed the frame's
// sample they must place exactly as they do with none, or they would shift by
// the carried phase every time the zoom moved.
TEST(CameraZoomCanvasPlacement, ACameraIndependentCanvasIgnoresTheFrame) {
    const IRMath::CameraRasterPhase frame = carriedFrame();
    ASSERT_NE(frame.phase_, dvec2(0.0));
    const vec2 canvasZoom(1.0f);
    for (const auto &[usePosition, useZoom] : {
             std::pair{false, false},
             std::pair{true, false},
             std::pair{false, true},
         }) {
        const C_TrixelCanvasRenderBehavior behavior = canvasBehavior(usePosition, useZoom);
        const vec2 canvasCamera = usePosition ? vec2(17.3f) : vec2(0.0f);
        EXPECT_EQ(
            TrixelToFramebuffer::canvasGatherTranslation(
                &frame,
                behavior,
                canvasCamera,
                canvasZoom,
                1
            ),
            TrixelToFramebuffer::canvasGatherTranslation(
                nullptr,
                behavior,
                canvasCamera,
                canvasZoom,
                1
            )
        ) << "usePosition="
          << usePosition << " useZoom=" << useZoom;
    }
}

TEST(CameraZoomCanvasPlacement, ACameraFollowingCanvasPlacesFromTheFrame) {
    const IRMath::CameraRasterPhase frame = carriedFrame();
    const C_TrixelCanvasRenderBehavior behavior = canvasBehavior(true, true);
    const vec2 canvasCamera(17.3f);
    const int density = 3;
    const vec2 placed = TrixelToFramebuffer::canvasGatherTranslation(
        &frame,
        behavior,
        canvasCamera,
        vec2(2.5f / density),
        density
    );
    // Undo the gather's fragment-pixel map: one canvas texel in +Y lies
    // above its quad centre. Add the offset consumed by the integer raster.
    const dvec2 rasterPixels = dvec2(IRMath::floor(canvasCamera * static_cast<float>(density))) *
                               frame.pitch_ / static_cast<double>(density);
    const dvec2 recoveredPlacement = rasterPixels + dvec2(placed.x, -placed.y);
    const dvec2 expectedPlacement =
        IRMath::floor(frame.cameraIso_ * frame.pitch_ - frame.phase_) + frame.phase_;
    EXPECT_NEAR(recoveredPlacement.x, expectedPlacement.x, 1e-6);
    EXPECT_NEAR(recoveredPlacement.y, expectedPlacement.y, 1e-6);
    EXPECT_NE(
        placed,
        TrixelToFramebuffer::canvasGatherTranslation(
            nullptr,
            behavior,
            canvasCamera,
            vec2(2.5f / density),
            density
        )
    );
}

// A canvas texel wider than one framebuffer pixel leaves the gather quad a
// whole-pixel share of a fractional pan. Both policies place that share the
// same way wherever the pan lands on whole framebuffer pixels: right for +x,
// and down for +y, which is negative in the quad's Y-up framebuffer.
TEST(CameraZoomCanvasPlacement, SnappedPlacementMatchesTheUncarriedFrame) {
    const C_TrixelCanvasRenderBehavior behavior = canvasBehavior(true, true);
    int movedOnBothAxes = 0;
    for (const float zoom : {2.0f, 4.0f, 8.0f}) {
        for (int density = 1; density < static_cast<int>(zoom); density *= 2) {
            const vec2 canvasZoom(zoom / static_cast<float>(density));
            const int pixelsPerIsoRow = static_cast<int>(zoom);
            for (const float cell : {0.0f, 17.0f, -5.0f}) {
                for (int pixel = 0; pixel < pixelsPerIsoRow; ++pixel) {
                    const vec2 camera(cell + static_cast<float>(pixel) / zoom);
                    const IRMath::CameraRasterPhase frame{
                        dvec2(camera),
                        IRMath::cameraZoomPitch(vec2(zoom)),
                        dvec2(0.0)
                    };
                    const vec2 snapped = TrixelToFramebuffer::canvasGatherTranslation(
                        nullptr,
                        behavior,
                        camera,
                        canvasZoom,
                        density
                    );
                    SCOPED_TRACE(
                        testing::Message()
                        << "zoom=" << zoom << " density=" << density << " camera=" << camera.x
                    );
                    EXPECT_EQ(
                        snapped,
                        TrixelToFramebuffer::canvasGatherTranslation(
                            &frame,
                            behavior,
                            camera,
                            canvasZoom,
                            density
                        )
                    );
                    const int texelRows = pixelsPerIsoRow / density;
                    EXPECT_EQ(snapped, vec2(2.0f, -1.0f) * static_cast<float>(pixel % texelRows));
                    EXPECT_EQ(
                        snapped,
                        TrixelToFramebuffer::snappedGatherTranslation(
                            camera * static_cast<float>(density),
                            canvasZoom
                        )
                    );
                    movedOnBothAxes += snapped.x != 0.0f && snapped.y != 0.0f ? 1 : 0;
                }
            }
        }
    }
    EXPECT_GT(movedOnBothAxes, 0);
}

// A parity offset moves that one canvas's content by a fixed number of iso
// units and nothing else: the shared whole offset stays the camera's.
TEST(CameraZoomCanvasPlacement, AParityOffsetShiftsOnlyItsOwnCanvas) {
    const IRMath::CameraRasterPhase frame = carriedFrame();
    const vec2 rasterCamera = vec2(17.3f) * 3.0f;
    const dvec2 plain = IRMath::cameraRasterGatherTranslation(frame, rasterCamera, vec2(0.0f), 3);
    const dvec2 shifted =
        IRMath::cameraRasterGatherTranslation(frame, rasterCamera, vec2(0.5f, 1.0f), 3);
    const dvec2 expected = dvec2(0.5, 1.0) * frame.pitch_ * dvec2(IRPlatform::kIsoToScreenSign);
    EXPECT_NEAR(shifted.x - plain.x, expected.x, 1e-9);
    EXPECT_NEAR(shifted.y - plain.y, expected.y, 1e-9);
}

// The rotated-view scatter adds the camera's sub-cell offset on top of whole
// anchor cells. Under the snapped policy that offset is its whole framebuffer
// pixels; under the continuous one it is the frame's whole-pixel offset plus
// carried phase. Either way the upscale residual is the remainder of the same
// quantity.
TEST(CameraZoomCanvasPlacement, RotatedScatterSharesTheFrameOffset) {
    const vec2 camera(17.3f, 4.6f);
    const vec2 pxPerCell(5.0f, 2.5f);
    // fract = (0.3, 0.6) at 5 x 2.5 px per cell -> (1.5, 1.5) -> floor, Y-up.
    EXPECT_EQ(
        TrixelToFramebuffer::perAxisScatterCameraOffset(nullptr, camera, pxPerCell),
        vec2(1.0f, -1.0f)
    );
    EXPECT_EQ(
        TrixelToFramebuffer::perAxisScatterCameraOffset(nullptr, camera, pxPerCell),
        IRMath::cameraSnappedDetachedOffset(camera, pxPerCell)
    );

    const IRMath::CameraRasterPhase frame = IRMath::advanceCameraRasterPhase(
        IRMath::CameraRasterPhase{dvec2(camera), IRMath::cameraZoomPitch(vec2(2.3f)), dvec2(0.0)},
        camera,
        vec2(2.5f)
    );
    const vec2 placed = TrixelToFramebuffer::perAxisScatterCameraOffset(&frame, camera, pxPerCell);
    EXPECT_EQ(placed, vec2(IRMath::cameraRasterDetachedOffset(frame)));

    // Anchor cells plus this offset, plus the residual's source fraction, is
    // the raw camera offset: nothing counted twice, nothing dropped.
    const dvec2 offset = dvec2(placed.x, -placed.y);
    const dvec2 whole = IRMath::floor(frame.cameraIso_) * frame.pitch_ + offset;
    const dvec2 raw = frame.cameraIso_ * frame.pitch_;
    for (int axis = 0; axis < 2; ++axis) {
        EXPECT_LE(whole[axis], raw[axis] + 1e-4);
        EXPECT_GT(whole[axis], raw[axis] - 1.0 - 1e-4);
        const double wholePixels = whole[axis] - frame.phase_[axis];
        EXPECT_NEAR(wholePixels, std::round(wholePixels), 1e-4);
    }
}

// A sample whose edge sits this close to a framebuffer pixel centre is a
// raster tie: the last bit of the arithmetic picks its pixel, so it says
// nothing about direction.
constexpr double kRasterTieBand = 1e-9;

struct ScatterPanResult {
    long long maxBackwardPx_ = 0;
    long long firedSamples_ = 0;
};

// Largest backward step, in screen pixels, of any rotated-view edge across a
// three-cell pan under the snapped policy at @p zoom. @p scatterOffset is the
// scatter's camera offset for one frame.
//
// Rotated faces land between cells, so the tracked edges are world-fixed and
// off the cell lattice (sevenths of a cell), all ahead of the view centre. An
// edge at framebuffer position `u` is drawn at pixel `round(u)` and then at
// screen pixel `round(u) * scale + residual`. The scatter offset is Y-up and
// the residual carries the iso-to-screen sign, so each is un-signed with its
// own convention before the two are added along the pan direction.
template <typename OffsetFn>
ScatterPanResult sweepSnappedScatterPan(float zoom, int axis, int scale, OffsetFn &&scatterOffset) {
    constexpr int kSteps = 6000;
    constexpr int kEdgesPerCell = 7;
    constexpr int kFirstEdge = 2;
    constexpr int kLastEdge = 6 * kEdgesPerCell;
    const vec2 pxPerCell = vec2(IRMath::cameraZoomPitch(vec2(zoom)));
    const double scatterSign = axis == 0 ? 1.0 : -1.0;
    const long long residualSign = static_cast<long long>(IRPlatform::kIsoToScreenSign[axis]);

    ScatterPanResult result;
    for (int edge = kFirstEdge; edge <= kLastEdge; ++edge) {
        const double edgeIso = static_cast<double>(edge) / kEdgesPerCell;
        bool hasPrevious = false;
        long long previousScreenPx = 0;
        for (int step = 0; step <= kSteps; ++step) {
            const vec2 camera(16.0f + 3.0f * static_cast<float>(step) / kSteps);
            const vec2 offset = scatterOffset(camera, pxPerCell);
            const double framebufferPx = (edgeIso + static_cast<double>(std::floor(camera[axis]))) *
                                             static_cast<double>(pxPerCell[axis]) +
                                         static_cast<double>(offset[axis]) * scatterSign;
            const double pixelPhase = framebufferPx - std::floor(framebufferPx);
            if (std::abs(pixelPhase - 0.5) < kRasterTieBand) {
                continue;
            }
            const ivec2 residual =
                IRMath::cameraSubPixelOffsets(camera, vec2(zoom), ivec2(scale)).screenPxResidual_;
            const long long screenPx =
                static_cast<long long>(std::floor(framebufferPx + 0.5)) * scale +
                residualSign * residual[axis];
            ++result.firedSamples_;
            if (hasPrevious) {
                result.maxBackwardPx_ =
                    std::max(result.maxBackwardPx_, previousScreenPx - screenPx);
            }
            previousScreenPx = screenPx;
            hasPrevious = true;
        }
    }
    return result;
}

// Runs the pan sweep at every snapped zoom, on both axes, at output scales 2
// and 3, and hands each result to @p check.
template <typename OffsetFn, typename CheckFn>
void forEachSnappedScatterPan(OffsetFn &&scatterOffset, CheckFn &&check) {
    for (const float zoom : {1.0f, 2.0f, 4.0f, 8.0f}) {
        for (int axis = 0; axis < 2; ++axis) {
            for (const int scale : {2, 3}) {
                SCOPED_TRACE(
                    testing::Message() << "zoom=" << zoom << " axis=" << axis << " scale=" << scale
                );
                check(sweepSnappedScatterPan(zoom, axis, scale, scatterOffset));
            }
        }
    }
}

// A rotated-view pan under the snapped policy never steps an edge backward:
// the scatter places on whole framebuffer pixels and the upscale residual is
// what that floor left over.
TEST(CameraZoomCanvasPlacement, SnappedRotatedPanNeverStepsAnEdgeBackward) {
    forEachSnappedScatterPan(
        [](const vec2 &camera, const vec2 &pxPerCell) {
            return TrixelToFramebuffer::perAxisScatterCameraOffset(nullptr, camera, pxPerCell);
        },
        [](const ScatterPanResult &result) {
            EXPECT_EQ(result.maxBackwardPx_, 0);
            EXPECT_GT(result.firedSamples_, 1000);
        }
    );
}

// Negative control for the snapped rotated pan: an unrounded scatter offset
// under the same residual counts the sub-pixel fraction twice, once rounded
// per edge inside the framebuffer and once as the residual, and the two round
// at different camera positions. A sweep that reads zero here could not have
// seen the defect the whole-pixel offset removes.
TEST(CameraZoomCanvasPlacement, UnroundedRotatedOffsetStepsBackwardDuringAPan) {
    forEachSnappedScatterPan(
        [](const vec2 &camera, const vec2 &pxPerCell) {
            return IRMath::fract(camera) * pxPerCell * vec2(1.0f, -1.0f);
        },
        [](const ScatterPanResult &result) {
            EXPECT_GT(result.maxBackwardPx_, 0);
            EXPECT_GT(result.firedSamples_, 1000);
        }
    );
}

// --- sprites -----------------------------------------------------------------

using SpritesToScreen = IRSystem::System<IRSystem::SPRITE_TO_SCREEN>;

// A sprite's anchor rides the world at the exact step, fraction included, and
// its quad never sees the zoom: the step is the anchor helper's only zoom
// input, and the size is not one of its inputs at all.
TEST(CameraZoomSpriteAnchor, AnchorFollowsTheFractionalStep) {
    const vec2 viewport(1280.0f, 720.0f);
    const vec2 camera(17.3f, -4.7f);
    const ivec2 scale(2, 2);
    const vec2 step = IRMath::calcTriangleStepSizeScreen(vec2(2.5f), scale);
    ASSERT_EQ(step, vec2(10.0f, 5.0f));

    const IRMath::vec3 world(3.0f, -2.0f, 1.0f);
    const vec2 anchor = SpritesToScreen::screenAnchor(world, viewport, camera, step);
    // One iso unit along each iso axis: world +y is iso (+1, -1), world +z is
    // iso (0, +2).
    const vec2 anchorPlusY =
        SpritesToScreen::screenAnchor(world + IRMath::vec3(0, 1, 0), viewport, camera, step);
    const vec2 anchorPlusZ =
        SpritesToScreen::screenAnchor(world + IRMath::vec3(0, 0, 1), viewport, camera, step);
    const float signY = IRPlatform::kGfx.screenYDirection_;
    EXPECT_NEAR(anchorPlusY.x - anchor.x, -step.x, 1e-3f);
    EXPECT_NEAR(anchorPlusY.y - anchor.y, -step.y * signY, 1e-3f);
    EXPECT_NEAR(anchorPlusZ.x - anchor.x, 0.0f, 1e-3f);
    EXPECT_NEAR(anchorPlusZ.y - anchor.y, 2.0f * step.y * signY, 1e-3f);
}

TEST(CameraZoomSpriteAnchor, GridSnapStaysWithinOneFramebufferPixel) {
    const vec2 viewport(1280.0f, 720.0f);
    const ivec2 scale(2, 2);
    const vec2 zoomValue(2.5f);
    const vec2 step = IRMath::calcTriangleStepSizeScreen(zoomValue, scale);
    const IRMath::vec3 world(3.0f, -2.0f, 1.0f);
    for (const vec2 camera : {vec2(17.3f, -4.7f), vec2(18.05f, -3.21f)}) {
        const IRMath::CameraRasterPhase frame = IRMath::advanceCameraRasterPhase(
            IRMath::CameraRasterPhase{
                dvec2(camera),
                IRMath::cameraZoomPitch(vec2(2.3f)),
                dvec2(0.0)
            },
            camera,
            zoomValue
        );
        const vec2 gridOrigin =
            viewport * 0.5f + vec2(IRMath::cameraRasterScreenResidual(frame, scale));
        const vec2 anchor = SpritesToScreen::screenAnchor(world, viewport, camera, step);
        const vec2 snapped = SpritesToScreen::snapToGameGrid(anchor, gridOrigin, vec2(scale));
        EXPECT_LE(IRMath::abs(snapped.x - anchor.x), static_cast<float>(scale.x));
        EXPECT_LE(IRMath::abs(snapped.y - anchor.y), static_cast<float>(scale.y));
    }
}

} // namespace

namespace {
TEST_F(CameraZoomPolicyTest, SpatialViewIsOptInAndRetainsLegacyYawProjection) {
    using namespace IRPrefab::Camera;
    EXPECT_FALSE(IRPrefab::Camera::isSpatialViewEnabled());
    setYawPitch(0.5235988f, 0.4f);
    const auto original = getRotationQuat();
    const auto expected = IRMath::quatAxisAngle(IRMath::vec3(0, 0, 1), getYaw());
    EXPECT_EQ(IRPrefab::Camera::getViewRotation(), expected);
    setSpatialViewEnabled(true);
    EXPECT_EQ(IRPrefab::Camera::getViewRotation(), original);
    setSpatialViewEnabled(false);
    EXPECT_EQ(getRotationQuat(), original);
    EXPECT_EQ(IRPrefab::Camera::getViewRotation(), expected);
}

TEST_F(CameraZoomPolicyTest, OrbitAnglesClampPolesAndKeepSeparateRoll) {
    IRPrefab::Camera::setOrbitAngles(1.1693706f, -IRMath::kHalfPi, 0.37f);
    const auto angles = IRPrefab::Camera::getOrbitAngles();
    // Azimuth and roll become ill-conditioned together near a pole: a float
    // basis error is amplified by 1/cos(elevation). Verify the reconstructed
    // orientation as well, rather than requiring arbitrary Euler precision.
    const float poleTolerance = 2.0f * std::numeric_limits<float>::epsilon() /
                                IRMath::cos(IRPrefab::Camera::detail::kPitchLimit);
    EXPECT_NEAR(angles.azimuth_, 1.1693706f, poleTolerance);
    EXPECT_NEAR(angles.elevation_, -IRPrefab::Camera::detail::kPitchLimit, 1e-5f);
    EXPECT_NEAR(angles.roll_, 0.37f, poleTolerance);
    const auto restored =
        IRMath::uprightOrbitRotation(angles.azimuth_, angles.elevation_, angles.roll_);
    EXPECT_NEAR(IRMath::length(restored - IRPrefab::Camera::getRotationQuat()), 0.0f, 1e-5f);
}

TEST_F(CameraZoomPolicyTest, SpatialRenderMappingsUseTheSameCameraQuaternion) {
    IRPrefab::Camera::setOrbitAngles(1.1693706f, -0.4f, 0.37f);
    IRPrefab::Camera::setSpatialViewEnabled(true);
    const IRMath::vec3 point(2.25f, -1.75f, 4.125f);
    const auto iso = IRRender::projectWorldToView(point);
    const auto restored = IRRender::unprojectView(iso, IRRender::viewDepth(point));
    EXPECT_TRUE(IRRender::isSpatialViewEnabled());
    EXPECT_EQ(IRRender::getViewRotation(), IRPrefab::Camera::getRotationQuat());
    EXPECT_NEAR(IRMath::length(restored - point), 0.0f, 1e-5f);
}

TEST(SpatialPivotState, SettingFocusCanPreserveTheDisplayedView) {
    const IRMath::vec2 effectiveCameraIso(14.0f, -9.0f);
    const IRMath::vec3 focusWorld(3.0f, -5.0f, 7.0f);
    const IRMath::vec4 rotation = IRMath::uprightOrbitRotation(0.7f, -0.35f, 0.2f);
    const IRMath::vec2 rawCameraIso = IRRender::detail::SpatialPivotState::cameraIsoPreservingView(
        effectiveCameraIso,
        focusWorld,
        rotation
    );

    const IRMath::vec2 restored = IRMath::orthographicPivotOffset(
        rawCameraIso,
        focusWorld,
        IRMath::orthographicViewBasis(rotation)
    );
    EXPECT_NEAR(IRMath::length(restored - effectiveCameraIso), 0.0f, 1e-5f);
}

TEST(SpatialPivotState, AbsoluteFocusedShotDoesNotInheritThePreviousFocus) {
    using IRRender::detail::SpatialPivotState;
    const IRMath::vec2 cameraIso(21.0f, -13.0f);
    const IRMath::vec4 rotation = IRMath::uprightOrbitRotation(0.9f, -0.4f, 0.15f);
    const IRMath::vec3 firstFocus(-8.0f, 2.0f, 4.0f);
    const IRMath::vec3 secondFocus(5.0f, -6.0f, 11.0f);
    const auto effective = [&](const SpatialPivotState &state) {
        return state.effectiveCameraIso(cameraIso, IRMath::vec3(0.0f), rotation);
    };

    SpatialPivotState sequential;
    sequential.setFocus(firstFocus);
    sequential.setFocus(secondFocus);

    SpatialPivotState isolated;
    isolated.setFocus(secondFocus);

    EXPECT_EQ(effective(sequential), effective(isolated));
}

TEST(SpatialPivotState, AbsoluteDefaultShotReseedsAfterAnExplicitFocus) {
    using IRRender::detail::SpatialPivotState;
    const IRMath::vec2 cameraIso(21.0f, -13.0f);
    const IRMath::vec4 rotation = IRMath::uprightOrbitRotation(0.9f, -0.4f, 0.15f);
    const IRMath::vec3 firstFocus(-8.0f, 2.0f, 4.0f);
    const IRMath::vec3 shotDefault(5.0f, -6.0f, 11.0f);
    const auto effective = [&](const SpatialPivotState &state) {
        return state.effectiveCameraIso(cameraIso, IRMath::vec3(0.0f), rotation);
    };

    SpatialPivotState sequential;
    sequential.setFocus(firstFocus);
    sequential.clearFocus(true);
    sequential.reseedDefault(shotDefault);

    SpatialPivotState isolated;
    isolated.reseedDefault(shotDefault);

    EXPECT_EQ(effective(sequential), effective(isolated));
}
} // namespace
