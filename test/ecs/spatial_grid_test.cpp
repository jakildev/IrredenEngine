#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/spatial/components/component_spatial_index.hpp>
#include <irreden/spatial/spatial_grid.hpp>
#include <irreden/spatial/spatial_query.hpp>
#include <irreden/spatial/systems/system_build_spatial_index.hpp>

#include "common/allocation_counter.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <random>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using IRPrefab::Spatial::SpatialGrid;
using IRPrefab::Spatial::SpatialHit;

template <typename Grid>
concept HasBothAssignmentSignatures = requires {
    static_cast<Grid & (Grid::*)(const Grid &)>(&Grid::operator=);
    static_cast<Grid & (Grid::*)(Grid &&) noexcept>(&Grid::operator=);
};
static_assert(HasBothAssignmentSignatures<SpatialGrid>);
// A noexcept copy would end the process when an allocation fails.
static_assert(!std::is_nothrow_copy_assignable_v<IRComponents::C_SpatialIndex>);

bool containsId(const std::vector<SpatialHit> &hits, IREntity::EntityId id) {
    return std::any_of(hits.begin(), hits.end(), [id](const SpatialHit &h) { return h.id_ == id; });
}

const SpatialHit *findId(const std::vector<SpatialHit> &hits, IREntity::EntityId id) {
    for (const SpatialHit &h : hits) {
        if (h.id_ == id) {
            return &h;
        }
    }
    return nullptr;
}

// ---- Pure SpatialGrid (no ECS) ------------------------------------------

TEST(SpatialGridTest, QueryRadiusReturnsOnlyInRange) {
    SpatialGrid grid{64.0f};
    grid.insert(1, IRMath::vec3(0.0f, 0.0f, 0.0f));
    grid.insert(2, IRMath::vec3(10.0f, 0.0f, 0.0f));   // inside r=20
    grid.insert(3, IRMath::vec3(100.0f, 0.0f, 0.0f));  // outside r=20

    std::vector<SpatialHit> hits;
    grid.queryRadius(IRMath::vec3(0.0f), 20.0f, hits);

    EXPECT_EQ(hits.size(), 2u);
    EXPECT_TRUE(containsId(hits, 1));
    EXPECT_TRUE(containsId(hits, 2));
    EXPECT_FALSE(containsId(hits, 3));
}

TEST(SpatialGridTest, QueryRadiusStopsAtCallerLimit) {
    SpatialGrid grid{10.0f};
    for (std::uint32_t i = 0; i < 5; ++i) {
        grid.insert(i, IRMath::vec3(static_cast<float>(i), 0.0f, 0.0f));
    }

    std::vector<SpatialHit> hits;
    hits.reserve(2);
    grid.queryRadius(IRMath::vec3(0.0f), 20.0f, hits, 2);

    EXPECT_EQ(hits.size(), 2u);
}

TEST(SpatialGridTest, QueryRadiusBoundaryIsInclusive) {
    SpatialGrid grid{64.0f};
    grid.insert(1, IRMath::vec3(5.0f, 0.0f, 0.0f));   // exactly at radius
    grid.insert(2, IRMath::vec3(5.001f, 0.0f, 0.0f)); // just past radius

    std::vector<SpatialHit> hits;
    grid.queryRadius(IRMath::vec3(0.0f), 5.0f, hits);

    EXPECT_TRUE(containsId(hits, 1)) << "distance == radius must be included";
    EXPECT_FALSE(containsId(hits, 2));
}

TEST(SpatialGridTest, QueryReturnsInlinePosition) {
    SpatialGrid grid{64.0f};
    const IRMath::vec3 expected(3.0f, -7.0f, 11.0f);
    grid.insert(42, expected);

    std::vector<SpatialHit> hits;
    grid.queryRadius(IRMath::vec3(0.0f), 100.0f, hits);

    const SpatialHit *hit = findId(hits, 42);
    ASSERT_NE(hit, nullptr);
    EXPECT_EQ(hit->pos_, expected) << "position must be returned inline, no foreign read needed";
}

TEST(SpatialGridTest, QueryAabbIsInclusive) {
    SpatialGrid grid{16.0f};
    grid.insert(1, IRMath::vec3(0.0f, 0.0f, 0.0f));
    grid.insert(2, IRMath::vec3(10.0f, 10.0f, 10.0f)); // on the boundary
    grid.insert(3, IRMath::vec3(11.0f, 0.0f, 0.0f));   // x outside

    std::vector<SpatialHit> hits;
    grid.queryAabb(IRMath::vec3(0.0f), IRMath::vec3(10.0f), hits);

    EXPECT_TRUE(containsId(hits, 1));
    EXPECT_TRUE(containsId(hits, 2));
    EXPECT_FALSE(containsId(hits, 3));
}

