#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/render/cull_viewport_state.hpp>

// The cull state lives on a world-scoped singleton: writes are visible through
// every accessor while the world lives, and a fresh EntityManager starts from
// the component defaults.

namespace {

using IRMath::ivec2;
using IRMath::vec2;

TEST(CullViewportSingleton, FreezePinsTheViewportWithinAWorld) {
    IREntity::EntityManager entityManager;

    IRRender::updateCullViewport(vec2(1.0f, 2.0f), vec2(1.0f), ivec2(100, 50));
    EXPECT_EQ(IRRender::getCullViewport().canvasSize_, ivec2(100, 50));
    EXPECT_FALSE(IRRender::getCullViewport().frozen_);

    IRRender::setCullingFrozen(true);
    EXPECT_TRUE(IRRender::isCullingFrozen());
    // The request lands in the viewport only at the next update.
    EXPECT_FALSE(IRRender::getCullViewport().frozen_);

    IRRender::updateCullViewport(vec2(3.0f, 4.0f), vec2(2.0f), ivec2(320, 180));
    const IRRender::CullViewportState &cull = IRRender::getCullViewport();
    EXPECT_TRUE(cull.frozen_);
    EXPECT_EQ(cull.cameraIso_, vec2(3.0f, 4.0f));
    EXPECT_EQ(cull.zoom_, vec2(2.0f));
    EXPECT_EQ(cull.canvasSize_, ivec2(320, 180));

    IRRender::updateCullViewport(vec2(50.0f, 60.0f), vec2(1.0f), ivec2(640, 360));
    EXPECT_EQ(cull.cameraIso_, vec2(3.0f, 4.0f));
    EXPECT_EQ(cull.canvasSize_, ivec2(320, 180));

    IRRender::setCullingFrozen(false);
    IRRender::updateCullViewport(vec2(50.0f, 60.0f), vec2(1.0f), ivec2(640, 360));
    EXPECT_FALSE(cull.frozen_);
    EXPECT_EQ(cull.canvasSize_, ivec2(640, 360));
}

TEST(CullViewportSingleton, CachedComponentAndFreeAccessorsShareOneRow) {
    IREntity::EntityManager entityManager;
    IRRender::ensureCullViewportSingleton();

    IRComponents::C_CullViewport &cull = IRRender::cullViewportSingleton();
    cull.freezeRequested_ = true;
    IRRender::updateCullViewport(cull, vec2(0.0f), vec2(1.0f), ivec2(8, 8));

    EXPECT_TRUE(IRRender::isCullingFrozen());
    EXPECT_EQ(&IRRender::getCullViewport(), &cull.viewport_);
    EXPECT_EQ(&IRRender::getLightAnchorFreeze(), &cull.lightAnchor_);
    EXPECT_EQ(IRRender::getCullViewport().canvasSize_, ivec2(8, 8));
}

TEST(CullViewportSingleton, StateDiesWithItsEntityManager) {
    {
        IREntity::EntityManager entityManager;
        IRRender::setCullingMinimapEnabled(false);
        IRRender::setCullingFrozen(true);
        IRRender::updateCullViewport(vec2(3.0f, 4.0f), vec2(2.0f), ivec2(320, 180));

        ASSERT_TRUE(IRRender::isCullingFrozen());
        ASSERT_FALSE(IRRender::isCullingMinimapEnabled());
        ASSERT_TRUE(IRRender::getCullViewport().frozen_);
        ASSERT_EQ(IRRender::getCullViewport().canvasSize_, ivec2(320, 180));
    }

    IREntity::EntityManager entityManager;
    EXPECT_FALSE(IRRender::isCullingFrozen());
    EXPECT_TRUE(IRRender::isCullingMinimapEnabled());
    EXPECT_FALSE(IRRender::getCullViewport().frozen_);
    EXPECT_EQ(IRRender::getCullViewport().canvasSize_, ivec2(0));
    EXPECT_EQ(IRRender::getCullViewport().cameraIso_, vec2(0.0f));
    EXPECT_FALSE(IRRender::getLightAnchorFreeze().frozen_);
}

} // namespace
