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
using IRPrefab::Spatial::ColliderGridRemoval;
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

std::vector<ColliderRecord>
seededRecords(IREntity::EntityId firstId, std::size_t count, std::uint32_t seed, float scale) {
    std::vector<ColliderRecord> records;
    records.reserve(count);
    std::uint32_t random = seed;
    for (std::size_t i = 0; i < count; ++i) {
        const IRMath::vec3 min =
            IRMath::vec3(randomCoord(random), randomCoord(random), randomCoord(random)) * scale;
        const float edge = 0.25f + static_cast<float>(nextRandom(random) % 24u) * 0.25f;
        records.push_back(
            record(firstId + static_cast<IREntity::EntityId>(i), min, min + IRMath::vec3(edge))
        );
    }
    return records;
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

ColliderBox sweptBox(const ColliderBox &box, IRMath::vec3 displacement) {
    return ColliderBox{
        IRMath::min(box.min_, box.min_ - displacement),
        IRMath::max(box.max_, box.max_ - displacement)
    };
}

TEST(ColliderGridTest, SeededStaticAndMoverMixMatchesBruteForce) {
    std::vector<ColliderRecord> records;
    std::vector<ColliderRecord> swept;
    std::vector<IRMath::vec3> displacements;
    std::uint32_t random = 0x5688u;
    ColliderGrid grid;
    for (IREntity::EntityId id = 1; id <= 4000; ++id) {
        const IRMath::vec3 min =
            IRMath::vec3(randomCoord(random), randomCoord(random), randomCoord(random)) * 0.125f;
        const float edge = 0.25f + static_cast<float>(nextRandom(random) % 8u) * 0.25f;
        records.push_back(record(id, min, min + IRMath::vec3(edge)));
        IRMath::vec3 displacement(0.0f);
        if (id % 4u == 0u) {
            displacement = IRMath::vec3(
                static_cast<float>(static_cast<int>(nextRandom(random) % 9u) - 4),
                static_cast<float>(static_cast<int>(nextRandom(random) % 9u) - 4),
                static_cast<float>(static_cast<int>(nextRandom(random) % 9u) - 4)
            );
            grid.insertMover(records.back(), displacement);
        } else {
            grid.insertStatic(records.back());
        }
        displacements.push_back(displacement);
        swept.push_back(records.back());
        swept.back().box_ = sweptBox(records.back().box_, displacement);
    }
    grid.build();

    std::set<std::pair<IREntity::EntityId, IREntity::EntityId>> found;
    std::vector<ColliderHit> hits;
    for (std::size_t i = 0; i < records.size(); ++i) {
        grid.query(ColliderHit{records[i], displacements[i]}, hits);
        std::set<IREntity::EntityId> unique;
        for (const ColliderHit &hit : hits) {
            EXPECT_TRUE(unique.insert(hit.record_.id_).second)
                << "candidate reported more than once";
            if (records[i].id_ < hit.record_.id_) {
                found.emplace(records[i].id_, hit.record_.id_);
            }
        }
    }
    const auto expected = brutePairs(swept);
    ASSERT_FALSE(expected.empty());
    EXPECT_EQ(found, expected);
}

TEST(ColliderGridTest, RemovedStaticsLeaveEveryCellTheyWereFiledIn) {
    ColliderGrid grid;
    const ColliderRecord inside = record(1, IRMath::vec3(1.25f), IRMath::vec3(1.75f));
    const ColliderRecord straddling = record(2, IRMath::vec3(31.0f), IRMath::vec3(33.0f));
    const ColliderRecord kept = record(3, IRMath::vec3(30.5f), IRMath::vec3(31.5f));
    const ColliderRecord tail = record(4, IRMath::vec3(1.0f), IRMath::vec3(1.5f));
    grid.insertStatic(inside);
    grid.insertStatic(straddling);
    grid.insertStatic(kept);
    grid.build();
    grid.insertStatic(tail);
    EXPECT_EQ(grid.staticEntryCount(), 1u + 8u + 1u + 1u);

    const std::vector<ColliderGridRemoval> removals{
        {inside.id_, inside.box_},
        {straddling.id_, straddling.box_},
        {tail.id_, tail.box_}
    };
    grid.removeStatics(removals);
    EXPECT_EQ(grid.staticEntryCount(), 1u);

    std::vector<ColliderHit> hits;
    grid.query(ColliderHit{record(9, IRMath::vec3(-40.0f), IRMath::vec3(70.0f))}, hits);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits.front().record_.id_, kept.id_);

    grid.insertStatic(inside);
    grid.build();
    grid.query(ColliderHit{record(9, IRMath::vec3(1.0f), IRMath::vec3(2.0f))}, hits);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits.front().record_.id_, inside.id_);
}

