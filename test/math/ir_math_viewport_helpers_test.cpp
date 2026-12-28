#include <gtest/gtest.h>
#include <irreden/ir_math.hpp>

namespace {

TEST(ScreenProjection, MatchesIsoDeltaOffAxis) {
    const IRMath::vec3 world(-4, 1, 2);
    const IRMath::vec2 step(8, 4);
    EXPECT_EQ(
        IRMath::pos3DtoPos2DScreen(world, step),
        IRMath::isoDeltaToScreenDelta(IRMath::pos3DtoPos2DIso(world), step)
    );
}

constexpr float kTolerance = 1e-5f;

// ---------------------------------------------------------------------------
// visibleIsoViewport
// Returns the iso-space rectangle that maps to the visible framebuffer area.
//
// viewCenter = -canvasOriginOffset - floor(cameraIso) + canvasSize / 2
// halfExtent = canvasSize / (zoom * 2)
// result = { viewCenter - halfExtent - margin,
//            viewCenter + halfExtent + margin }
// ---------------------------------------------------------------------------

TEST(VisibleIsoViewportTest, ZeroCameraZeroOffsetZoomOne) {
    // No camera movement, no offset, zoom=1 → full canvas is visible.
    // viewCenter = (0,0) - (0,0) + (50,100) = (50,100)
    // halfExtent = (50,100)
    // min=(0,0), max=(100,200)
    auto b = IRMath::visibleIsoViewport(
        IRMath::vec2(0.0f, 0.0f),
        IRMath::ivec2(0, 0),
        IRMath::ivec2(100, 200)
    );
    EXPECT_NEAR(b.min_.x, 0.0f, kTolerance);
    EXPECT_NEAR(b.min_.y, 0.0f, kTolerance);
    EXPECT_NEAR(b.max_.x, 100.0f, kTolerance);
    EXPECT_NEAR(b.max_.y, 200.0f, kTolerance);
}

TEST(VisibleIsoViewportTest, CameraShiftMovesBoundsOppositely) {
    // Camera shifted by (10,20) → viewCenter shrinks by (10,20).
    // viewCenter = (0,0) - (10,20) + (50,100) = (40,80)
    // halfExtent = (50,100)
    // min=(-10,-20), max=(90,180)
    auto b = IRMath::visibleIsoViewport(
        IRMath::vec2(10.0f, 20.0f),
        IRMath::ivec2(0, 0),
        IRMath::ivec2(100, 200)
    );
    EXPECT_NEAR(b.min_.x, -10.0f, kTolerance);
    EXPECT_NEAR(b.min_.y, -20.0f, kTolerance);
    EXPECT_NEAR(b.max_.x, 90.0f, kTolerance);
    EXPECT_NEAR(b.max_.y, 180.0f, kTolerance);
}

TEST(VisibleIsoViewportTest, ZoomTwoHalvesHalfExtent) {
    // zoom=2 → only the center quarter of the canvas is on screen.
    // viewCenter = (50,100) (same, zero camera/offset)
    // halfExtent = (100,200) / (2*2) = (25,50)
    // min=(25,50), max=(75,150)
    auto b = IRMath::visibleIsoViewport(
        IRMath::vec2(0.0f),
        IRMath::ivec2(0, 0),
        IRMath::ivec2(100, 200),
        IRMath::vec2(2.0f)
    );
    EXPECT_NEAR(b.min_.x, 25.0f, kTolerance);
    EXPECT_NEAR(b.min_.y, 50.0f, kTolerance);
    EXPECT_NEAR(b.max_.x, 75.0f, kTolerance);
    EXPECT_NEAR(b.max_.y, 150.0f, kTolerance);
}

TEST(VisibleIsoViewportTest, MarginExpandsBounds) {
    // margin=5 widens both sides by 5.
    // Base: min=(0,0), max=(100,200) → with margin: min=(-5,-5), max=(105,205)
    auto b = IRMath::visibleIsoViewport(
        IRMath::vec2(0.0f),
        IRMath::ivec2(0, 0),
        IRMath::ivec2(100, 200),
        IRMath::vec2(1.0f),
        5
    );
    EXPECT_NEAR(b.min_.x, -5.0f, kTolerance);
    EXPECT_NEAR(b.min_.y, -5.0f, kTolerance);
    EXPECT_NEAR(b.max_.x, 105.0f, kTolerance);
    EXPECT_NEAR(b.max_.y, 205.0f, kTolerance);
}

TEST(VisibleIsoViewportTest, CanvasOriginOffsetShiftsBounds) {
    // canvasOriginOffset shifts viewCenter negatively.
    // viewCenter = -(50,100) - (0,0) + (50,100) = (0,0)
    // halfExtent = (50,100)
    // min=(-50,-100), max=(50,100)
    auto b = IRMath::visibleIsoViewport(
        IRMath::vec2(0.0f),
        IRMath::ivec2(50, 100),
        IRMath::ivec2(100, 200)
    );
    EXPECT_NEAR(b.min_.x, -50.0f, kTolerance);
    EXPECT_NEAR(b.min_.y, -100.0f, kTolerance);
    EXPECT_NEAR(b.max_.x, 50.0f, kTolerance);
    EXPECT_NEAR(b.max_.y, 100.0f, kTolerance);
}

// ---------------------------------------------------------------------------
// shapeIsoHalfExtent
// Conservative iso-space half-extent for a rectangular-prism voxel shape.
//
// halfSize = voxelSize * 0.5
// extentN = ceil(halfSize.N) + 1
// return vec2(extentX + extentY, extentX + extentY + 2 * extentZ)
// ---------------------------------------------------------------------------

TEST(ShapeIsoHalfExtentTest, UnitVoxel) {
    // halfSize = (0.5, 0.5, 0.5)
    // each extentN = ceil(0.5) + 1 = 2
    // result = (2+2, 2+2+2*2) = (4, 8)
    auto r = IRMath::shapeIsoHalfExtent(IRMath::vec3(1.0f, 1.0f, 1.0f));
    EXPECT_NEAR(r.x, 4.0f, kTolerance);
    EXPECT_NEAR(r.y, 8.0f, kTolerance);
}

TEST(ShapeIsoHalfExtentTest, EvenVoxel) {
    // halfSize = (1, 1, 1) — each extentN = ceil(1) + 1 = 2
    // Same as unit voxel: (4, 8)
    auto r = IRMath::shapeIsoHalfExtent(IRMath::vec3(2.0f, 2.0f, 2.0f));
    EXPECT_NEAR(r.x, 4.0f, kTolerance);
    EXPECT_NEAR(r.y, 8.0f, kTolerance);
}

TEST(ShapeIsoHalfExtentTest, RectangularPrism) {
    // voxelSize = (3, 5, 2)
    // halfSize = (1.5, 2.5, 1.0)
    // extentX = ceil(1.5) + 1 = 3
    // extentY = ceil(2.5) + 1 = 4
    // extentZ = ceil(1.0) + 1 = 2
    // result = (3+4, 3+4+2*2) = (7, 11)
    auto r = IRMath::shapeIsoHalfExtent(IRMath::vec3(3.0f, 5.0f, 2.0f));
    EXPECT_NEAR(r.x, 7.0f, kTolerance);
    EXPECT_NEAR(r.y, 11.0f, kTolerance);
}

TEST(ShapeIsoHalfExtentTest, IsoWidthIsSymmetric) {
    // Swapping X and Y voxel dims should give the same iso width (extentX+extentY
    // is commutative) but changes the height.
    auto a = IRMath::shapeIsoHalfExtent(IRMath::vec3(3.0f, 5.0f, 2.0f));
    auto b = IRMath::shapeIsoHalfExtent(IRMath::vec3(5.0f, 3.0f, 2.0f));
    EXPECT_NEAR(a.x, b.x, kTolerance);
}

// ---------------------------------------------------------------------------
// isEntityOnScreen
// Converts world AABB to iso canvas coords and tests overlap with canvas.
// canvasMin = isoBounds.min + canvasOffsetZ1 + floor(cameraIso)
// canvasMax = isoBounds.max + canvasOffsetZ1 + floor(cameraIso)
// on screen iff canvasMax.x>=0 && canvasMin.x<canvasSize.x
//            && canvasMax.y>=0 && canvasMin.y<canvasSize.y
// ---------------------------------------------------------------------------

TEST(IsEntityOnScreenTest, EntityAtOriginIsOnScreen) {
    // 1x1x1 voxel at origin, offset (50,100), canvas (100,200), camera (0,0).
    // isoBounds of unit voxel at origin: min=(-1,-2), max=(1,2)
    // canvasMin=(49,98), canvasMax=(51,102) — fully inside canvas.
    EXPECT_TRUE(
        IRMath::isEntityOnScreen(
            IRMath::vec3(0.0f),
            IRMath::ivec3(1, 1, 1),
            IRMath::vec2(0.0f),
            IRMath::ivec2(50, 100),
            IRMath::ivec2(100, 200)
        )
    );
}

TEST(IsEntityOnScreenTest, EntityFarRightIsOffScreen) {
    // Entity far in the +X direction: iso.x = -x + y goes very negative,
    // pushing canvasMax.x below 0.
    // worldPos=(500,0,0) → iso bounds center ≈ (-500,-500)
    // canvasMax.x = -499 + 50 + 0 = -449 < 0 → off screen.
    EXPECT_FALSE(
        IRMath::isEntityOnScreen(
            IRMath::vec3(500.0f, 0.0f, 0.0f),
            IRMath::ivec3(1, 1, 1),
            IRMath::vec2(0.0f),
            IRMath::ivec2(50, 100),
            IRMath::ivec2(100, 200)
        )
    );
}

TEST(IsEntityOnScreenTest, EntityFarBelowIsOffScreen) {
    // Entity with very negative iso.y — far below canvas.
    // worldPos=(0,200,0): iso.y = -0 - 200 + 0 = -200
    // canvasMax.y ≈ -200 + 100 = -100 < 0 → off screen.
    EXPECT_FALSE(
        IRMath::isEntityOnScreen(
            IRMath::vec3(0.0f, 200.0f, 0.0f),
            IRMath::ivec3(1, 1, 1),
            IRMath::vec2(0.0f),
            IRMath::ivec2(50, 100),
            IRMath::ivec2(100, 200)
        )
    );
}

TEST(IsEntityOnScreenTest, CameraOffsetBringsEntityOnScreen) {
    // Entity at (0,200,0): iso bounds x∈[199,201], y∈[-202,-198].
    // camera=(-150,100) adds floor(-150)=-150 to canvas x, floor(100)=100 to canvas y:
    //   canvasMin.x = 199+50-150 = 99 < 100 ✓
    //   canvasMax.x = 201+50-150 = 101 >= 0  ✓
    //   canvasMin.y = -202+100+100 = -2 < 200 ✓
    //   canvasMax.y = -198+100+100 =  2 >= 0  ✓  → on screen
    EXPECT_TRUE(
        IRMath::isEntityOnScreen(
            IRMath::vec3(0.0f, 200.0f, 0.0f),
            IRMath::ivec3(1, 1, 1),
            IRMath::vec2(-150.0f, 100.0f),
            IRMath::ivec2(50, 100),
            IRMath::ivec2(100, 200)
        )
    );
}

// ---------------------------------------------------------------------------
// calcResolutionWidthFromHeightAndAspectRatio /
// calcResolutionHeightFromWidthAndAspectRatio
//
// Convention: aspectRatio = ivec2(height_component, width_component)
// width  = height * aspectRatio.y / aspectRatio.x
// height = width  * aspectRatio.x / aspectRatio.y
// ---------------------------------------------------------------------------

TEST(AspectRatioTest, SixteenByNineWidthFrom1080p) {
    // 16:9 → pass ivec2(9, 16); 1080 * 16 / 9 = 1920
    EXPECT_EQ(
        IRMath::calcResolutionWidthFromHeightAndAspectRatio(1080, IRMath::ivec2(9, 16)),
        1920
    );
}

TEST(AspectRatioTest, SixteenByNineHeightFrom1920p) {
    // 1920 * 9 / 16 = 1080
    EXPECT_EQ(
        IRMath::calcResolutionHeightFromWidthAndAspectRatio(1920, IRMath::ivec2(9, 16)),
        1080
    );
}

TEST(AspectRatioTest, FourByThreeWidthFrom480p) {
    // 4:3 → ivec2(3, 4); 480 * 4 / 3 = 640
    EXPECT_EQ(IRMath::calcResolutionWidthFromHeightAndAspectRatio(480, IRMath::ivec2(3, 4)), 640);
}

TEST(AspectRatioTest, SquareAspectRatioPreservesSize) {
    // 1:1 → width == height
    int w = IRMath::calcResolutionWidthFromHeightAndAspectRatio(200, IRMath::ivec2(1, 1));
    int h = IRMath::calcResolutionHeightFromWidthAndAspectRatio(200, IRMath::ivec2(1, 1));
    EXPECT_EQ(w, 200);
    EXPECT_EQ(h, 200);
}

// ---------------------------------------------------------------------------
// secondsToFrames<FPS>
// Returns ceil(seconds * FPS).
// ---------------------------------------------------------------------------

TEST(SecondsToFramesTest, OneSecondAt60Fps) {
    EXPECT_EQ(IRMath::secondsToFrames<60>(1.0f), 60);
}

TEST(SecondsToFramesTest, HalfSecondAt60Fps) {
    EXPECT_EQ(IRMath::secondsToFrames<60>(0.5f), 30);
}

TEST(SecondsToFramesTest, ZeroSecondsIsZeroFrames) {
    EXPECT_EQ(IRMath::secondsToFrames<60>(0.0f), 0);
}

TEST(SecondsToFramesTest, PartialFrameRoundsUp) {
    // 0.016 * 60 = 0.96 → ceil = 1
    EXPECT_EQ(IRMath::secondsToFrames<60>(0.016f), 1);
}

TEST(SecondsToFramesTest, DifferentFpsTemplate) {
    // 1.0 * 30 = 30
    EXPECT_EQ(IRMath::secondsToFrames<30>(1.0f), 30);
}

// ---------------------------------------------------------------------------
// pos2DScreenToPos2DIso / offsetScreenToIsoTriangles
// Both divide a 2D vector by triangleStepSizeScreen (same formula).
// ---------------------------------------------------------------------------

TEST(ScreenToIsoTest, IdentityStepSize) {
    auto r = IRMath::pos2DScreenToPos2DIso(IRMath::vec2(20.0f, 30.0f), IRMath::vec2(1.0f, 1.0f));
    EXPECT_NEAR(r.x, 20.0f, kTolerance);
    EXPECT_NEAR(r.y, 30.0f, kTolerance);
}

TEST(ScreenToIsoTest, StepSizeDivides) {
    // pos / (2, 1) → x halved, y unchanged
    auto r = IRMath::pos2DScreenToPos2DIso(IRMath::vec2(20.0f, 30.0f), IRMath::vec2(2.0f, 1.0f));
    EXPECT_NEAR(r.x, 10.0f, kTolerance);
    EXPECT_NEAR(r.y, 30.0f, kTolerance);
}

TEST(ScreenToIsoTest, OffsetFunctionSameFormula) {
    IRMath::vec2 offset(40.0f, 60.0f);
    IRMath::vec2 step(4.0f, 2.0f);
    auto a = IRMath::pos2DScreenToPos2DIso(offset, step);
    auto b = IRMath::offsetScreenToIsoTriangles(offset, step);
    EXPECT_NEAR(a.x, b.x, kTolerance);
    EXPECT_NEAR(a.y, b.y, kTolerance);
}

TEST(ScreenToIsoTest, ZeroInputIsZero) {
    auto r = IRMath::pos2DScreenToPos2DIso(IRMath::vec2(0.0f), IRMath::vec2(2.0f, 1.0f));
    EXPECT_NEAR(r.x, 0.0f, kTolerance);
    EXPECT_NEAR(r.y, 0.0f, kTolerance);
}

// ---------------------------------------------------------------------------
// pos2DIsoToPos3DAtZLevelNew / pos2DIsoToPos3DAtZLevelAlt
//
// New: adjusts position by (0, zLevel*2) first, then:
//   x = ceil(-(px+py) / 2.0)
//   y = (px - py) / 2          (integer division)
//   z = zLevel
//
// Alt: same formula with no adjustment (caller provides pre-adjusted pos).
//
// Valid positions (round-trip) have iso.x and iso.y of the same parity.
// ---------------------------------------------------------------------------

TEST(InverseIsoProjectionTest, OriginAtZeroLevel) {
    // posFromOrigin=(0,0), zLevel=0 → (0, 0, 0)
    auto r = IRMath::pos2DIsoToPos3DAtZLevelNew(IRMath::ivec2(0, 0), 0);
    EXPECT_EQ(r.x, 0);
    EXPECT_EQ(r.y, 0);
    EXPECT_EQ(r.z, 0);
}

TEST(InverseIsoProjectionTest, EvenIsoPositionRoundTrips) {
    // iso (2,0) at z=0 → 3D (-1, 1, 0)
    // Verify: pos3DtoPos2DIso(-1,1,0) = ivec2(-(-1)+1, -(-1)-1+0) = (2,0) ✓
    auto r = IRMath::pos2DIsoToPos3DAtZLevelNew(IRMath::ivec2(2, 0), 0);
    EXPECT_EQ(r.x, -1);
    EXPECT_EQ(r.y, 1);
    EXPECT_EQ(r.z, 0);
    auto iso = IRMath::pos3DtoPos2DIso(r);
    EXPECT_EQ(iso.x, 2);
    EXPECT_EQ(iso.y, 0);
}

TEST(InverseIsoProjectionTest, NonZeroZLevelAdjustsOrigin) {
    // posFromOrigin=(0,0), zLevel=2:
    // adjusted = (0,0) - (0,4) = (0,-4)
    // x = ceil(-(0+(-4))/2.0) = ceil(2.0) = 2
    // y = (0-(-4))/2 = 2
    // result = (2, 2, 2)
    auto r = IRMath::pos2DIsoToPos3DAtZLevelNew(IRMath::ivec2(0, 0), 2);
    EXPECT_EQ(r.x, 2);
    EXPECT_EQ(r.y, 2);
    EXPECT_EQ(r.z, 2);
    // Round-trip: iso of (2,2,2) = (-2+2, -2-2+4) = (0,0) ✓
    auto iso = IRMath::pos3DtoPos2DIso(r);
    EXPECT_EQ(iso.x, 0);
    EXPECT_EQ(iso.y, 0);
}

TEST(InverseIsoProjectionTest, AltFormMatchesNewFormWithPreAdjustedPos) {
    // pos2DIsoToPos3DAtZLevelAlt takes position already adjusted (origin relative).
    // For the same input as the zLevel=0 case: position=(2,0)
    auto fromNew = IRMath::pos2DIsoToPos3DAtZLevelNew(IRMath::ivec2(2, 0), 0);
    auto fromAlt = IRMath::pos2DIsoToPos3DAtZLevelAlt(IRMath::ivec2(2, 0), 0);
    EXPECT_EQ(fromNew.x, fromAlt.x);
    EXPECT_EQ(fromNew.y, fromAlt.y);
    EXPECT_EQ(fromNew.z, fromAlt.z);
}

TEST(InverseIsoProjectionTest, AltFormAtNonZeroZLevel) {
    // Alt with pre-adjusted position (0,-4) at zLevel=2 matches New at posFromOrigin=(0,0)
    auto fromNew = IRMath::pos2DIsoToPos3DAtZLevelNew(IRMath::ivec2(0, 0), 2);
    auto fromAlt = IRMath::pos2DIsoToPos3DAtZLevelAlt(IRMath::ivec2(0, -4), 2);
    EXPECT_EQ(fromNew.x, fromAlt.x);
    EXPECT_EQ(fromNew.y, fromAlt.y);
    EXPECT_EQ(fromNew.z, fromAlt.z);
}

// ---------------------------------------------------------------------------
// shadowFeederIsoBounds
// Widens an iso-space AABB toward the sun to include off-screen shadow casters.
//
// shift = pos3DtoPos2DIso(sunDir * sweepDistance)
// lowExpand  = (min(0, shift.x), min(0, shift.y))
// highExpand = (max(0, shift.x), max(0, shift.y))
// result = {visible.min + lowExpand, visible.max + highExpand}
// ---------------------------------------------------------------------------

TEST(ShadowFeederIsoBoundsTest, ZeroSweepReturnsVisible) {
    IRMath::IsoBounds2D v{IRMath::vec2(0.0f, 0.0f), IRMath::vec2(10.0f, 10.0f)};
    auto r = IRMath::shadowFeederIsoBounds(v, IRMath::vec3(0.0f, 0.0f, -1.0f), 0.0f);
    EXPECT_NEAR(r.min_.x, 0.0f, kTolerance);
    EXPECT_NEAR(r.min_.y, 0.0f, kTolerance);
    EXPECT_NEAR(r.max_.x, 10.0f, kTolerance);
    EXPECT_NEAR(r.max_.y, 10.0f, kTolerance);
}

TEST(ShadowFeederIsoBoundsTest, NegativeSweepReturnsVisible) {
    IRMath::IsoBounds2D v{IRMath::vec2(0.0f, 0.0f), IRMath::vec2(10.0f, 10.0f)};
    auto r = IRMath::shadowFeederIsoBounds(v, IRMath::vec3(0.0f, 0.0f, -1.0f), -5.0f);
    EXPECT_NEAR(r.min_.x, 0.0f, kTolerance);
    EXPECT_NEAR(r.min_.y, 0.0f, kTolerance);
    EXPECT_NEAR(r.max_.x, 10.0f, kTolerance);
    EXPECT_NEAR(r.max_.y, 10.0f, kTolerance);
}

TEST(ShadowFeederIsoBoundsTest, SunStraightUpExtendsMinY) {
    // sunDir = (0, 0, -1): sun directly overhead (+Z is down in engine convention).
    // pos3DtoPos2DIso(0, 0, -1) = (0, -2).
    // shift = (0, -2) for sweepDistance=1.
    // Casters lie on the -iso.y side of on-screen pixels; min_.y extends downward.
    IRMath::IsoBounds2D v{IRMath::vec2(0.0f, 0.0f), IRMath::vec2(10.0f, 10.0f)};
    auto r = IRMath::shadowFeederIsoBounds(v, IRMath::vec3(0.0f, 0.0f, -1.0f), 1.0f);
    EXPECT_NEAR(r.min_.x, 0.0f, kTolerance);
    EXPECT_NEAR(r.min_.y, -2.0f, kTolerance);
    EXPECT_NEAR(r.max_.x, 10.0f, kTolerance);
    EXPECT_NEAR(r.max_.y, 10.0f, kTolerance);
}

TEST(ShadowFeederIsoBoundsTest, DefaultSunDirectionExpandsCorrectAxes) {
    // Engine default: sunDir = (-0.3, -0.2, -0.93).
    // iso(sunDir) = (-(-0.3)+(-0.2), -(-0.3)-(-0.2)+2*(-0.93)) = (0.1, -1.36).
    // shift = (0.1, -1.36) for sweepDistance=1.
    // lowExpand=(0, -1.36) expands min_.y; highExpand=(0.1, 0) expands max_.x.
    IRMath::IsoBounds2D v{IRMath::vec2(0.0f, 0.0f), IRMath::vec2(10.0f, 10.0f)};
    auto r = IRMath::shadowFeederIsoBounds(v, IRMath::vec3(-0.3f, -0.2f, -0.93f), 1.0f);
    EXPECT_NEAR(r.min_.x, 0.0f, 1e-4f);
    EXPECT_NEAR(r.min_.y, -1.36f, 1e-4f);
    EXPECT_NEAR(r.max_.x, 10.1f, 1e-4f);
    EXPECT_NEAR(r.max_.y, 10.0f, 1e-4f);
}

// ---------------------------------------------------------------------------
// isoAABBOfWorldAABBUnderYaw
// Iso-space AABB of a world box projected under continuous camera Z-yaw.
// Enumerates the 8 world corners through pos3DtoPos2DIsoYawed and bounds them.
// pos3DtoPos2DIsoYawed(p, yaw): vx = p.x*cos + p.y*sin, vy = -p.x*sin + p.y*cos
//   iso = (-vx + vy, -vx - vy + 2*p.z)
// ---------------------------------------------------------------------------

TEST(IsoAABBUnderYawTest, ZeroYawMatchesUnYawedProjection) {
    // yaw=0 reduces to the plain iso projection of the box corners.
    // Box [0,0,0]-[2,2,2]: iso.x=-x+y ∈ [-2,2]; iso.y=-x-y+2z ∈ [-4,4].
    auto b = IRMath::isoAABBOfWorldAABBUnderYaw(
        IRMath::vec3(0.0f),
        IRMath::vec3(2.0f, 2.0f, 2.0f),
        0.0f
    );
    EXPECT_NEAR(b.min_.x, -2.0f, kTolerance);
    EXPECT_NEAR(b.min_.y, -4.0f, kTolerance);
    EXPECT_NEAR(b.max_.x, 2.0f, kTolerance);
    EXPECT_NEAR(b.max_.y, 4.0f, kTolerance);
}

TEST(IsoAABBUnderYawTest, DegeneratePointBox) {
    // Zero-size box → AABB collapses to the single yawed iso point.
    // yaw=0, p=(1,2,3): iso = (-1+2, -1-2+6) = (1, 3).
    auto b = IRMath::isoAABBOfWorldAABBUnderYaw(
        IRMath::vec3(1.0f, 2.0f, 3.0f),
        IRMath::vec3(1.0f, 2.0f, 3.0f),
        0.0f
    );
    EXPECT_NEAR(b.min_.x, 1.0f, kTolerance);
    EXPECT_NEAR(b.min_.y, 3.0f, kTolerance);
    EXPECT_NEAR(b.max_.x, 1.0f, kTolerance);
    EXPECT_NEAR(b.max_.y, 3.0f, kTolerance);
}

TEST(IsoAABBUnderYawTest, QuarterTurnYaw) {
    // yaw=π/2 → cos≈0, sin=1: vx=y, vy=-x.
    //   iso.x = -y - x, iso.y = x - y + 2z.
    // Box [0,0,0]-[2,2,2]: iso.x ∈ [-4,0]; iso.y ∈ [-2,6].
    auto b = IRMath::isoAABBOfWorldAABBUnderYaw(
        IRMath::vec3(0.0f),
        IRMath::vec3(2.0f, 2.0f, 2.0f),
        IRMath::kHalfPi
    );
    EXPECT_NEAR(b.min_.x, -4.0f, 1e-4f);
    EXPECT_NEAR(b.min_.y, -2.0f, 1e-4f);
    EXPECT_NEAR(b.max_.x, 0.0f, 1e-4f);
    EXPECT_NEAR(b.max_.y, 6.0f, 1e-4f);
}

TEST(IsoAABBUnderYawTest, ContainsInteriorPointProjection) {
    // The core cull-safety property: the AABB conservatively contains the
    // projection of any point inside the world box, at an arbitrary yaw.
    const float yaw = 0.7f;
    const IRMath::vec3 lo(0.0f, 0.0f, 0.0f);
    const IRMath::vec3 hi(4.0f, 6.0f, 3.0f);
    auto b = IRMath::isoAABBOfWorldAABBUnderYaw(lo, hi, yaw);
    for (const IRMath::vec3 interior :
         {IRMath::vec3(1.0f, 3.0f, 2.0f),
          IRMath::vec3(4.0f, 0.0f, 3.0f),
          IRMath::vec3(2.5f, 5.5f, 0.5f)}) {
        const IRMath::vec2 iso = IRMath::pos3DtoPos2DIsoYawed(interior, yaw);
        EXPECT_GE(iso.x, b.min_.x - kTolerance);
        EXPECT_LE(iso.x, b.max_.x + kTolerance);
        EXPECT_GE(iso.y, b.min_.y - kTolerance);
        EXPECT_LE(iso.y, b.max_.y + kTolerance);
    }
}

// ---------------------------------------------------------------------------
// cameraYawPivotOffset
// The CAMERA_CENTER rotation-pivot offset: pins a world focus F at a constant
// on-screen position across the yaw sweep, so the scene rotates in place about
// F. Invariant: screen(F) = pos3DtoPos2DIsoYawed(F, yaw) + offset is
// yaw-independent and equals cameraIso + pos3DtoPos2DIso(F).
// ---------------------------------------------------------------------------

TEST(CameraYawPivotOffsetTest, PinsFocusAtConstantScreenPositionAcrossYaw) {
    const IRMath::vec2 cameraIso(16.0f, 16.0f);
    const IRMath::vec3 focus(3.0f, -2.0f, 5.0f); // off-center, z > 0
    const IRMath::vec2 expectedScreen = cameraIso + IRMath::pos3DtoPos2DIso(focus);
    for (float yaw : {-2.0f, -IRMath::kQuarterPi, 0.0f, 0.3f, IRMath::kQuarterPi,
                      IRMath::kHalfPi, IRMath::kPi, 2.5f}) {
        const IRMath::vec2 offset = IRMath::cameraYawPivotOffset(cameraIso, focus, yaw);
        const IRMath::vec2 screen = IRMath::pos3DtoPos2DIsoYawed(focus, yaw) + offset;
        EXPECT_NEAR(screen.x, expectedScreen.x, kTolerance) << "yaw=" << yaw;
        EXPECT_NEAR(screen.y, expectedScreen.y, kTolerance) << "yaw=" << yaw;
    }
}

TEST(CameraYawPivotOffsetTest, YawZeroReturnsCameraIsoExactly) {
    // The no-rotate fast path must be byte-identical to ORIGIN mode.
    const IRMath::vec2 cameraIso(7.0f, -11.0f);
    for (const IRMath::vec3 focus :
         {IRMath::vec3(0.0f, 0.0f, 0.0f), IRMath::vec3(4.0f, 9.0f, -3.0f)}) {
        const IRMath::vec2 offset = IRMath::cameraYawPivotOffset(cameraIso, focus, 0.0f);
        EXPECT_FLOAT_EQ(offset.x, cameraIso.x);
        EXPECT_FLOAT_EQ(offset.y, cameraIso.y);
    }
}

} // namespace

