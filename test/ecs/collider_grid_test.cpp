#include "common/allocation_counter.hpp"

#include <gtest/gtest.h>

#include <irreden/spatial/collider_grid.hpp>

#include <algorithm>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace {

using IRPrefab::Spatial::ColliderBox;
using IRPrefab::Spatial::ColliderGrid;
using IRPrefab::Spatial::ColliderGridCapacity;
using IRPrefab::Spatial::ColliderHit;
using IRPrefab::Spatial::ColliderRecord;

constexpr std::uint32_t kLayer = 1u;

ColliderRecord record(IREntity::EntityId id, IRMath::vec3 min, IRMath::vec3 max) {
    return ColliderRecord{id, ColliderBox{min, max}, kLayer, kLayer, 0u};
}

bool overlaps(const ColliderBox &left, const ColliderBox &right) {
    return left.min_.x <= right.max_.x && left.max_.x >= right.min_.x &&
           left.min_.y <= right.max_.y && left.max_.y >= right.min_.y &&
           left.min_.z <= right.max_.z && left.max_.z >= right.min_.z;
}

std::uint32_t nextRandom(std::uint32_t &state) {
    state = state * 1664525u + 1013904223u;
    return state;
}

float randomCoord(std::uint32_t &state) {
    return static_cast<float>(static_cast<int>(nextRandom(state) % 2048u) - 1024) * 0.5f;
}

std::set<std::pair<IREntity::EntityId, IREntity::EntityId>>
brutePairs(const std::vector<ColliderRecord> &records) {
    std::set<std::pair<IREntity::EntityId, IREntity::EntityId>> result;
    for (std::size_t i = 0; i < records.size(); ++i) {
        for (std::size_t j = i + 1; j < records.size(); ++j) {
            if (overlaps(records[i].box_, records[j].box_)) {
                result.emplace(records[i].id_, records[j].id_);
            }
        }
    }
    return result;
}

std::set<std::pair<IREntity::EntityId, IREntity::EntityId>> gridPairs(
    const ColliderGrid &grid,
    const std::vector<ColliderRecord> &records,
    std::vector<ColliderHit> &hits
) {
    std::set<std::pair<IREntity::EntityId, IREntity::EntityId>> result;
    for (const ColliderRecord &item : records) {
        grid.query(ColliderHit{item}, hits);
        std::set<IREntity::EntityId> unique;
        for (const ColliderHit &hit : hits) {
            EXPECT_TRUE(unique.insert(hit.record_.id_).second)
                << "candidate reported more than once";
            if (item.id_ < hit.record_.id_) {
                result.emplace(item.id_, hit.record_.id_);
            }
        }
    }
    return result;
}

TEST(ColliderGridTest, SeededBoxesMatchBruteForceBeforeAndAfterResort) {
    std::vector<ColliderRecord> records;
    records.reserve(10000);
    std::uint32_t random = 0x5687u;
    for (IREntity::EntityId id = 1; id <= 9996; ++id) {
        const IRMath::vec3 min(randomCoord(random), randomCoord(random), randomCoord(random));
        const float edge = 0.25f + static_cast<float>(nextRandom(random) % 8u) * 0.25f;
        records.push_back(record(id, min, min + IRMath::vec3(edge)));
    }
    records.push_back(record(9997, IRMath::vec3(31.0f), IRMath::vec3(32.0f)));   // chunk border
    records.push_back(record(9998, IRMath::vec3(32.0f), IRMath::vec3(33.0f)));   // exact touch
    records.push_back(record(9999, IRMath::vec3(-1.0f), IRMath::vec3(1.0f)));    // negative
    records.push_back(record(10000, IRMath::vec3(-20.0f), IRMath::vec3(20.0f))); // oversize

    ColliderGrid grid;
    for (const ColliderRecord &item : records) {
        grid.insertStatic(item);
    }

    std::vector<ColliderHit> hits;
    const auto expected = brutePairs(records);
    ASSERT_FALSE(expected.empty());
    EXPECT_EQ(gridPairs(grid, records, hits), expected);

    EXPECT_GT(grid.build(), 0u);
    EXPECT_EQ(gridPairs(grid, records, hits), expected);
}