TEST(SpatialGridTest, NegativeCoordinatesAndMultiCellSpan) {
    // cellSize 8 → these three land in three different cells, two of them
    // negative; the query sphere spans all three.
    SpatialGrid grid{8.0f};
    grid.insert(1, IRMath::vec3(-20.0f, 0.0f, 0.0f));
    grid.insert(2, IRMath::vec3(0.0f, 0.0f, 0.0f));
    grid.insert(3, IRMath::vec3(20.0f, 0.0f, 0.0f));

    std::vector<SpatialHit> hits;
    grid.queryRadius(IRMath::vec3(0.0f), 25.0f, hits);
    EXPECT_EQ(hits.size(), 3u);
}

TEST(SpatialGridTest, ClearDropsStaleEntriesAcrossFrames) {
    SpatialGrid grid{64.0f};
    std::vector<SpatialHit> hits;

    grid.insert(1, IRMath::vec3(0.0f));
    grid.queryRadius(IRMath::vec3(0.0f), 10.0f, hits);
    EXPECT_EQ(hits.size(), 1u);

    // Next "frame": clear, insert a different entity. The stale entity 1
    // must NOT survive into this frame's query.
    grid.clear();
    grid.insert(2, IRMath::vec3(0.0f));
    grid.queryRadius(IRMath::vec3(0.0f), 10.0f, hits);
    EXPECT_EQ(hits.size(), 1u);
    EXPECT_TRUE(containsId(hits, 2));
    EXPECT_FALSE(containsId(hits, 1)) << "clear() must drop last frame's entries";
}

TEST(SpatialGridTest, OutVectorCapacityReusedAfterWarmup) {
    SpatialGrid grid{64.0f};
    for (IREntity::EntityId id = 1; id <= 8; ++id) {
        grid.insert(id, IRMath::vec3(static_cast<float>(id), 0.0f, 0.0f));
    }

    std::vector<SpatialHit> hits;
    grid.queryRadius(IRMath::vec3(0.0f), 100.0f, hits); // warm up out capacity
    const std::size_t warmCapacity = hits.capacity();
    ASSERT_GE(warmCapacity, 8u);

    // A second identical query into the same vector must not reallocate —
    // queryRadius clears (keeping capacity) and re-fills.
    grid.queryRadius(IRMath::vec3(0.0f), 100.0f, hits);
    EXPECT_EQ(hits.size(), 8u);
    EXPECT_EQ(hits.capacity(), warmCapacity) << "reused out vector must not reallocate";
}

TEST(SpatialGridTest, ZeroOrNegativeRadiusReturnsEmpty) {
    SpatialGrid grid{64.0f};
    grid.insert(1, IRMath::vec3(0.0f));

    std::vector<SpatialHit> hits;
    grid.queryRadius(IRMath::vec3(0.0f), 0.0f, hits);
    EXPECT_TRUE(hits.empty());
    grid.queryRadius(IRMath::vec3(0.0f), -5.0f, hits);
    EXPECT_TRUE(hits.empty());
}

bool anyHit(const SpatialHit &) {
    return true;
}

void expectSameHits(
    const std::vector<SpatialHit> &actual, const std::vector<SpatialHit> &expected
) {
    ASSERT_EQ(actual.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        ASSERT_EQ(actual[i].id_, expected[i].id_) << "hit " << i;
        ASSERT_EQ(actual[i].pos_, expected[i].pos_) << "hit " << i;
    }
}

// The hits `accepts` keeps from `inserted`, in the order a query returns them:
// cells by z, then y, then x, and insertion order within a cell.
template <typename Accepts>
std::vector<SpatialHit>
scanInCellOrder(const std::vector<SpatialHit> &inserted, float cellSize, Accepts accepts) {
    std::vector<SpatialHit> expected;
    std::copy_if(inserted.begin(), inserted.end(), std::back_inserter(expected), accepts);
    const auto cellRank = [cellSize](const SpatialHit &hit) {
        return std::tuple(
            IRMath::floor(hit.pos_.z / cellSize),
            IRMath::floor(hit.pos_.y / cellSize),
            IRMath::floor(hit.pos_.x / cellSize)
        );
    };
    std::stable_sort(
        expected.begin(),
        expected.end(),
        [&](const SpatialHit &left, const SpatialHit &right) {
            return cellRank(left) < cellRank(right);
        }
    );
    return expected;
}

TEST(SpatialGridTest, UnreservedGridKeepsEveryHitWhileGrowing) {
    constexpr float kCellSize = 16.0f;
    SpatialGrid grid{kCellSize};
    std::vector<SpatialHit> hits{SpatialHit{99, IRMath::vec3(1.0f)}};
    grid.queryRadius(IRMath::vec3(0.0f), 50.0f, hits);
    EXPECT_TRUE(hits.empty());
    grid.queryAabb(IRMath::vec3(-50.0f), IRMath::vec3(50.0f), hits);
    EXPECT_TRUE(hits.empty());
    grid.clear();

    // Alternates one crowded cell with fresh cells so both grow while live.
    std::vector<SpatialHit> inserted;
    for (int i = 0; i < 300; ++i) {
        const IRMath::vec3 pos =
            i % 2 == 0 ? IRMath::vec3(static_cast<float>(i) * 0.05f, 1.0f, 1.0f)
                       : IRMath::vec3(static_cast<float>(i - 150) * kCellSize, -20.0f, 0.0f);
        inserted.push_back(SpatialHit{static_cast<IREntity::EntityId>(i + 1), pos});
        grid.insert(inserted.back().id_, pos);
        grid.queryAabb(
            IRMath::vec3(-3000.0f, -40.0f, 0.0f),
            IRMath::vec3(3000.0f, 20.0f, 2.0f),
            hits
        );
        ASSERT_NO_FATAL_FAILURE(expectSameHits(hits, scanInCellOrder(inserted, kCellSize, anyHit)));
    }
}