TEST(ColliderGridTest, SingletonRemovalBurstIsInvisibleBeforeOneBuildAndReusesCapacity) {
    constexpr IREntity::EntityId kCount = 4096;
    ColliderGrid grid;
    std::vector<ColliderRecord> records;
    records.reserve(kCount);
    for (IREntity::EntityId id = 1; id <= kCount; ++id) {
        const IREntity::EntityId cell = id - 1;
        const IRMath::vec3 min{
            static_cast<float>(cell % 16u) * 2.0f,
            static_cast<float>((cell / 16u) % 16u) * 2.0f,
            static_cast<float>(cell / 256u) * 2.0f
        };
        records.push_back(record(id, min, min + IRMath::vec3(0.5f)));
        grid.insertStatic(records.back());
    }
    grid.build();

    const auto removeOneAtATime = [&]() {
        for (const ColliderRecord &item : records) {
            const ColliderGridRemoval removal{item.id_, item.box_};
            grid.removeStatics(std::span<const ColliderGridRemoval>(&removal, 1));
        }
    };
    removeOneAtATime();

    std::vector<ColliderHit> hits;
    grid.query(ColliderHit{record(kCount + 1, IRMath::vec3(0.0f), IRMath::vec3(32.0f))}, hits);
    EXPECT_TRUE(hits.empty());
    EXPECT_EQ(grid.staticEntryCount(), 0u);
    grid.build();
    EXPECT_EQ(grid.staticEntryCount(), 0u);

    for (const ColliderRecord &item : records) {
        grid.insertStatic(item);
    }
    grid.build();
    const ColliderGridCapacity warmCapacity = grid.capacity();
    const IRTest::AllocationCounter allocations;
    removeOneAtATime();
    grid.build();
    EXPECT_EQ(grid.capacity(), warmCapacity);
    EXPECT_EQ(allocations.allocations(), 0u);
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

TEST(ColliderGridTest, SortedStaticsAndATailInOnePartitionMatchBruteForce) {
    std::vector<ColliderRecord> records = seededRecords(1, 3000, 0x5689u, 0.0625f);
    const std::vector<ColliderRecord> tail = seededRecords(5001, 3000, 0x568Au, 0.0625f);
    ColliderGrid grid;
    for (const ColliderRecord &item : records) {
        grid.insertStatic(item);
    }
    EXPECT_GT(grid.build(), 0u);
    for (const ColliderRecord &item : tail) {
        grid.insertStatic(item);
    }
    records.insert(records.end(), tail.begin(), tail.end());

    std::vector<ColliderHit> hits;
    const auto expected = brutePairs(records);
    ASSERT_FALSE(expected.empty());
    EXPECT_EQ(gridPairs(grid, records, hits), expected);

    EXPECT_GT(grid.build(), 0u);
    EXPECT_EQ(gridPairs(grid, records, hits), expected);
}

TEST(ColliderGridTest, QueriesMatchBruteForceAfterRemovingSortedAndTailStatics) {
    const std::vector<ColliderRecord> sorted = seededRecords(1, 3000, 0x568Bu, 0.0625f);
    const std::vector<ColliderRecord> tail = seededRecords(5001, 1000, 0x568Cu, 0.0625f);
    ColliderGrid grid;
    for (const ColliderRecord &item : sorted) {
        grid.insertStatic(item);
    }
    grid.build();
    for (const ColliderRecord &item : tail) {
        grid.insertStatic(item);
    }

    std::vector<ColliderRecord> kept;
    std::vector<ColliderGridRemoval> removals;
    for (const std::vector<ColliderRecord> *set : {&sorted, &tail}) {
        for (const ColliderRecord &item : *set) {
            if (item.id_ % 3u == 0u) {
                removals.push_back(ColliderGridRemoval{item.id_, item.box_});
            } else {
                kept.push_back(item);
            }
        }
    }
    std::sort(removals.begin(), removals.end(), [](const auto &a, const auto &b) {
        return a.id_ < b.id_;
    });
    grid.removeStatics(removals);

    std::vector<ColliderHit> hits;
    const auto expected = brutePairs(kept);
    ASSERT_FALSE(expected.empty());
    EXPECT_EQ(gridPairs(grid, kept, hits), expected);

    grid.build();
    EXPECT_EQ(gridPairs(grid, kept, hits), expected);
    grid.query(ColliderHit{record(0, IRMath::vec3(-80.0f), IRMath::vec3(80.0f))}, hits);
    EXPECT_EQ(hits.size(), kept.size());
}

TEST(ColliderGridTest, QueriesMatchBruteForceInADroppedChunksReusedPartition) {
    // Each set lies inside one chunk, so dropping a chunk loses no pair of
    // the sets that remain.
    const auto inChunk = [](IREntity::EntityId firstId, std::uint32_t seed, float originX) {
        std::vector<ColliderRecord> records = seededRecords(firstId, 800, seed, 0.0f);
        std::uint32_t random = seed;
        for (ColliderRecord &item : records) {
            const IRMath::vec3 min(
                originX + static_cast<float>(nextRandom(random) % 112u) * 0.25f,
                static_cast<float>(nextRandom(random) % 112u) * 0.25f,
                static_cast<float>(nextRandom(random) % 112u) * 0.25f
            );
            const float edge = 0.25f + static_cast<float>(nextRandom(random) % 16u) * 0.25f;
            item.box_ = ColliderBox{min, min + IRMath::vec3(edge)};
        }
        return records;
    };
    const std::vector<ColliderRecord> dropped = inChunk(1, 0x568Du, 0.0f);
    std::vector<ColliderRecord> kept = inChunk(1001, 0x568Eu, 64.0f);
    const std::vector<ColliderRecord> reused = inChunk(2001, 0x568Fu, 128.0f);

    ColliderGrid grid;
    for (const ColliderRecord &item : dropped) {
        grid.insertStatic(item);
    }
    for (const ColliderRecord &item : kept) {
        grid.insertStatic(item);
    }
    grid.build();
    const std::size_t partitions = grid.capacity().partitions_;

    grid.dropChunk(IRWorld::Chunk::pack(IRMath::ivec3(0)));
    for (const ColliderRecord &item : reused) {
        grid.insertStatic(item);
    }
    grid.build();
    EXPECT_EQ(grid.capacity().partitions_, partitions);
    kept.insert(kept.end(), reused.begin(), reused.end());

    std::vector<ColliderHit> hits;
    const auto expected = brutePairs(kept);
    ASSERT_FALSE(expected.empty());
    EXPECT_EQ(gridPairs(grid, kept, hits), expected);
    grid.query(
        ColliderHit{record(0, IRMath::vec3(-1.0f), IRMath::vec3(200.0f, 40.0f, 40.0f))},
        hits
    );
    EXPECT_EQ(hits.size(), kept.size());
}

TEST(ColliderGridTest, OccupancyBoundCoversEveryQuery) {
    using IRPrefab::Spatial::detail::ColliderGridOccupancy;
    constexpr std::uint32_t kWanted = 1u;
    constexpr std::uint32_t kUnwanted = 2u;
    std::uint32_t random = 0x7069u;
    ColliderGrid grid;
    std::vector<ColliderRecord> records = seededRecords(1, 3000, 0x7069u, 0.125f);
    // One box too large for a cell, and one more on each side of a chunk face.
    records.push_back(record(3001, IRMath::vec3(-20.0f), IRMath::vec3(20.0f)));
    records.push_back(record(3002, IRMath::vec3(31.0f), IRMath::vec3(32.0f)));
    records.push_back(record(3003, IRMath::vec3(32.0f), IRMath::vec3(33.0f)));
    for (std::size_t i = 0; i < records.size(); ++i) {
        records[i].flags_ = nextRandom(random) % 4u;
        if (i % 3u == 0u) {
            grid.insertMover(records[i], IRMath::vec3(static_cast<float>(i % 7u), 0.0f, -2.0f));
        } else {
            grid.insertStatic(records[i]);
        }
    }

    std::size_t hitQueries = 0;
    const auto expectBounds = [&](std::uint32_t required, std::uint32_t excluded) {
        std::vector<ColliderHit> hits;
        for (const ColliderRecord &item : records) {
            const IRMath::vec3 displacement(
                static_cast<float>(item.id_ % 9u) - 4.0f,
                static_cast<float>(item.id_ % 5u) - 2.0f,
                0.0f
            );
            const ColliderHit query{item, displacement};
            grid.query(query, hits, required, excluded);
            hitQueries += hits.empty() ? 0u : 1u;
            EXPECT_GE(ColliderGridOccupancy::hitBound(grid, query, required, excluded), hits.size())
                << item.id_;
        }
    };
    // Statics in the tail, then in sorted records, then with removals pending.
    expectBounds(0u, 0u);
    grid.build();
    expectBounds(0u, 0u);
    expectBounds(kWanted, kUnwanted);
    const ColliderGridRemoval removal{records[1].id_, records[1].box_};
    grid.removeStatics(std::span<const ColliderGridRemoval>(&removal, 1));
    expectBounds(0u, 0u);
    EXPECT_GT(hitQueries, records.size());
}

TEST(ColliderGridTest, OccupancyBoundReadsOnlyTheCellsOfTheQuery) {
    using IRPrefab::Spatial::detail::ColliderGridOccupancy;
    ColliderGrid grid;
    for (IREntity::EntityId id = 1; id <= 100; ++id) {
        // The same chunk as the query, and not one of its cells.
        grid.insertStatic(record(id, IRMath::vec3(20.5f), IRMath::vec3(21.0f)));
        grid.insertMover(
            record(id + 100, IRMath::vec3(12.5f), IRMath::vec3(13.0f)),
            IRMath::vec3(0.0f)
        );
    }
    grid.insertStatic(record(201, IRMath::vec3(1.0f), IRMath::vec3(2.0f)));
    grid.insertMover(record(202, IRMath::vec3(3.0f), IRMath::vec3(3.5f)), IRMath::vec3(0.0f));
    grid.build();

    const auto boundOf = [&grid](IRMath::vec3 min, IRMath::vec3 max) {
        return ColliderGridOccupancy::hitBound(grid, ColliderHit{record(300, min, max)}, 0u, 0u);
    };
    EXPECT_EQ(boundOf(IRMath::vec3(1.0f), IRMath::vec3(1.5f)), 2u);
    EXPECT_EQ(boundOf(IRMath::vec3(5.0f), IRMath::vec3(6.0f)), 0u);
    EXPECT_EQ(boundOf(IRMath::vec3(40.0f), IRMath::vec3(41.0f)), 0u);
}

} // namespace
