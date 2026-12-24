#include "common/allocation_counter.hpp"

#include <gtest/gtest.h>

#include <irreden/spatial/nav_flow_field.hpp>

#include <cstdint>
#include <vector>

namespace {

using IRComponents::C_NavFields;

std::int32_t makeField(
    C_NavFields &fields, IRMath::ivec2 windowMin, IRMath::ivec2 windowSize, float cellSize = 1.0f
) {
    return IRPrefab::Nav::createField(fields, {windowMin, windowSize, cellSize});
}

void fillCosts(
    C_NavFields &fields,
    std::int32_t fieldId,
    IRMath::ivec2 windowMin,
    IRMath::ivec2 windowSize,
    std::uint8_t cost = 1
) {
    for (int y = 0; y < windowSize.y; ++y) {
        for (int x = 0; x < windowSize.x; ++x) {
            ASSERT_TRUE(
                IRPrefab::Nav::setCost(fields, fieldId, windowMin + IRMath::ivec2{x, y}, cost)
            );
        }
    }
}

IRMath::vec2 cellCenter(IRMath::ivec2 cell, float cellSize = 1.0f) {
    return (IRMath::vec2(cell) + IRMath::vec2(0.5f)) * cellSize;
}

std::vector<std::uint32_t> integratedSnapshot(
    const C_NavFields &fields,
    std::int32_t fieldId,
    IRMath::ivec2 windowMin,
    IRMath::ivec2 windowSize
) {
    const auto &integrated = fields.fields_[static_cast<std::size_t>(fieldId)].integrated_;
    std::vector<std::uint32_t> result;
    result.reserve(static_cast<std::size_t>(windowSize.x * windowSize.y));
    for (int y = 0; y < windowSize.y; ++y) {
        for (int x = 0; x < windowSize.x; ++x) {
            std::uint32_t cost = IRPrefab::Nav::kUnreachableCost;
            integrated.getCell(windowMin + IRMath::ivec2{x, y}, cost);
            result.push_back(cost);
        }
    }
    return result;
}

TEST(NavFlowField, SingletonAccessorReturnsTheWorldOwnedFields) {
    IREntity::EntityManager entityManager;
    EXPECT_EQ(IRPrefab::Nav::fieldsOrNull(), nullptr);
    C_NavFields &first = IRPrefab::Nav::fields();
    EXPECT_EQ(IRPrefab::Nav::fieldsOrNull(), &first);
    EXPECT_EQ(&IRPrefab::Nav::fields(), &first);
}

TEST(NavFlowField, OpenFieldPointsTowardGoalAndReportsWorldDistance) {
    C_NavFields fields;
    const std::int32_t fieldId = makeField(fields, {-2, -2}, {9, 9}, 2.0f);
    ASSERT_NE(fieldId, IRPrefab::Nav::kInvalidNavFieldId);
    fillCosts(fields, fieldId, {-2, -2}, {9, 9});
    ASSERT_TRUE(IRPrefab::Nav::setGoal(fields, fieldId, {4, 4}));
    ASSERT_TRUE(IRPrefab::Nav::rebuild(fields, fieldId));

    const IRMath::vec2 flow = IRPrefab::Nav::flowAt(fields, fieldId, cellCenter({0, 0}, 2.0f));
    EXPECT_GT(flow.x, 0.0f);
    EXPECT_GT(flow.y, 0.0f);
    EXPECT_NEAR(IRMath::length(flow), 1.0f, 0.0001f);
    EXPECT_NEAR(
        IRPrefab::Nav::distanceAt(fields, fieldId, cellCenter({0, 0}, 2.0f)),
        11.2f,
        0.001f
    );
    EXPECT_EQ(IRPrefab::Nav::flowAt(fields, fieldId, cellCenter({4, 4}, 2.0f)), IRMath::vec2(0.0f));
    EXPECT_EQ(IRPrefab::Nav::distanceAt(fields, fieldId, cellCenter({4, 4}, 2.0f)), 0.0f);
}

TEST(NavFlowField, SampledAgentRoutesThroughWallGapAndReachesGoal) {
    C_NavFields fields;
    constexpr IRMath::ivec2 kWindowSize{12, 10};
    const std::int32_t fieldId = makeField(fields, {0, 0}, kWindowSize);
    ASSERT_NE(fieldId, IRPrefab::Nav::kInvalidNavFieldId);
    fillCosts(fields, fieldId, {0, 0}, kWindowSize);
    for (int y = 0; y < kWindowSize.y; ++y) {
        if (y != 7) {
            ASSERT_TRUE(IRPrefab::Nav::setCost(fields, fieldId, {5, y}, 0));
        }
    }
    constexpr IRMath::ivec2 kGoal{9, 4};
    ASSERT_TRUE(IRPrefab::Nav::setGoal(fields, fieldId, kGoal));
    ASSERT_TRUE(IRPrefab::Nav::rebuild(fields, fieldId));

    IRMath::vec2 position{2.1f, 4.2f};
    bool crossedGap = false;
    bool arrived = false;
    for (int step = 0; step < 640; ++step) {
        const IRMath::ivec2 cell{
            static_cast<int>(IRMath::floor(position.x)),
            static_cast<int>(IRMath::floor(position.y)),
        };
        if (cell.x == 5) {
            EXPECT_EQ(cell.y, 7);
            crossedGap = true;
        }
        if (cell == kGoal) {
            arrived = true;
            break;
        }
        const IRMath::vec2 flow = IRPrefab::Nav::flowAt(fields, fieldId, position);
        ASSERT_NE(flow, IRMath::vec2(0.0f));
        position += flow * 0.1f;
    }
    EXPECT_TRUE(crossedGap);
    EXPECT_TRUE(arrived);
}

TEST(NavFlowField, HighCostCorridorRemainsReachableAcrossTheBoundedDomain) {
    C_NavFields fields;
    constexpr IRMath::ivec2 kWindowSize{1000, 1};
    const std::int32_t fieldId = makeField(fields, {0, 0}, kWindowSize);
    ASSERT_NE(fieldId, IRPrefab::Nav::kInvalidNavFieldId);
    fillCosts(fields, fieldId, {0, 0}, kWindowSize, UINT8_MAX);
    ASSERT_TRUE(IRPrefab::Nav::setGoal(fields, fieldId, {999, 0}));
    ASSERT_TRUE(IRPrefab::Nav::rebuild(fields, fieldId));

    EXPECT_EQ(IRPrefab::Nav::flowAt(fields, fieldId, cellCenter({0, 0})), IRMath::vec2(1.0f, 0.0f));
    EXPECT_GT(IRPrefab::Nav::distanceAt(fields, fieldId, cellCenter({0, 0})), 0.0f);
}

TEST(NavFlowField, RebuildDrainsInputDirtyTracking) {
    C_NavFields fields;
    const std::int32_t fieldId = makeField(fields, {0, 0}, {4, 4});
    ASSERT_NE(fieldId, IRPrefab::Nav::kInvalidNavFieldId);
    fillCosts(fields, fieldId, {0, 0}, {4, 4});
    for (int goal = 0; goal < 1000; ++goal) {
        ASSERT_TRUE(IRPrefab::Nav::setGoal(fields, fieldId, {goal % 4, (goal / 4) % 4}));
    }
    ASSERT_TRUE(IRPrefab::Nav::rebuild(fields, fieldId));

    const auto &field = fields.fields_[static_cast<std::size_t>(fieldId)];
    EXPECT_FALSE(field.costs_.hasDirtyKeys());
    EXPECT_FALSE(field.goals_.hasDirtyKeys());
}

TEST(NavFlowField, DestroyFieldReleasesItsSlot) {
    C_NavFields fields;
    const std::int32_t firstId = makeField(fields, {0, 0}, {4, 4});
    ASSERT_NE(firstId, IRPrefab::Nav::kInvalidNavFieldId);
    EXPECT_TRUE(IRPrefab::Nav::destroyField(fields, firstId));
    EXPECT_FALSE(IRPrefab::Nav::destroyField(fields, firstId));

    EXPECT_EQ(makeField(fields, {5, 5}, {2, 2}), firstId);
}

TEST(NavFlowField, EnclosedPocketAndOutsideWindowAreUnreachable) {
    C_NavFields fields;
    const std::int32_t fieldId = makeField(fields, {0, 0}, {8, 8});
    ASSERT_NE(fieldId, IRPrefab::Nav::kInvalidNavFieldId);
    fillCosts(fields, fieldId, {0, 0}, {8, 8});
    for (int y = 2; y <= 4; ++y) {
        for (int x = 2; x <= 4; ++x) {
            if (x != 3 || y != 3) {
                ASSERT_TRUE(IRPrefab::Nav::setCost(fields, fieldId, {x, y}, 0));
            }
        }
    }
    ASSERT_TRUE(IRPrefab::Nav::setGoal(fields, fieldId, {7, 7}));
    ASSERT_TRUE(IRPrefab::Nav::rebuild(fields, fieldId));

    EXPECT_EQ(IRPrefab::Nav::flowAt(fields, fieldId, cellCenter({3, 3})), IRMath::vec2(0.0f));
    EXPECT_EQ(IRPrefab::Nav::distanceAt(fields, fieldId, cellCenter({3, 3})), -1.0f);
    EXPECT_EQ(IRPrefab::Nav::flowAt(fields, fieldId, {-0.5f, 2.5f}), IRMath::vec2(0.0f));
    EXPECT_EQ(IRPrefab::Nav::distanceAt(fields, fieldId, {-0.5f, 2.5f}), -1.0f);
}

TEST(NavFlowField, RebuildIsDeterministicAndSamplingAllocatesNothing) {
    C_NavFields fields;
    const std::int32_t fieldId = makeField(fields, {-5, -4}, {13, 11});
    ASSERT_NE(fieldId, IRPrefab::Nav::kInvalidNavFieldId);
    fillCosts(fields, fieldId, {-5, -4}, {13, 11});
    for (int y = -3; y <= 4; ++y) {
        ASSERT_TRUE(IRPrefab::Nav::setCost(fields, fieldId, {1, y}, y == 2 ? 1 : 0));
    }
    ASSERT_TRUE(IRPrefab::Nav::addGoal(fields, fieldId, {-4, -3}));
    ASSERT_TRUE(IRPrefab::Nav::addGoal(fields, fieldId, {7, 6}));
    ASSERT_TRUE(IRPrefab::Nav::rebuild(fields, fieldId));
    const std::vector<std::uint32_t> first =
        integratedSnapshot(fields, fieldId, {-5, -4}, {13, 11});

    ASSERT_TRUE(IRPrefab::Nav::rebuild(fields, fieldId));
    EXPECT_EQ(integratedSnapshot(fields, fieldId, {-5, -4}, {13, 11}), first);

    const IRTest::AllocationCounter allocations;
    for (int sample = 0; sample < 1000; ++sample) {
        const IRMath::vec2 position = cellCenter({-3 + sample % 7, -2 + sample % 5});
        (void)IRPrefab::Nav::flowAt(fields, fieldId, position);
        (void)IRPrefab::Nav::distanceAt(fields, fieldId, position);
    }
    EXPECT_EQ(allocations.allocations(), 0u);
}

TEST(NavFlowField, OversizedRebuildIsRefused) {
    C_NavFields fields;
    const std::int32_t fieldId = makeField(fields, {0, 0}, {1025, 1024});
    ASSERT_NE(fieldId, IRPrefab::Nav::kInvalidNavFieldId);
    EXPECT_FALSE(IRPrefab::Nav::rebuild(fields, fieldId));
}

} // namespace