TEST(SpatialGridTest, LongTravelNeverAllocatesAfterTheFirstFrame) {
    constexpr int kPopulation = 512;
    constexpr float kCellSize = 64.0f;
    SpatialGrid grid{kCellSize};
    std::vector<SpatialHit> hits;
    std::size_t travelAllocations = 0;
    // Every frame moves the whole lattice past the cells of the frame before.
    for (int frame = 0; frame < 1200; ++frame) {
        const IRTest::AllocationCounter counter;
        grid.clear();
        grid.reserve(kPopulation);
        for (int i = 0; i < kPopulation; ++i) {
            const IRMath::ivec3 cell(i % 8 + frame * 8, (i / 8) % 8, i / 64);
            grid.insert(static_cast<IREntity::EntityId>(i + 1), IRMath::vec3(cell) * kCellSize);
        }
        if (frame > 0) {
            travelAllocations += counter.allocations();
        }
    }
    EXPECT_EQ(travelAllocations, 0u);

    const IRMath::vec3 lastOrigin(1199.0f * 8.0f * kCellSize, 0.0f, 0.0f);
    grid.queryRadius(lastOrigin, 900.0f, hits);
    EXPECT_EQ(hits.size(), static_cast<std::size_t>(kPopulation));
}

TEST(SpatialGridTest, ReserveKeepsLiveHitsAndCoversInsertsAfterClear) {
    constexpr float kCellSize = 16.0f;
    SpatialGrid grid{kCellSize};
    std::vector<SpatialHit> inserted;
    for (int i = 0; i < 60; ++i) {
        const IRMath::vec3 pos(static_cast<float>(i % 7) * 11.0f - 30.0f, 0.0f, 0.0f);
        inserted.push_back(SpatialHit{static_cast<IREntity::EntityId>(i + 1), pos});
        grid.insert(inserted.back().id_, pos);
    }

    for (const int population : {1000, 3000}) {
        grid.reserve(static_cast<std::size_t>(population));
        std::vector<SpatialHit> hits;
        grid.queryRadius(IRMath::vec3(0.0f), 1000.0f, hits);
        ASSERT_NO_FATAL_FAILURE(expectSameHits(hits, scanInCellOrder(inserted, kCellSize, anyHit)));

        grid.clear();
        inserted.clear();
        for (int i = 0; i < population; ++i) {
            const IRMath::ivec3 cell(i % 20 - 10, (i / 20) % 20 - 10, i / 400);
            inserted.push_back(
                SpatialHit{static_cast<IREntity::EntityId>(i + 1), IRMath::vec3(cell) * kCellSize}
            );
        }
        const IRTest::AllocationCounter counter;
        for (const SpatialHit &hit : inserted) {
            grid.insert(hit.id_, hit.pos_);
        }
        EXPECT_EQ(counter.allocations(), 0u) << population << " fresh cells";
    }
}

// Every way of splitting a population between crowded cells fits one reserve.
TEST(SpatialGridTest, ReserveCoversAnyDistribution) {
    constexpr int kPopulation = 600;
    SpatialGrid grid{16.0f};
    grid.reserve(kPopulation);
    for (int perCell = 1; perCell <= kPopulation; ++perCell) {
        grid.clear();
        const IRTest::AllocationCounter counter;
        for (int i = 0; i < kPopulation; ++i) {
            const int cell = i / perCell;
            grid.insert(
                static_cast<IREntity::EntityId>(i + 1),
                IRMath::vec3(IRMath::ivec3(cell % 25, cell / 25, perCell)) * 16.0f
            );
        }
        ASSERT_EQ(counter.allocations(), 0u) << perCell << " entities per cell";
    }
}

