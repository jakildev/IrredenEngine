#include <gtest/gtest.h>

#include <irreden/ir_math.hpp>
#include <irreden/render/default_pivot_latch.hpp>
#include <irreden/render/ir_render_types.hpp>

// ---------------------------------------------------------------------------
// The CAMERA_CENTER pan invariant.
//
// Interactive panning transports the focus in the current view plane.
// A raw camera write at fixed un-yawed depth has a different derivative.
// ---------------------------------------------------------------------------

namespace {

using IRMath::vec2;
using IRMath::vec3;

constexpr float kTolerance = 1e-4f;

// An arbitrary non-trivial canvas center; the invariant must not depend on it.
constexpr vec2 kCanvasCenterIso = vec2(311.0f, -47.0f);

// The default-pivot focus expression, mirroring
// `DefaultPivotLatch::focus`: the point under the viewport center, less the
// latched view offset, at the latched iso depth — the POINT derived from the
// live camera.
vec3 liveFocus(const vec2 cameraIso, const float isoDepth, const vec2 viewOffsetIso = vec2(0.0f)) {
    return IRMath::isoPixelToPos3D(kCanvasCenterIso - cameraIso - viewOffsetIso, isoDepth);
}

// `IRRender::getEffectiveCameraIso`'s CAMERA_CENTER branch: the camera carries
// the latched view offset.
vec2 effectiveCameraIso(
    const vec2 cameraIso,
    const vec3 focusWorld,
    const float visualYaw,
    const vec2 viewOffsetIso = vec2(0.0f)
) {
    return IRMath::cameraYawPivotOffset(cameraIso + viewOffsetIso, focusWorld, visualYaw);
}

// On-screen shift of a fixed world point when the camera iso moves by `delta`:
// content sits at `pos3DtoPos2DIsoYawed(W, yaw) + effCam`, and the first term
// does not depend on the camera, so the shift IS the change in effCam.
vec2 screenShiftUnderLiveFocus(
    const vec2 cameraIso,
    const vec2 delta,
    const float isoDepth,
    const float visualYaw,
    const vec2 viewOffsetIso = vec2(0.0f)
) {
    const vec2 moved = cameraIso + delta;
    return effectiveCameraIso(
               moved,
               liveFocus(moved, isoDepth, viewOffsetIso),
               visualYaw,
               viewOffsetIso
           ) -
           effectiveCameraIso(
               cameraIso,
               liveFocus(cameraIso, isoDepth, viewOffsetIso),
               visualYaw,
               viewOffsetIso
           );
}

// The same shift when the focus is a world point that does not follow the
// camera: an explicit `setRotationPivotFocus`.
vec2 screenShiftUnderFixedFocus(
    const vec2 cameraIso,
    const vec2 delta,
    const vec3 focusWorld,
    const float visualYaw,
    const vec2 viewOffsetIso = vec2(0.0f)
) {
    return effectiveCameraIso(cameraIso + delta, focusWorld, visualYaw, viewOffsetIso) -
           effectiveCameraIso(cameraIso, focusWorld, visualYaw, viewOffsetIso);
}

TEST(CameraPanPivot, ViewPlanePanIsBoundedAndScreenAlignedThroughBoth120DegreeCrossings) {
    IRRender::DefaultPivotLatch latch;
    vec2 camera(64.0f, -12.0f);
    const auto effective = [&](float yaw) {
        return effectiveCameraIso(
            camera,
            latch.focus(kCanvasCenterIso - camera),
            yaw,
            latch.viewOffsetIso()
        );
    };
    latch.observeFrame(0.4f, true);
    latch.stampSourceFrame({0.4f, 0.4f, camera, effective(0.4f), kCanvasCenterIso, 2}, true);
    ASSERT_TRUE(latch.observeFrame(0.5f, true));
    latch.acquire(13.0f);
    const vec2 offset = latch.viewOffsetIso();
    ASSERT_GT(IRMath::length(offset), 0.0f);

    for (float sign : {-1.0f, 1.0f}) {
        for (float step : {-0.01f, -0.00001f, 0.0f, 0.00001f, 0.01f}) {
            const float yaw = sign * IRMath::kTwoPi / 3.0f + step;
            SCOPED_TRACE(yaw);
            for (vec2 drag : {vec2(50, 40), vec2(-50, 0), vec2(0, -40)}) {
                const auto start = camera;
                const auto before = effective(yaw);
                const auto focus = latch.focus(kCanvasCenterIso - camera);
                latch.pan(camera, drag, yaw);
                const vec2 shift = effective(yaw) - before;
                EXPECT_NEAR(shift.x, drag.x, 0.0002f);
                EXPECT_NEAR(shift.y, drag.y, 0.0002f);
                EXPECT_LE(IRMath::length(camera - start), 2.0f * IRMath::length(drag));
                EXPECT_LE(
                    IRMath::length(latch.focus(kCanvasCenterIso - camera) - focus),
                    IRMath::length(drag)
                );
                EXPECT_EQ(latch.viewOffsetIso(), offset);
            }
        }
    }
}

TEST(CameraPanPivot, IdentityPanPreservesDepthAndUsesTheExactDelta) {
    IRRender::DefaultPivotLatch latch;
    vec2 camera(4.0f, -7.0f);
    latch.pan(camera, {2.5f, -0.75f}, 0.0f);
    EXPECT_EQ(camera, vec2(6.5f, -7.75f));
    EXPECT_EQ(latch.isoDepth(), 0.0f);
}

// The fixed-depth inverse only exists away from ±2π/3.
const float kYaws[] = {
    0.0f,
    IRMath::kQuarterPi,
    IRMath::kHalfPi,
    IRMath::kPi,
    -IRMath::kQuarterPi,
    -IRMath::kHalfPi,
    // A yaw that is neither a cardinal nor a quadrant bisector, so the 2x2
    // solve is exercised away from its symmetric cases.
    -IRMath::kPi / 3.0f,
};

// Latched depths: the background/legacy 0, a positive surface depth, and a
// fractional negative one (a raised surface, and not on the integer lattice).
const float kIsoDepths[] = {0.0f, 5.0f, -3.25f};

// ---------------------------------------------------------------------------
// The mechanism: the focus's iso projection is depth-independent.
// ---------------------------------------------------------------------------

TEST(CameraPanPivot, FocusProjectionIsDepthIndependent) {
    const vec2 cameraIso = vec2(-18.5f, 7.25f);
    for (const float isoDepth : kIsoDepths) {
        const vec2 projected = IRMath::pos3DtoPos2DIso(liveFocus(cameraIso, isoDepth));
        // A world point W lands at screen center when P(W) + cameraIso ==
        // canvasCenterIso, so this is what makes any latched depth admissible.
        EXPECT_NEAR(projected.x, (kCanvasCenterIso - cameraIso).x, kTolerance)
            << "isoDepth=" << isoDepth;
        EXPECT_NEAR(projected.y, (kCanvasCenterIso - cameraIso).y, kTolerance)
            << "isoDepth=" << isoDepth;
    }
}

// ---------------------------------------------------------------------------
// Fixed-depth math for callers that only have a raw camera position.
// ---------------------------------------------------------------------------

TEST(CameraPanPivot, FixedDepthInverseShiftsContentAwayFromSingularYaws) {
    const vec2 cameraIso = vec2(64.0f, -12.0f);
    const vec2 isoDeltas[] = {vec2(10.0f, 0.0f), vec2(0.0f, 10.0f), vec2(-7.5f, 3.25f)};

    for (const float visualYaw : kYaws) {
        for (const float isoDepth : kIsoDepths) {
            for (const vec2 isoDelta : isoDeltas) {
                const vec2 delta = IRMath::cameraMoveRelativeToYaw(isoDelta, visualYaw);
                const vec2 shift = screenShiftUnderLiveFocus(cameraIso, delta, isoDepth, visualYaw);
                EXPECT_NEAR(shift.x, isoDelta.x, kTolerance)
                    << "yaw=" << visualYaw << " isoDepth=" << isoDepth << " isoDelta=("
                    << isoDelta.x << "," << isoDelta.y << ")";
                EXPECT_NEAR(shift.y, isoDelta.y, kTolerance)
                    << "yaw=" << visualYaw << " isoDepth=" << isoDepth << " isoDelta=("
                    << isoDelta.x << "," << isoDelta.y << ")";
            }
        }
    }
}

TEST(CameraPanPivot, PanIdentityHoldsWithANonZeroViewOffset) {
    // A rotation gesture that acquires at non-zero yaw leaves a view offset
    // behind. The offset is a constant added to both the camera and the focus
    // expression, so the derivative the pan helper inverts is unchanged.
    const vec2 cameraIso = vec2(64.0f, -12.0f);
    const vec2 viewOffsetIso = vec2(-6.341f, 11.5f);
    const vec2 isoDelta = vec2(-7.5f, 3.25f);
    for (const float visualYaw : kYaws) {
        for (const float isoDepth : kIsoDepths) {
            const vec2 delta = IRMath::cameraMoveRelativeToYaw(isoDelta, visualYaw);
            const vec2 shift =
                screenShiftUnderLiveFocus(cameraIso, delta, isoDepth, visualYaw, viewOffsetIso);
            EXPECT_NEAR(shift.x, isoDelta.x, kTolerance)
                << "yaw=" << visualYaw << " isoDepth=" << isoDepth;
            EXPECT_NEAR(shift.y, isoDelta.y, kTolerance)
                << "yaw=" << visualYaw << " isoDepth=" << isoDepth;
        }
    }
}

TEST(CameraPanPivot, PanIdentityIsIndependentOfTheStartingCameraPosition) {
    const vec2 isoDelta = vec2(10.0f, 0.0f);
    const vec2 starts[] = {vec2(0.0f), vec2(64.0f, -12.0f), vec2(-1024.5f, 903.75f)};

    for (const vec2 cameraIso : starts) {
        const vec2 delta = IRMath::cameraMoveRelativeToYaw(isoDelta, IRMath::kHalfPi);
        const vec2 shift = screenShiftUnderLiveFocus(cameraIso, delta, 5.0f, IRMath::kHalfPi);
        EXPECT_NEAR(shift.x, isoDelta.x, kTolerance) << "cameraIso.x=" << cameraIso.x;
        EXPECT_NEAR(shift.y, isoDelta.y, kTolerance) << "cameraIso.x=" << cameraIso.x;
    }
}

// ---------------------------------------------------------------------------
// Negative control — the regression this guards against.
//
// A test that only asserts the live-focus identity would still pass if the
// focus were frozen and the helper silently changed to match. Pinning the
// broken behavior's numbers documents WHICH transform is being relied on: with
// the focus latched as a world point, `d effCam / d cameraIso` is the identity,
// so the pre-compensation passes through undivided.
// ---------------------------------------------------------------------------

TEST(CameraPanPivot, WorldPointLatchBreaksThePanIdentity) {
    const vec2 cameraIso = vec2(64.0f, -12.0f);
    const vec2 isoDelta = vec2(10.0f, 0.0f);
    const float visualYaw = IRMath::kHalfPi;
    const float isoDepth = 5.0f;

    const vec2 delta = IRMath::cameraMoveRelativeToYaw(isoDelta, visualYaw);
    // The focus is derived once and then HELD while the camera moves — the
    // world-point latch.
    const vec3 frozenFocus = liveFocus(cameraIso, isoDepth);
    const vec2 shift = effectiveCameraIso(cameraIso + delta, frozenFocus, visualYaw) -
                       effectiveCameraIso(cameraIso, frozenFocus, visualYaw);

    // At yaw pi/2 the helper's solution for a (10, 0) drag is (20, 30); with a
    // frozen focus that reaches the screen unchanged, i.e. content travels
    // ~3.2x the drag at ~56 degrees off the drag axis, then pops back by the
    // difference the moment the focus re-derives.
    EXPECT_NEAR(shift.x, delta.x, kTolerance);
    EXPECT_NEAR(shift.y, delta.y, kTolerance);
    EXPECT_NEAR(shift.x, 20.0f, kTolerance);
    EXPECT_NEAR(shift.y, 30.0f, kTolerance);
    EXPECT_GT(IRMath::length(shift - isoDelta), 1.0f);
}

// ---------------------------------------------------------------------------
// Only the default pivot transports the anchor with the camera.
// ---------------------------------------------------------------------------

TEST(CameraPanPivot, PanYawFollowsThePivot) {
    using IRRender::RotationPivotMode;
    const float visualYaw = 1.25f;
    EXPECT_EQ(
        IRRender::cameraPanYawForPivot(RotationPivotMode::CAMERA_CENTER, false, visualYaw),
        visualYaw
    );
    EXPECT_EQ(
        IRRender::cameraPanYawForPivot(RotationPivotMode::CAMERA_CENTER, true, visualYaw),
        0.0f
    );
    EXPECT_EQ(IRRender::cameraPanYawForPivot(RotationPivotMode::ORIGIN, false, visualYaw), 0.0f);
    EXPECT_EQ(IRRender::cameraPanYawForPivot(RotationPivotMode::ORIGIN, true, visualYaw), 0.0f);
}

TEST(CameraPanPivot, ExplicitFocusPanShiftsContentByTheDragAtEveryYaw) {
    const vec2 cameraIso = vec2(64.0f, -12.0f);
    const vec3 explicitFocus = vec3(8.0f, -8.0f, 10.0f);
    const vec2 viewOffsetIso = vec2(-6.341f, 11.5f);
    const vec2 isoDeltas[] = {vec2(10.0f, 0.0f), vec2(0.0f, 10.0f), vec2(-7.5f, 3.25f)};

    for (const float visualYaw : kYaws) {
        const float panYaw = IRRender::cameraPanYawForPivot(
            IRRender::RotationPivotMode::CAMERA_CENTER,
            true,
            visualYaw
        );
        for (const vec2 isoDelta : isoDeltas) {
            IRRender::DefaultPivotLatch latch;
            vec2 moved = cameraIso;
            latch.pan(moved, isoDelta, panYaw);
            const vec2 shift = screenShiftUnderFixedFocus(
                cameraIso,
                moved - cameraIso,
                explicitFocus,
                visualYaw,
                viewOffsetIso
            );
            EXPECT_NEAR(shift.x, isoDelta.x, kTolerance) << "yaw=" << visualYaw;
            EXPECT_NEAR(shift.y, isoDelta.y, kTolerance) << "yaw=" << visualYaw;
        }
    }
}

// ---------------------------------------------------------------------------
// Cardinal fast path: at yaw 0 the effective camera is the raw camera iso plus
// the view offset at every latched depth, so with no offset a depth-aware pivot
// cannot perturb the byte-identical un-yawed path.
// ---------------------------------------------------------------------------

TEST(CameraPanPivot, YawZeroReturnsRawCameraIsoAtEveryLatchedDepth) {
    const vec2 cameraIso = vec2(64.0f, -12.0f);
    for (const float isoDepth : kIsoDepths) {
        const vec2 effCam = effectiveCameraIso(cameraIso, liveFocus(cameraIso, isoDepth), 0.0f);
        EXPECT_NEAR(effCam.x, cameraIso.x, kTolerance) << "isoDepth=" << isoDepth;
        EXPECT_NEAR(effCam.y, cameraIso.y, kTolerance) << "isoDepth=" << isoDepth;
    }
}

TEST(CameraPanPivot, YawZeroAddsExactlyTheViewOffsetAtEveryLatchedDepth) {
    const vec2 cameraIso = vec2(64.0f, -12.0f);
    const vec2 viewOffsetIso = vec2(3.75f, -9.5f);
    for (const float isoDepth : kIsoDepths) {
        const vec2 effCam = effectiveCameraIso(
            cameraIso,
            liveFocus(cameraIso, isoDepth, viewOffsetIso),
            0.0f,
            viewOffsetIso
        );
        EXPECT_NEAR(effCam.x, cameraIso.x + viewOffsetIso.x, kTolerance) << "isoDepth=" << isoDepth;
        EXPECT_NEAR(effCam.y, cameraIso.y + viewOffsetIso.y, kTolerance) << "isoDepth=" << isoDepth;
    }
}

} // namespace
