#include <gtest/gtest.h>

#include <irreden/input/systems/system_entity_hover_detect.hpp>

namespace {

using HoverDetect = IRSystem::System<IRSystem::ENTITY_HOVER_DETECT>;

TEST(EntityHoverDetect, PendingPickTimeoutCountsPresentedFrames) {
    HoverDetect::PendingPickDispatch pending;
    pending.active_ = true;
    pending.frameId_ = 17;

    for (int tick = 0; tick < 8; ++tick) {
        EXPECT_FALSE(pending.waitExpired(17));
    }
    EXPECT_FALSE(pending.waitExpired(18));
    EXPECT_FALSE(pending.waitExpired(19));
    EXPECT_FALSE(pending.waitExpired(20));
    EXPECT_TRUE(pending.waitExpired(21));
}

TEST(EntityHoverDetect, DestroyedEntityIsRemovedFromEveryPendingFallback) {
    HoverDetect system;
    constexpr IREntity::EntityId destroyed = 42;
    system.previousHoveredEntity_ = destroyed;
    system.pendingPick_.hitboxPick_.entity_ = destroyed;
    system.pendingPick_.fallbackPick_.entity_ = destroyed;
    system.pendingPick_.guiHovered_ = destroyed;

    system.forgetDestroyedEntity(destroyed);

    EXPECT_EQ(system.previousHoveredEntity_, IREntity::kNullEntity);
    EXPECT_EQ(system.pendingPick_.hitboxPick_.entity_, IREntity::kNullEntity);
    EXPECT_EQ(system.pendingPick_.fallbackPick_.entity_, IREntity::kNullEntity);
    EXPECT_EQ(system.pendingPick_.guiHovered_, IREntity::kNullEntity);
}

} // namespace