TEST(SpatialGridTest, QueriesMatchBruteForceAcrossRebuilds) {
    struct Frame {
        int population_;
        float span_;
        bool reserves_;
    };
    constexpr float kCellSize = 16.0f;
    SpatialGrid grid{kCellSize};
    std::mt19937 rng(7063u);
    const auto coordinate = [&rng](float span) {
        return (static_cast<float>(rng() >> 8u) / 16777216.0f - 0.5f) * span;
    };
    const auto point = [&coordinate](float span) {
        const float x = coordinate(span);
        const float y = coordinate(span);
        return IRMath::vec3(x, y, coordinate(span));
    };

    // Movement, growth, shrinkage, an empty frame, and one crowded cell.
    const Frame frames[] = {
        {64, 200.0f, true},
        {64, 300.0f, true},
        {900, 200.0f, false},
        {40, 100.0f, true},
        {0, 100.0f, true},
        {1500, 160.0f, true},
        {500, 12.0f, false},
    };
    std::vector<SpatialHit> hits;
    std::vector<SpatialHit> capped;
    for (const Frame &frame : frames) {
        SCOPED_TRACE(testing::Message() << frame.population_ << " over " << frame.span_);
        grid.clear();
        if (frame.reserves_) {
            grid.reserve(static_cast<std::size_t>(frame.population_));
        }
        std::vector<SpatialHit> inserted;
        for (int i = 0; i < frame.population_; ++i) {
            inserted.push_back(
                SpatialHit{static_cast<IREntity::EntityId>(rng()), point(frame.span_)}
            );
            grid.insert(inserted.back().id_, inserted.back().pos_);
        }
        for (const float radius : {2.5f, 16.0f, 47.0f, 400.0f}) {
            for (int query = 0; query < 12; ++query) {
                const IRMath::vec3 center = point(frame.span_ * 1.2f);
                const std::vector<SpatialHit> inSphere =
                    scanInCellOrder(inserted, kCellSize, [&](const SpatialHit &hit) {
                        const IRMath::vec3 delta = hit.pos_ - center;
                        return IRMath::dot(delta, delta) <= radius * radius;
                    });
                grid.queryRadius(center, radius, hits);
                ASSERT_NO_FATAL_FAILURE(expectSameHits(hits, inSphere));

                const std::size_t cap = inSphere.size() / 2 + 1;
                grid.queryRadius(center, radius, capped, cap);
                hits.resize(IRMath::min(cap, hits.size()));
                ASSERT_NO_FATAL_FAILURE(expectSameHits(capped, hits));

                const IRMath::vec3 lo = center - IRMath::vec3(radius, radius * 0.5f, radius);
                const IRMath::vec3 hi = center + IRMath::vec3(radius * 0.25f, radius, radius);
                grid.queryAabb(lo, hi, hits);
                ASSERT_NO_FATAL_FAILURE(expectSameHits(
                    hits,
                    scanInCellOrder(inserted, kCellSize, [&](const SpatialHit &hit) {
                        return hit.pos_.x >= lo.x && hit.pos_.x <= hi.x && hit.pos_.y >= lo.y &&
                               hit.pos_.y <= hi.y && hit.pos_.z >= lo.z && hit.pos_.z <= hi.z;
                    })
                ));
            }
        }
    }
}

TEST(SpatialGridTest, AssignedGridsAreIndependentAndReusable) {
    SpatialGrid source{16.0f};
    for (IREntity::EntityId id = 1; id <= 40; ++id) {
        source.insert(id, IRMath::vec3(static_cast<float>(id), 0.0f, 0.0f));
    }
    std::vector<SpatialHit> hits;

    SpatialGrid copy;
    copy.insert(99, IRMath::vec3(0.0f));
    copy = source;
    source.clear();
    source.insert(50, IRMath::vec3(0.0f));
    copy.queryRadius(IRMath::vec3(0.0f), 100.0f, hits);
    EXPECT_EQ(hits.size(), 40u);
    EXPECT_FALSE(containsId(hits, 99));
    EXPECT_FALSE(containsId(hits, 50));

    SpatialGrid moved;
    moved = std::move(copy);
    moved.insert(41, IRMath::vec3(41.0f, 0.0f, 0.0f));
    moved.queryRadius(IRMath::vec3(0.0f), 100.0f, hits);
    EXPECT_EQ(hits.size(), 41u);

    copy = SpatialGrid{8.0f};
    copy.queryRadius(IRMath::vec3(0.0f), 100.0f, hits);
    EXPECT_TRUE(hits.empty());
    copy.insert(7, IRMath::vec3(-3.0f, 0.0f, 0.0f));
    copy.queryRadius(IRMath::vec3(0.0f), 100.0f, hits);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits.front().id_, 7u);
}

TEST(SpatialGridTest, CopyKeepsTheReservation) {
    constexpr int kPopulation = 1000;
    SpatialGrid source{16.0f};
    source.reserve(kPopulation);
    source.insert(1, IRMath::vec3(0.0f));

    SpatialGrid constructed{source};
    SpatialGrid assigned;
    assigned = source;
    for (SpatialGrid *grid : {&source, &constructed, &assigned}) {
        grid->clear();
        const IRTest::AllocationCounter counter;
        for (int i = 0; i < kPopulation; ++i) {
            grid->insert(
                static_cast<IREntity::EntityId>(i + 1),
                IRMath::vec3(IRMath::ivec3(i % 20, i / 20, 0)) * 16.0f
            );
        }
        EXPECT_EQ(counter.allocations(), 0u);
    }
}

