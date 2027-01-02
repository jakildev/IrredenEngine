#include <gtest/gtest.h>

#include "common/allocation_counter.hpp"
#include "common/pool_upload_coverage.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/common/components/entity_anchor.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/update/components/component_action_animation.hpp>
#include <irreden/update/components/component_anim_color_state.hpp>
#include <irreden/update/systems/system_animation_color.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// A pool that has handed out a span queues record and active-mask uploads
// without allocating, whatever the previous frame queued.

namespace {

using IRComponents::C_ActionAnimation;
using IRComponents::C_AnimColorState;
using IRComponents::C_CanvasFogOfWar;
using IRComponents::C_VoxelPool;
using IRComponents::C_VoxelSetNew;
using IRComponents::EntityAnchor;
using IRMath::Color;
using IRMath::ivec3;
using IRTest::changedCount;
using IRTest::expectCovered;
using IRTest::PoolSnapshot;

constexpr Color kSetColor{200, 120, 60, 255};

// One-voxel animated sets, each followed by an unowned gap, in a pool that fits
// them exactly. ANIMATION_COLOR recolors each one from its idle branch, so the
// tick's only storage is the pool's two upload queues.
class AnimatedRecolor {
  public:
    AnimatedRecolor(int setCount, int slotsPerSet, ivec3 poolSize)
        : m_canvas{IREntity::createEntity(C_VoxelPool{poolSize})} {
        EXPECT_EQ(setCount * slotsPerSet, poolSize.x * poolSize.y * poolSize.z);
        // An uninitialized state would take the set's own color on the first tick.
        C_AnimColorState colorState;
        colorState.baseInitialized_ = true;
        for (int i = 0; i < setCount; ++i) {
            m_actors.push_back(
                IREntity::createEntity(
                    C_ActionAnimation{},
                    colorState,
                    C_VoxelSetNew{ivec3(1, 1, 1), kSetColor, EntityAnchor::CENTER, m_canvas}
                )
            );
            pool().allocateVoxels(static_cast<unsigned int>(slotsPerSet - 1));
        }
        drain();
    }

    C_VoxelPool &pool() {
        return IREntity::getComponent<C_VoxelPool>(m_canvas);
    }

    IREntity::EntityId canvas() const {
        return m_canvas;
    }

    // What the render frame does with the pool between two update frames. The
    // sets then switch between visible and transparent, so every tick until the
    // next drain changes mask words as well as records.
    void drain() {
        constexpr bool kContinuousYaw = true;
        pool().rebuildChunkBounds(IRMath::CardinalIndex::k0, kContinuousYaw, 0.3f);
        pool().clearPendingRecordUploads();
        m_before = {pool().getColors(), pool().getActiveMask()};
        m_alpha = m_alpha == 0 ? 255 : 0;
    }

    // Recolors the first @p setCount sets and requires that nothing allocated
    // and that the queues cover every change since the last drain.
    void expectTickDoesNotAllocate(std::size_t setCount) {
        ASSERT_LE(setCount, m_actors.size());
        const Color color{static_cast<std::uint8_t>(++m_ticks), 90, 30, m_alpha};
        std::size_t allocations = 0;
        std::size_t recordGrowths = 0;
        std::size_t maskGrowths = 0;
        for (std::size_t i = 0; i < setCount; ++i) {
            const auto &animation = IREntity::getComponent<C_ActionAnimation>(m_actors[i]);
            auto &state = IREntity::getComponent<C_AnimColorState>(m_actors[i]);
            auto &set = IREntity::getComponent<C_VoxelSetNew>(m_actors[i]);
            state.currentColor_ = color;
            const std::size_t recordCapacity = pool().getPendingRecordRanges().capacity();
            const std::size_t maskCapacity = pool().getPendingMaskWordRanges().capacity();

            const IRTest::AllocationCounter counter;
            m_system.tick(animation, state, set);
            allocations += counter.allocations();

            recordGrowths += pool().getPendingRecordRanges().capacity() != recordCapacity;
            maskGrowths += pool().getPendingMaskWordRanges().capacity() != maskCapacity;
            ASSERT_EQ(set.voxels()[0].color_.toPackedRGBA(), color.toPackedRGBA()) << "set " << i;
        }
        EXPECT_EQ(allocations, 0u);
        EXPECT_EQ(recordGrowths, 0u);
        EXPECT_EQ(maskGrowths, 0u);
        expectQueuesCoverOrAreFull();
    }

