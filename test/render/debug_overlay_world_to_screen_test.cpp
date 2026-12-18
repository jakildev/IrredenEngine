#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/render/components/component_debug_draw_queue.hpp>
#include <irreden/render/debug_overlay_draws.hpp>

#include <type_traits>
#include <vector>

namespace {

// A world holding the draw queue, as `System<DEBUG_OVERLAY>::create()` leaves
// it.
class DebugOverlayQueueTest : public testing::Test {
  protected:
    void SetUp() override {
        IRDebug::ensureQueue();
    }

    IREntity::EntityManager m_entity_manager;
};

// Issues every `IRDebug::draw*` that takes no queue argument and `clear()`,
// leaving one line queued.
void drawEverything() {
    using IRMath::vec2;
    using IRMath::vec3;
    using IRMath::vec4;
    IRDebug::drawLine3D(vec3(0), vec3(1), 1, 0, 0);
    IRDebug::drawCircle3D(vec3(0), 2.0f, 0, 1, 0);
    IRDebug::drawTriangle3D(vec3(0), vec3(1, 0, 0), vec3(0, 1, 0), 0, 0, 1);
    IRDebug::drawLineScreen(vec2(0), vec2(5), 1, 1, 0);
    IRDebug::drawTriangleScreen(vec2(0), vec2(5, 0), vec2(0, 5), 1, 0, 1);
    IRDebug::drawRectScreen(vec2(0), vec2(10), vec4(1), vec4(0, 0, 0, 1));
    IRComponents::C_ScreenSpaceMarker marker;
    marker.visible_ = true;
    marker.radiusPoints_ = 4;
    IRDebug::drawScreenMarker(marker, vec2(800, 600), vec2(1));
    IRDebug::drawDotScreen(vec2(3), 2.0f, vec4(1));
    IRDebug::drawDiamond3D(vec3(0), 1.0f, 1, 1, 1);
    IRDebug::drawPath3D({vec3(0), vec3(1), vec3(2)}, 1, 1, 1);
    IRDebug::clear();
    IRDebug::drawLine3D(vec3(0), vec3(1), 1, 0, 0);
}

} // namespace

// `IRDebug::worldToScreen` is public engine API compiled against from outside
// this tree. It delegates to `IRRender::worldPos3DToMouseScreenPx`, the single
// world-to-window-pixel projection owner, so its value needs the live
// RenderManager and this lock holds only the signature.
TEST(DebugOverlayWorldToScreen, KeepsItsVec3ToVec2Signature) {
    static_assert(
        std::is_same_v<decltype(&IRDebug::worldToScreen), IRMath::vec2 (*)(IRMath::vec3)>
    );
    SUCCEED();
}

// Without `System<DEBUG_OVERLAY>` nothing owns the queue, so a draw is dropped
// and never registers the queue type, which would create its backing entity.
TEST(DebugOverlayQueue, DrawsWithNoQueueStoreNothingAndCreateNoEntity) {
    IREntity::EntityManager entityManager;
    const IREntity::EntityId liveBefore = entityManager.getLiveEntityCount();

    drawEverything();

    EXPECT_EQ(entityManager.getLiveEntityCount(), liveBefore);
    EXPECT_EQ(
        entityManager.findComponentType<IRComponents::C_DebugDrawQueue>(),
        IREntity::kNullComponent
    );
    EXPECT_EQ(IRDebug::queueOrNull(), nullptr);
}

TEST(DebugOverlayQueue, RecordsDoNotSurviveIntoANewEntityManager) {
    {
        IREntity::EntityManager entityManager;
        IRDebug::ensureQueue();
        drawEverything();
        ASSERT_EQ(IRDebug::getLines().size(), 1u);
    }
    IREntity::EntityManager entityManager;
    EXPECT_EQ(IRDebug::queueOrNull(), nullptr);
    IRDebug::ensureQueue();
    EXPECT_TRUE(IRDebug::queueOrNull()->empty());
}

TEST_F(DebugOverlayQueueTest, ClearEmptiesEveryRecordList) {
    drawEverything();
    IRDebug::drawCircle3D(IRMath::vec3(0), 1.0f, 1, 1, 1);
    IRDebug::drawTriangleScreen(IRMath::vec2(0), IRMath::vec2(1), IRMath::vec2(2), 1, 1, 1);
    ASSERT_FALSE(IRDebug::queueOrNull()->empty());
    IRDebug::clear();
    EXPECT_TRUE(IRDebug::queueOrNull()->empty());
}

TEST_F(DebugOverlayQueueTest, HiddenMarkerQueuesNothing) {
    IRComponents::C_ScreenSpaceMarker marker;
    IRDebug::drawScreenMarker(marker, IRMath::vec2(800, 600), IRMath::vec2(2));
    EXPECT_TRUE(IRDebug::getScreenTriangles().empty());
    EXPECT_TRUE(IRDebug::getScreenLines().empty());
}

TEST_F(DebugOverlayQueueTest, CrossUsesFixedWindowPointAndRadiusAtEachDisplayScale) {
    for (const IRMath::vec2 scale : {IRMath::vec2(1), IRMath::vec2(2), IRMath::vec2(1.5f, 2)}) {
        IRDebug::clear();
        IRComponents::C_ScreenSpaceMarker marker;
        marker.windowPoint_ = IRMath::vec2(31.25f, 70.5f);
        marker.radiusPoints_ = 6;
        marker.color_ = IRMath::Color(255, 208, 64, 255);
        marker.visible_ = true;
        const IRMath::vec2 framebuffer(800, 600);
        IRDebug::drawScreenMarker(marker, framebuffer, scale);
        const auto &triangles = IRDebug::getScreenTriangles();
        ASSERT_EQ(triangles.size(), 4u);
        IRMath::vec2 sum(0), lo(10000), hi(-10000);
        for (const auto &triangle : triangles) {
            EXPECT_FLOAT_EQ(triangle.r, 1.0f);
            EXPECT_FLOAT_EQ(triangle.g, 208.0f / 255.0f);
            EXPECT_FLOAT_EQ(triangle.bColor, 64.0f / 255.0f);
            EXPECT_FLOAT_EQ(triangle.aColor, 1.0f);
            for (const auto point : {triangle.a, triangle.b, triangle.c}) {
                sum += point;
                lo = IRMath::min(lo, point);
                hi = IRMath::max(hi, point);
            }
        }
        const IRMath::vec2 expected(
            marker.windowPoint_.x * scale.x,
            framebuffer.y - marker.windowPoint_.y * scale.y
        );
        EXPECT_NEAR((sum / 12.0f).x, expected.x, 0.0001f);
        EXPECT_NEAR((sum / 12.0f).y, expected.y, 0.0001f);
        EXPECT_EQ(hi - lo, IRMath::vec2(12) * scale);
        EXPECT_EQ(lo, expected - IRMath::vec2(6) * scale);
        EXPECT_EQ(hi, expected + IRMath::vec2(6) * scale);
        IRDebug::clear();
    }
}