TEST(SpatialGridTest, MovedFromGridIsEmptyAndReusesItsStorageFromTheStart) {
    constexpr int kPopulation = 1000;
    const IRMath::vec3 origin(0.0f);
    const IRMath::vec3 far(500.0f, 0.0f, 0.0f);
    const IRMath::vec3 farther(1000.0f, 0.0f, 0.0f);
    std::vector<SpatialHit> hits;
    const auto expectOnly = [&](const SpatialGrid &grid, IRMath::vec3 pos, IREntity::EntityId id) {
        grid.queryRadius(pos, 100.0f, hits);
        ASSERT_EQ(hits.size(), 1u);
        EXPECT_EQ(hits.front().id_, id);
    };
    const auto moveByConstruction = [](SpatialGrid &source) {
        return SpatialGrid{std::move(source)};
    };
    const auto moveByAssignment = [&](SpatialGrid &source) {
        SpatialGrid moved;
        moved.insert(99, origin);
        moved = std::move(source);
        return moved;
    };

    const auto expectSourceReusable = [&](const auto &moveOut) {
        SpatialGrid source{16.0f};
        source.reserve(kPopulation);
        source.insert(1, origin);
        source.insert(50, far);
        SpatialGrid moved = moveOut(source);
        // Overwrites a bucket that came with the move unless the arena cursor
        // came too.
        moved.insert(51, farther);
        expectOnly(moved, origin, 1);
        expectOnly(moved, far, 50);
        expectOnly(moved, farther, 51);
        source.queryRadius(origin, 100.0f, hits);
        EXPECT_TRUE(hits.empty());

        // Each round reserves exactly one hit, so an arena cursor left over
        // from the last round would make the insert allocate.
        for (IREntity::EntityId id = 2; id <= 20; ++id) {
            source.reserve(1);
            const IRTest::AllocationCounter counter;
            source.insert(id, origin);
            EXPECT_EQ(counter.allocations(), 0u) << "round " << id;
            expectOnly(moveOut(source), origin, id);
        }

        expectOnly(moved, origin, 1);
        moved.clear();
        const IRTest::AllocationCounter counter;
        for (int i = 0; i < kPopulation; ++i) {
            moved.insert(
                static_cast<IREntity::EntityId>(i + 1),
                IRMath::vec3(IRMath::ivec3(i % 20, i / 20, 0)) * 16.0f
            );
        }
        EXPECT_EQ(counter.allocations(), 0u);
    };
    {
        SCOPED_TRACE("move construction");
        expectSourceReusable(moveByConstruction);
    }
    {
        SCOPED_TRACE("move assignment");
        expectSourceReusable(moveByAssignment);
    }
}

TEST(SpatialGridTest, SelfAssignmentKeepsLiveHits) {
    SpatialGrid grid{16.0f};
    grid.insert(1, IRMath::vec3(0.0f));
    SpatialGrid &alias = grid;
    std::vector<SpatialHit> hits;

    grid = alias;
    grid.queryRadius(IRMath::vec3(0.0f), 10.0f, hits);
    EXPECT_EQ(hits.size(), 1u);

    grid = std::move(alias);
    grid.queryRadius(IRMath::vec3(0.0f), 10.0f, hits);
    EXPECT_EQ(hits.size(), 1u);
}

// Runs `operation` with `allowed` allocations. Returns whether it finished.
template <typename Operation> bool finishesWithin(std::size_t allowed, Operation operation) {
    const IRTest::AllocationLimit limit(allowed);
    try {
        operation();
        return true;
    } catch (...) {
        if (!limit.refused()) {
            throw;
        }
        return false;
    }
}

TEST(SpatialGridTest, FailedReserveKeepsLiveHitsAndCanBeRetried) {
    constexpr float kCellSize = 16.0f;
    constexpr int kPopulation = 1000;
    SpatialGrid source{kCellSize};
    std::vector<SpatialHit> inserted;
    for (int i = 0; i < 60; ++i) {
        const IRMath::vec3 pos(static_cast<float>(i % 7) * 11.0f - 30.0f, 0.0f, 0.0f);
        inserted.push_back(SpatialHit{static_cast<IREntity::EntityId>(i + 1), pos});
        source.insert(inserted.back().id_, pos);
    }
    const std::vector<SpatialHit> expected = scanInCellOrder(inserted, kCellSize, anyHit);
    std::vector<SpatialHit> hits;

    // Fails each of the three allocations in turn: the hit arena, the cell
    // table and the touched-slot list. A fresh copy each time, because storage
    // that grew before the failure stays grown.
    for (std::size_t allowed = 0; allowed < 3; ++allowed) {
        SCOPED_TRACE(testing::Message() << allowed << " allocations allowed");
        SpatialGrid grid{source};
        EXPECT_FALSE(finishesWithin(allowed, [&] { grid.reserve(kPopulation); }));
        grid.queryAabb(IRMath::vec3(-50.0f), IRMath::vec3(50.0f), hits);
        ASSERT_NO_FATAL_FAILURE(expectSameHits(hits, expected));

        grid.reserve(kPopulation);
        grid.queryAabb(IRMath::vec3(-50.0f), IRMath::vec3(50.0f), hits);
        ASSERT_NO_FATAL_FAILURE(expectSameHits(hits, expected));

        grid.clear();
        const IRTest::AllocationCounter counter;
        for (int i = 0; i < kPopulation; ++i) {
            grid.insert(
                static_cast<IREntity::EntityId>(i + 1),
                IRMath::vec3(IRMath::ivec3(i % 20, i / 20, 0)) * kCellSize
            );
        }
        EXPECT_EQ(counter.allocations(), 0u);
    }
    SpatialGrid grid{source};
    EXPECT_TRUE(finishesWithin(3, [&] { grid.reserve(kPopulation); }));
}