TEST(ColliderGridTest, StraddlingBoxAndMoverSweepAreFoundOnce) {
    ColliderGrid grid;
    const ColliderRecord straddling = record(1, IRMath::vec3(3.0f), IRMath::vec3(5.0f));
    const ColliderRecord inside = record(2, IRMath::vec3(4.5f), IRMath::vec3(4.75f));
    const ColliderRecord mover =
        record(3, IRMath::vec3(20.0f, 4.0f, 4.0f), IRMath::vec3(21.0f, 5.0f, 5.0f));
    grid.insertStatic(straddling);
    grid.insertStatic(inside);
    grid.insertMover(mover, IRMath::vec3(18.0f, 0.0f, 0.0f));
    grid.build();

    std::vector<ColliderHit> hits;
    grid.query(ColliderHit{straddling}, hits);
    ASSERT_EQ(hits.size(), 2u);
    EXPECT_EQ(
        std::count_if(
            hits.begin(),
            hits.end(),
            [](const ColliderHit &hit) { return hit.record_.id_ == 2; }
        ),
        1
    );
    EXPECT_EQ(
        std::count_if(
            hits.begin(),
            hits.end(),
            [](const ColliderHit &hit) { return hit.record_.id_ == 3; }
        ),
        1
    );
}

TEST(ColliderGridTest, ExactTouchNegativeOversizeAndEightCellCasesAreFound) {
    ColliderGrid grid;
    const std::vector<ColliderRecord> records{
        record(1, IRMath::vec3(31.0f), IRMath::vec3(32.0f)),
        record(2, IRMath::vec3(32.0f), IRMath::vec3(33.0f)),
        record(3, IRMath::vec3(-33.0f), IRMath::vec3(-31.0f)),
        record(4, IRMath::vec3(-32.0f), IRMath::vec3(-31.5f)),
        record(5, IRMath::vec3(-20.0f), IRMath::vec3(20.0f)),
        record(6, IRMath::vec3(19.0f), IRMath::vec3(21.0f)),
        record(7, IRMath::vec3(3.0f), IRMath::vec3(5.0f)),
        record(8, IRMath::vec3(4.0f), IRMath::vec3(4.5f))
    };
    for (const ColliderRecord &item : records) {
        grid.insertStatic(item);
    }
    grid.build();

    std::vector<ColliderHit> hits;
    for (std::size_t i = 0; i < records.size(); i += 2) {
        grid.query(ColliderHit{records[i]}, hits);
        EXPECT_EQ(
            std::count_if(
                hits.begin(),
                hits.end(),
                [&](const ColliderHit &hit) { return hit.record_.id_ == records[i + 1].id_; }
            ),
            1
        ) << "special-case pair index "
          << i / 2;
    }
}

TEST(ColliderGridTest, RepeatedBuildAndQueryGrowNoCapacityOrAllocate) {
    ColliderGrid grid;
    std::vector<ColliderRecord> records;
    for (IREntity::EntityId id = 1; id <= 64; ++id) {
        const float x = static_cast<float>(id % 8u) * 2.0f;
        const float y = static_cast<float>((id / 8u) % 8u) * 2.0f;
        records.push_back(
            record(id, IRMath::vec3(x, y, 0.0f), IRMath::vec3(x + 1.0f, y + 1.0f, 1.0f))
        );
        grid.insertMover(records.back(), IRMath::vec3(0.5f, 0.0f, 0.0f));
    }
    grid.build();
    std::vector<ColliderHit> hits;
    hits.reserve(64);
    grid.query(ColliderHit{records.front()}, hits);
    const ColliderGridCapacity warmCapacity = grid.capacity();
    const std::size_t outCapacity = hits.capacity();

    const IRTest::AllocationCounter allocations;
    grid.build();
    grid.query(ColliderHit{records.front()}, hits);

    EXPECT_EQ(grid.capacity(), warmCapacity);
    EXPECT_EQ(hits.capacity(), outCapacity);
    EXPECT_EQ(allocations.allocations(), 0u);
}

TEST(ColliderGridTest, DroppedChunkReusesPooledPartition) {
    ColliderGrid grid;
    grid.insertStatic(record(1, IRMath::vec3(1.0f), IRMath::vec3(2.0f)));
    grid.build();
    const auto before = grid.capacity();
    grid.dropChunk(IRWorld::Chunk::pack(IRMath::ivec3(0)));
    grid.insertStatic(record(2, IRMath::vec3(65.0f), IRMath::vec3(66.0f)));
    grid.build();
    EXPECT_EQ(grid.capacity().partitions_, before.partitions_);
}

} // namespace