    bool recordsFull() {
        return full(pool().getPendingRecordRanges(), pool().getColors().size());
    }

    bool maskFull() {
        return full(pool().getPendingMaskWordRanges(), pool().getActiveMask().size());
    }

  private:
    static bool full(const IRSystem::detail::PendingRanges &ranges, std::size_t elementCount) {
        return ranges.size() >= C_VoxelPool::pendingUploadRangeLimit(elementCount);
    }

    void expectQueuesCoverOrAreFull() {
        const std::size_t live = static_cast<std::size_t>(pool().getLiveVoxelCount());
        EXPECT_GT(changedCount(m_before.records_, pool().getColors()), 0u);
        EXPECT_GT(changedCount(m_before.mask_, pool().getActiveMask()), 0u);
        if (!recordsFull()) {
            expectCovered(
                m_before.records_,
                pool().getColors(),
                pool().getPendingRecordRanges(),
                live,
                "record"
            );
        }
        if (!maskFull()) {
            expectCovered(
                m_before.mask_,
                pool().getActiveMask(),
                pool().getPendingMaskWordRanges(),
                pool().getActiveMask().size(),
                "mask"
            );
        }
    }

    IREntity::EntityId m_canvas;
    std::vector<IREntity::EntityId> m_actors;
    IRSystem::System<IRSystem::ANIMATION_COLOR> m_system;
    PoolSnapshot m_before;
    int m_ticks = 0;
    std::uint8_t m_alpha = 255;
};

class VoxelUploadQueueCapacityTest : public ::testing::Test {
  protected:
    IREntity::EntityManager m_entityManager;
};

// Two mask words per set, so neither queue can merge neighbouring sets.
constexpr int kSeparatedSetSlots = 2 * static_cast<int>(IRComponents::kVoxelActiveMaskBits);

TEST_F(VoxelUploadQueueCapacityTest, RecoloringMoreSetsThanTheLastFrameDoesNotAllocate) {
    AnimatedRecolor scene(1024, kSeparatedSetSlots, ivec3(64, 64, 16));
    const auto tick = [&](std::string_view name, std::size_t setCount) {
        SCOPED_TRACE(name);
        scene.expectTickDoesNotAllocate(setCount);
    };

    tick("64 sets", 64);
    EXPECT_EQ(scene.pool().getPendingRecordRanges().size(), 64u);
    EXPECT_EQ(scene.pool().getPendingMaskWordRanges().size(), 64u);
    scene.drain();
    tick("next frame, 1024 sets", 1024);
    scene.drain();
    tick("the same 1024 sets again", 1024);
    EXPECT_FALSE(scene.recordsFull());
    EXPECT_FALSE(scene.maskFull());
    tick("second update tick before the drain", 1024);
    tick("third update tick before the drain", 1024);
    EXPECT_FALSE(scene.recordsFull());
}

TEST_F(VoxelUploadQueueCapacityTest, RecoloringPastTheQueueLimitDoesNotAllocate) {
    AnimatedRecolor scene(64, 2, ivec3(128, 1, 1));
    for (int i = 0; i < 6; ++i) {
        SCOPED_TRACE(i);
        scene.expectTickDoesNotAllocate(64);
    }
    EXPECT_TRUE(scene.recordsFull());
}

TEST_F(VoxelUploadQueueCapacityTest, QueueCapacitySurvivesMovingTheCanvasRow) {
    AnimatedRecolor scene(64, kSeparatedSetSlots, ivec3(64, 64, 1));
    const C_VoxelPool *const before = &scene.pool();
    IREntity::setComponent(scene.canvas(), C_CanvasFogOfWar{C_CanvasFogOfWar::HeadlessInit{}});
    ASSERT_NE(&scene.pool(), before) << "the canvas row did not move";

    scene.expectTickDoesNotAllocate(64);
}

} // namespace