TEST(SpatialGridTest, FailedInsertKeepsLiveHitsAndCanBeRetried) {
    constexpr float kCellSize = 16.0f;
    SpatialGrid grid{kCellSize};
    std::vector<SpatialHit> inserted;
    std::vector<SpatialHit> hits;
    const auto expectHitsKept = [&] {
        grid.queryAabb(
            IRMath::vec3(-2000.0f, 0.0f, 0.0f),
            IRMath::vec3(2000.0f, 15.0f, 15.0f),
            hits
        );
        expectSameHits(hits, scanInCellOrder(inserted, kCellSize, anyHit));
    };
    int failures = 0;
    // Alternates the cell at the origin with fresh cells so both grow.
    for (int i = 0; i < 80; ++i) {
        const SpatialHit hit{
            static_cast<IREntity::EntityId>(i + 1),
            i % 2 == 0 ? IRMath::vec3(1.0f)
                       : IRMath::vec3(static_cast<float>(i - 40) * kCellSize, 0.0f, 0.0f)
        };
        std::size_t allowed = 0;
        while (!finishesWithin(allowed, [&] { grid.insert(hit.id_, hit.pos_); })) {
            ASSERT_NO_FATAL_FAILURE(expectHitsKept());
            ++failures;
            ++allowed;
        }
        inserted.push_back(hit);
        ASSERT_NO_FATAL_FAILURE(expectHitsKept());
    }
    EXPECT_GT(failures, 0);
}

// A reservation of three covers three inserts, and the fourth cell's bucket has
// to grow the arena. Failing that growth first must not raise what it costs.
TEST(SpatialGridTest, FailedInsertIntoACopyUsesNoStorage) {
    constexpr float kCellSize = 16.0f;
    SpatialGrid source{kCellSize};
    source.reserve(3);
    source.insert(1, IRMath::vec3(0.0f));
    SpatialGrid copy{source};
    const auto insertInto = [&copy](int cell) {
        copy.insert(
            static_cast<IREntity::EntityId>(cell + 1),
            IRMath::vec3(static_cast<float>(cell) * kCellSize, 0.0f, 0.0f)
        );
    };
    EXPECT_TRUE(finishesWithin(0, [&] { insertInto(1); }));
    EXPECT_TRUE(finishesWithin(0, [&] { insertInto(2); }));
    for (int attempt = 0; attempt < 10; ++attempt) {
        ASSERT_FALSE(finishesWithin(0, [&] { insertInto(3); }));
    }
    EXPECT_TRUE(finishesWithin(1, [&] { insertInto(3); }));
    // The arena doubled from 12 to 24 hits, which leaves room for two buckets.
    // The fifth cell outgrows the table, which takes two allocations.
    EXPECT_TRUE(finishesWithin(2, [&] { insertInto(4); }));
    EXPECT_TRUE(finishesWithin(0, [&] { insertInto(5); }));

    std::vector<SpatialHit> hits;
    copy.queryRadius(IRMath::vec3(0.0f), 200.0f, hits);
    EXPECT_EQ(hits.size(), 6u);
}

TEST(SpatialGridTest, FailedAssignmentKeepsLiveHitsAndCanBeRetried) {
    SpatialGrid source{8.0f};
    for (IREntity::EntityId id = 1; id <= 200; ++id) {
        source.insert(id, IRMath::vec3(static_cast<float>(id) * 8.0f, 0.0f, 0.0f));
    }
    SpatialGrid grid{16.0f};
    grid.insert(500, IRMath::vec3(1.0f));
    grid.insert(501, IRMath::vec3(40.0f, 0.0f, 0.0f));
    std::vector<SpatialHit> hits;

    std::size_t allowed = 0;
    while (!finishesWithin(allowed, [&] { grid = source; })) {
        grid.queryRadius(IRMath::vec3(0.0f), 2000.0f, hits);
        ASSERT_EQ(hits.size(), 2u) << allowed << " allocations allowed";
        EXPECT_EQ(hits.front().id_, 500u);
        EXPECT_EQ(hits.back().id_, 501u);
        ++allowed;
    }
    EXPECT_GT(allowed, 0u);
    grid.queryRadius(IRMath::vec3(0.0f), 2000.0f, hits);
    EXPECT_EQ(hits.size(), 200u);
}