TEST(TrixelCanvasCoverageTest, ContainsViewportWithoutChangingTexelScreenScale) {
    const IRMath::ivec2 logical{642, 722};
    for (float zoom : {1.0f, 2.0f, 3.0f, 4.0f, 16.0f, 64.0f}) {
        for (int density = 1; density <= 16; ++density) {
            const auto backing =
                IRMath::trixelCanvasBackingSize(logical, IRMath::vec2(zoom), density);
            for (int axis = 0; axis < 2; ++axis) {
                const float modelSpan =
                    static_cast<float>(backing[axis]) / logical[axis] * zoom / density;
                EXPECT_GE(modelSpan, 1.0f);
                EXPECT_GE(backing[axis], logical[axis]);
                EXPECT_EQ((backing[axis] - logical[axis]) % 4, 0);
                const float texelScreenScale = modelSpan / backing[axis];
                EXPECT_NEAR(texelScreenScale, zoom / (density * logical[axis]), 1e-8f);
                const int croppedBacking = backing[axis] - 4;
                EXPECT_TRUE(
                    croppedBacking < logical[axis] ||
                    static_cast<float>(croppedBacking) * zoom < density * logical[axis]
                );
            }
        }
    }
}

TEST(TrixelCanvasCoverageTest, DensityAboveZoomRequiresAdditionalStorage) {
    const IRMath::ivec2 logical{642, 722};
    const auto backing = IRMath::trixelCanvasBackingSize(logical, IRMath::vec2(4.0f), 16);
    EXPECT_EQ(backing, IRMath::ivec2(2570, 2890));
    EXPECT_EQ(IRMath::trixelOriginOffsetZ1(backing) % 2, IRMath::trixelOriginOffsetZ1(logical) % 2);
    EXPECT_EQ(IRMath::trixelCanvasBackingSize(logical, IRMath::vec2(4.0f), 4), logical);
}

TEST(TrixelCanvasCoverageTest, RejectsInvalidDensityOrZoomBeforeAllocation) {
    EXPECT_THROW(
        IRMath::trixelCanvasBackingSize({642, 722}, {0.0f, 1.0f}, 1),
        std::invalid_argument
    );
    EXPECT_THROW(
        IRMath::trixelCanvasBackingSize({642, 722}, {1.0f, 1.0f}, 0),
        std::invalid_argument
    );
    EXPECT_THROW(
        IRMath::trixelCanvasBackingSize({642, 722}, {1.0f, 1.0f}, 17),
        std::invalid_argument
    );
}