TEST(SpatialGridTest, FailedCopyAssignmentOfTheComponentReachesTheCaller) {
    IRComponents::C_SpatialIndex source;
    source.grid_.reserve(1000);
    source.grid_.insert(1, IRMath::vec3(0.0f));
    IRComponents::C_SpatialIndex destination;
    const IRMath::vec3 liveHit(5.0f, 0.0f, 0.0f);
    destination.grid_.insert(2, liveHit);
    std::vector<SpatialHit> hits;

    EXPECT_FALSE(finishesWithin(0, [&] { destination = source; }));
    destination.grid_.queryRadius(liveHit, 1.0f, hits);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits.front().id_, 2u);

    destination = source;
    destination.grid_.queryRadius(IRMath::vec3(0.0f), 10.0f, hits);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits.front().id_, 1u);
}

TEST(SpatialGridTest, OversizedReserveIsRejectedAndKeepsLiveHits) {
    SpatialGrid grid{16.0f};
    grid.insert(1, IRMath::vec3(1.0f));
    std::vector<SpatialHit> hits;
    // The first two wrap a 64-bit size product to zero or to a small value.
    for (const std::size_t entityCount :
         {std::size_t{1} << 63u, (std::size_t{1} << 62u) + 1, ~std::size_t{0}}) {
        EXPECT_THROW(grid.reserve(entityCount), std::length_error) << entityCount;
        grid.queryRadius(IRMath::vec3(0.0f), 10.0f, hits);
        ASSERT_EQ(hits.size(), 1u);
        EXPECT_EQ(hits.front().id_, 1u);
    }
    grid.reserve(100);
    grid.insert(2, IRMath::vec3(2.0f));
    grid.queryRadius(IRMath::vec3(0.0f), 10.0f, hits);
    EXPECT_EQ(hits.size(), 2u);
}

// ---- BUILD_SPATIAL_INDEX system + IRPrefab::Spatial query surface --------

// Puts tagged entities in a second archetype.
struct C_SpatialGridTestMarker {
    int value_ = 0;
};

class SpatialIndexSystemTest : public testing::Test {
  protected:
    SpatialIndexSystemTest()
        : m_entity_manager{}
        , m_system_manager{} {}

    IREntity::EntityId makeQueryable(IRMath::vec3 pos) {
        return IREntity::createEntity(
            IRComponents::C_WorldTransform(pos, IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f), IRMath::vec3(1.0f)),
            IRComponents::C_SpatialQueryable{}
        );
    }

    IREntity::EntityId makeUnqueryable(IRMath::vec3 pos) {
        return IREntity::createEntity(
            IRComponents::C_WorldTransform(pos, IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f), IRMath::vec3(1.0f))
        );
    }

    void runBuild() {
        IRSystem::SystemId sysId = IRSystem::createSystem<IRSystem::BUILD_SPATIAL_INDEX>();
        m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysId});
        m_system_manager.executePipeline(IRTime::Events::UPDATE);
    }

    // One frame of the system's own hooks with row `i` at `position(i)`.
    // Returns what the per-entity ticks allocated.
    template <typename Position>
    std::size_t countTickAllocations(
        IRSystem::System<IRSystem::BUILD_SPATIAL_INDEX> &system,
        const std::vector<IREntity::EntityId> &entities,
        Position position
    ) {
        std::vector<IRComponents::C_WorldTransform> transforms;
        for (std::size_t i = 0; i < entities.size(); ++i) {
            auto &transform = IREntity::getComponent<IRComponents::C_WorldTransform>(entities[i]);
            transform.translation_ = position(static_cast<int>(i));
            transforms.push_back(transform);
        }
        system.beginTick();
        const IRComponents::C_SpatialQueryable tag{};
        const IRTest::AllocationCounter counter;
        for (std::size_t i = 0; i < entities.size(); ++i) {
            system.tick(entities[i], transforms[i], tag);
        }
        const std::size_t allocations = counter.allocations();

        std::vector<SpatialHit> hits;
        IRPrefab::Spatial::queryRadius(position(0), 1500.0f, hits);
        EXPECT_EQ(hits.size(), entities.size());
        return allocations;
    }

    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

TEST_F(SpatialIndexSystemTest, PerEntityBuildNeverAllocates) {
    std::vector<IREntity::EntityId> entities;
    for (int i = 0; i < 512; ++i) {
        entities.push_back(makeQueryable(IRMath::vec3(0.0f)));
    }
    for (int i = 0; i < 16; ++i) {
        entities.push_back(
            IREntity::createEntity(
                IRComponents::C_WorldTransform{},
                IRComponents::C_SpatialQueryable{},
                C_SpatialGridTestMarker{i}
            )
        );
    }
    const auto lattice = [](int i) {
        return IRMath::vec3(
                   static_cast<float>(i % 8),
                   static_cast<float>((i / 8) % 8),
                   static_cast<float>(i / 64)
               ) *
               64.0f;
    };
    IRSystem::System<IRSystem::BUILD_SPATIAL_INDEX> system;

    EXPECT_EQ(countTickAllocations(system, entities, lattice), 0u) << "first build";
    EXPECT_EQ(countTickAllocations(system, entities, lattice), 0u) << "identical repeat";
    const auto oneMoved = [&](int i) { return i == 5 ? IRMath::vec3(-640.0f) : lattice(i); };
    EXPECT_EQ(countTickAllocations(system, entities, oneMoved), 0u) << "one entity to a new cell";
    const auto allMoved = [&](int i) { return lattice(i) + IRMath::vec3(6400.0f, 0.0f, 0.0f); };
    EXPECT_EQ(countTickAllocations(system, entities, allMoved), 0u) << "all to new cells";
    const auto oneCell = [&](int) { return lattice(0); };
    EXPECT_EQ(countTickAllocations(system, entities, oneCell), 0u) << "all in one cell";
    const auto otherCell = [&](int) { return IRMath::vec3(-6400.0f); };
    EXPECT_EQ(countTickAllocations(system, entities, otherCell), 0u) << "all in another cell";

    for (int i = 0; i < 700; ++i) {
        entities.push_back(makeQueryable(IRMath::vec3(0.0f)));
    }
    EXPECT_EQ(countTickAllocations(system, entities, lattice), 0u) << "after a spawn";
}

TEST_F(SpatialIndexSystemTest, IndexesQueryableEntitiesWithInlinePosition) {
    const IRMath::vec3 nearPos(5.0f, 0.0f, 0.0f);
    IREntity::EntityId near = makeQueryable(nearPos);
    IREntity::EntityId far = makeQueryable(IRMath::vec3(500.0f, 0.0f, 0.0f));

    runBuild();

    std::vector<SpatialHit> hits;
    IRPrefab::Spatial::queryRadius(IRMath::vec3(0.0f), 50.0f, hits);

    EXPECT_TRUE(containsId(hits, near));
    EXPECT_FALSE(containsId(hits, far));
    const SpatialHit *hit = findId(hits, near);
    ASSERT_NE(hit, nullptr);
    EXPECT_EQ(hit->pos_, nearPos);
}

TEST_F(SpatialIndexSystemTest, UntaggedEntitiesAreNotIndexed) {
    IREntity::EntityId tagged = makeQueryable(IRMath::vec3(5.0f, 0.0f, 0.0f));
    IREntity::EntityId untagged = makeUnqueryable(IRMath::vec3(6.0f, 0.0f, 0.0f));

    runBuild();

    std::vector<SpatialHit> hits;
    IRPrefab::Spatial::queryRadius(IRMath::vec3(0.0f), 50.0f, hits);

    EXPECT_TRUE(containsId(hits, tagged));
    EXPECT_FALSE(containsId(hits, untagged)) << "entity without C_SpatialQueryable must not be indexed";
}

TEST_F(SpatialIndexSystemTest, RebuildReflectsCurrentFrameOnly) {
    IREntity::EntityId a = makeQueryable(IRMath::vec3(5.0f, 0.0f, 0.0f));
    runBuild();

    std::vector<SpatialHit> hits;
    IRPrefab::Spatial::queryRadius(IRMath::vec3(0.0f), 50.0f, hits);
    EXPECT_TRUE(containsId(hits, a));

    // Move the entity far away and rebuild. The index is cleared and rebuilt
    // each frame, so the stale position must NOT linger: a is gone from the
    // origin query and present at its new location.
    IREntity::getComponent<IRComponents::C_WorldTransform>(a).translation_ =
        IRMath::vec3(500.0f, 0.0f, 0.0f);
    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    IRPrefab::Spatial::queryRadius(IRMath::vec3(0.0f), 50.0f, hits);
    EXPECT_FALSE(containsId(hits, a)) << "stale frame-1 position must not survive the rebuild";
    IRPrefab::Spatial::queryRadius(IRMath::vec3(500.0f, 0.0f, 0.0f), 50.0f, hits);
    EXPECT_TRUE(containsId(hits, a)) << "rebuild must index the current position";
}

TEST_F(SpatialIndexSystemTest, QueryBeforeBuildReturnsEmpty) {
    makeQueryable(IRMath::vec3(5.0f, 0.0f, 0.0f));
    // No build run: the singleton was never created.
    std::vector<SpatialHit> hits;
    hits.push_back(SpatialHit{99, IRMath::vec3(1.0f)}); // pre-seed to prove it clears
    IRPrefab::Spatial::queryRadius(IRMath::vec3(0.0f), 50.0f, hits);
    EXPECT_TRUE(hits.empty()) << "querying an unbuilt index clears out and returns empty";
}

} // namespace
