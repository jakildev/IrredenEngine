// The pose writers' cull gate (`irreden/voxel/set_cull_gate.hpp`),
// driven frame by frame: one UPDATE_VOXEL_SET_CHILDREN tick (and, for GRID
// sets, one REBUILD_GRID_VOXELS tick) against a fixed gate viewport, then the
// render-side `rebuildChunkBounds` at a cardinal pose or under continuous yaw.
// The destination-bound suite checks that the bound the gate re-admits a set
// with contains every global either writer produces.
//
// Headless: the pool lives on a bare canvas entity, each set targets it
// explicitly, and the test sets the systems' gate members directly instead of
// reading the render cull viewport.

#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/voxel/set_cull_gate.hpp>
#include <irreden/voxel/systems/system_rebuild_grid_voxels.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <memory>
#include <vector>

namespace {

using IRComponents::C_RotationMode;
using IRComponents::C_Voxel;
using IRComponents::C_VoxelPool;
using IRComponents::C_VoxelSetNew;
using IRComponents::C_WorldTransform;
using IRComponents::EntityAnchor;
using IRMath::CardinalIndex;
using IRMath::IsoBounds2D;
using IRMath::ivec3;
using IRMath::vec2;
using IRMath::vec3;
using Rebuild = IRSystem::System<IRSystem::REBUILD_GRID_VOXELS>;
using Update = IRSystem::System<IRSystem::UPDATE_VOXEL_SET_CHILDREN>;

constexpr int kChunk = IRRender::kVoxelChunkSize;
constexpr int kPlateSide = 16;
static_assert(kPlateSide * kPlateSide == kChunk, "one plate fills exactly one pool chunk");
constexpr float kYaw = 0.6f;

struct Pose {
    bool yawed_ = false;
    float yaw_ = 0.0f;
};

constexpr Pose kCardinal{false, 0.0f};
constexpr Pose kYawed{true, kYaw};

// The gate viewport over a world box, margined so the yaw branch's half-cell
// shift and a plate's extent stay inside it.
IsoBounds2D viewportOver(vec3 worldMin, vec3 worldMax, const Pose &pose) {
    const IsoBounds2D iso = IRMath::isoAABBOfWorldAABBUnderYaw(worldMin, worldMax, pose.yaw_);
    return IsoBounds2D{iso.min_ - vec2(4.0f), iso.max_ + vec2(4.0f)};
}

const vec3 kInside(0.0f, 0.0f, 0.0f);
const vec3 kInsideFar(20.0f, -10.0f, 0.0f);
const vec3 kOutside(600.0f, -600.0f, 0.0f);
const vec3 kOutsideFar(-600.0f, 600.0f, 0.0f);

IsoBounds2D gateViewport(const Pose &pose) {
    return viewportOver(
        IRMath::min(kInside, kInsideFar),
        IRMath::max(kInside, kInsideFar) + vec3(kPlateSide, kPlateSide, 1),
        pose
    );
}

IRMath::vec4 quatAboutAxis(vec3 axis, float radians) {
    const vec3 unit = IRMath::normalize(axis);
    return IRMath::vec4(unit * IRMath::sin(radians * 0.5f), IRMath::cos(radians * 0.5f));
}

const IRMath::vec4 kGridRotation = quatAboutAxis(vec3(0.3f, 0.5f, 1.0f), 0.7f);
const vec3 kGridInside(10.0f, 6.0f, 2.0f);

bool contains(const IRComponents::ChunkWorldBounds &bounds, vec3 cell) {
    constexpr float kEps = 1e-4f;
    for (int axis = 0; axis < 3; ++axis) {
        if (cell[axis] < bounds.worldMin_[axis] - kEps ||
            cell[axis] > bounds.worldMax_[axis] + kEps) {
            return false;
        }
    }
    return true;
}

class VoxelUpdateCullGateTest : public ::testing::Test {
  protected:
    IREntity::EntityManager m_entities;
    Update m_update;
    Rebuild m_rebuild;
    IREntity::EntityId m_canvas = IREntity::createEntity(C_VoxelPool{ivec3(16, 16, 16)});
    std::vector<IREntity::EntityId> m_sets;
    std::vector<vec3> m_translations;
    std::vector<IRMath::vec4> m_rotations;
    std::vector<bool> m_grid;

    C_VoxelPool &pool() {
        return IREntity::getComponent<C_VoxelPool>(m_canvas);
    }

    C_VoxelSetNew &set(std::size_t index) {
        return IREntity::getComponent<C_VoxelSetNew>(m_sets[index]);
    }

    std::size_t makeSet(vec3 translation) {
        const IREntity::EntityId entity = IREntity::createEntity(
            C_VoxelSetNew{
                ivec3(kPlateSide, kPlateSide, 1),
                IRMath::Color{200, 120, 60, 255},
                EntityAnchor::CORNER,
                m_canvas
            }
        );
        const std::size_t index = track(entity, translation);
        const C_VoxelSetNew &created = set(index);
        EXPECT_EQ(created.voxelStartIdx_ % kChunk, 0u);
        EXPECT_EQ(created.allocatedVoxels_, kChunk);
        return index;
    }

    std::size_t track(
        IREntity::EntityId entity,
        vec3 translation,
        IRMath::vec4 rotation = IRMath::vec4(0, 0, 0, 1),
        bool grid = false
    ) {
        m_sets.push_back(entity);
        m_translations.push_back(translation);
        m_rotations.push_back(rotation);
        m_grid.push_back(grid);
        return m_sets.size() - 1;
    }

    // An 8x8x4 CENTER block: one pool chunk at identity, more once rotated.
    std::size_t makeGridSet(vec3 translation, IRMath::vec4 rotation) {
        const IREntity::EntityId entity = IREntity::createEntity(
            C_VoxelSetNew{
                ivec3(8, 8, 4),
                IRMath::Color{90, 160, 220, 255},
                EntityAnchor::CENTER,
                m_canvas
            }
        );
        return track(entity, translation, rotation, true);
    }

    // Live globals of the set's whole allocation, the cells a GRID pose emits.
    std::vector<vec3> liveGlobals(std::size_t index) {
        const C_VoxelSetNew &s = set(index);
        std::vector<vec3> cells;
        for (int i = 0; i < s.allocatedVoxels_; ++i) {
            const std::size_t slot = s.voxelStartIdx_ + static_cast<std::size_t>(i);
            if (pool().getColors()[slot].color_.alpha_ != 0) {
                cells.push_back(pool().getPositionGlobals()[slot].pos_);
            }
        }
        return cells;
    }

    // True when a GRID set's live cells all sit in the destination bound of
    // its current transform, which a write at any other translation misses.
    bool isRasterizedAt(std::size_t index) {
        const IRComponents::ChunkWorldBounds bounds =
            IRPrefab::Voxel::destinationBounds(set(index), pool(), transformOf(index));
        const std::vector<vec3> cells = liveGlobals(index);
        if (cells.empty()) {
            return false;
        }
        for (const vec3 cell : cells) {
            if (!contains(bounds, cell)) {
                return false;
            }
        }
        return true;
    }

    void configureUpdate(bool cullValid, const IsoBounds2D &viewport) {
        m_update.canvasToPool_.clear();
        m_update.canvasToPool_[m_canvas] = &pool();
        m_update.activeCanvas_ = IREntity::kNullEntity;
        m_update.activePool_ = nullptr;
        m_update.pendingByWorker_.assign(static_cast<std::size_t>(IRJob::workerCount()) + 1u, {});
        m_update.cullValid_ = cullValid;
        m_update.viewport_ = viewport;
        m_rebuild.lastCanvas_ = IREntity::kNullEntity;
        m_rebuild.lastPool_ = nullptr;
        m_rebuild.cullValid_ = cullValid;
        m_rebuild.chunkVp_ = viewport;
    }

    C_WorldTransform transformOf(std::size_t index) const {
        return C_WorldTransform{m_translations[index], m_rotations[index], vec3(1)};
    }

    // One UPDATE tick: the child-position baseline for every set, then the
    // GRID re-rasterization for the GRID sets, in pipeline order.
    void update(const IsoBounds2D &viewport) {
        configureUpdate(true, viewport);
        for (std::size_t i = 0; i < m_sets.size(); ++i) {
            IREntity::EntityId entity = m_sets[i];
            m_update.tickDynamicRow(entity, set(i), transformOf(i));
        }
        m_update.endTick();
        for (std::size_t i = 0; i < m_sets.size(); ++i) {
            if (m_grid[i]) {
                m_rebuild.tick(set(i), transformOf(i), C_RotationMode{});
            }
        }
    }

    void render(const Pose &pose) {
        pool().rebuildChunkBounds(CardinalIndex::k0, pose.yawed_, pose.yaw_);
    }

    void frame(const Pose &pose) {
        update(gateViewport(pose));
        render(pose);
    }

    // True when the set's pool globals are its locals plus @p translation.
    bool isAt(std::size_t index, vec3 translation) {
        const C_VoxelSetNew &s = set(index);
        for (int i = 0; i < s.numVoxels_; ++i) {
            const std::size_t slot = s.voxelStartIdx_ + static_cast<std::size_t>(i);
            const vec3 want =
                pool().getPositions()[slot].pos_ + pool().getPositionOffsets()[slot] + translation;
            if (pool().getPositionGlobals()[slot].pos_ != want) {
                return false;
            }
        }
        return true;
    }

    // A set that leaves the gate viewport by its own transform must be
    // written again once its transform brings it back.
    void expectLeaveAndReturnIsWritten(const Pose &pose) {
        const std::size_t mover = makeSet(kInside);
        frame(pose);
        frame(pose);
        ASSERT_TRUE(isAt(mover, kInside));

        m_translations[mover] = kOutside;
        frame(pose);
        ASSERT_TRUE(isAt(mover, kOutside)) << "the update that leaves the viewport is written";
        frame(pose);

        m_translations[mover] = kInside;
        update(gateViewport(pose));
        EXPECT_TRUE(isAt(mover, kInside))
            << "a set whose transform returns into the viewport must be written";
        render(pose);
        frame(pose);
        EXPECT_TRUE(isAt(mover, kInside));
    }

    // The GRID twin: a rotated set that leaves the viewport and returns is
    // re-rasterized at its returned pose.
    void expectGridLeaveAndReturnIsRerasterized(const Pose &pose) {
        const std::size_t mover = makeGridSet(kGridInside, kGridRotation);
        frame(pose);
        frame(pose);
        ASSERT_TRUE(isRasterizedAt(mover));

        m_translations[mover] = kOutside;
        frame(pose);
        ASSERT_TRUE(isRasterizedAt(mover)) << "the pose that leaves the viewport is rasterized";
        frame(pose);

        m_translations[mover] = kGridInside;
        update(gateViewport(pose));
        EXPECT_TRUE(isRasterizedAt(mover))
            << "a GRID set whose transform returns into the viewport must be re-rasterized";
    }

    void expectInsideMoverTracksItsTransform(const Pose &pose) {
        const std::size_t mover = makeSet(kInside);
        for (int step = 0; step < 12; ++step) {
            m_translations[mover] = kInside + vec3(static_cast<float>(step), 0.0f, 0.0f);
            update(gateViewport(pose));
            EXPECT_TRUE(isAt(mover, m_translations[mover])) << "step " << step;
            render(pose);
        }
    }
};

TEST_F(VoxelUpdateCullGateTest, LeaveAndReturnAtCardinalPoseIsWritten) {
    expectLeaveAndReturnIsWritten(kCardinal);
}

TEST_F(VoxelUpdateCullGateTest, LeaveAndReturnUnderYawIsWritten) {
    expectLeaveAndReturnIsWritten(kYawed);
}

TEST_F(VoxelUpdateCullGateTest, GridLeaveAndReturnAtCardinalPoseIsRerasterized) {
    expectGridLeaveAndReturnIsRerasterized(kCardinal);
}

TEST_F(VoxelUpdateCullGateTest, GridLeaveAndReturnUnderYawIsRerasterized) {
    expectGridLeaveAndReturnIsRerasterized(kYawed);
}

TEST_F(VoxelUpdateCullGateTest, InsideMoverTracksItsTransformAtCardinalPose) {
    expectInsideMoverTracksItsTransform(kCardinal);
}

TEST_F(VoxelUpdateCullGateTest, InsideMoverTracksItsTransformUnderYaw) {
    expectInsideMoverTracksItsTransform(kYawed);
}

TEST_F(VoxelUpdateCullGateTest, YawUpdateWritesOnlyTheSetsInsideTheViewport) {
    for (const vec3 at : {kInside, kOutside, kInsideFar, kOutsideFar}) {
        makeSet(at);
    }
    frame(kYawed);
    frame(kYawed);

    const vec3 nudge(1.0f, 0.0f, 0.0f);
    for (vec3 &translation : m_translations) {
        translation += nudge;
    }
    update(gateViewport(kYawed));

    int written = 0;
    for (std::size_t i = 0; i < m_sets.size(); ++i) {
        written += isAt(i, m_translations[i]) ? 1 : 0;
    }
    EXPECT_EQ(written, 2);
    EXPECT_TRUE(isAt(0, m_translations[0]));
    EXPECT_TRUE(isAt(2, m_translations[2]));
    EXPECT_FALSE(isAt(1, m_translations[1]));
    EXPECT_FALSE(isAt(3, m_translations[3]));
}

// Both sets share one pool chunk, so the range tick reuses the first set's
// rejected chunk verdict for the second, which only its transform can admit.
TEST_F(VoxelUpdateCullGateTest, RangeReadmitsAReturningSetInARejectedChunk) {
    std::vector<IREntity::EntityId> entities{900001, 900002};
    std::vector<C_VoxelSetNew> sets;
    std::vector<C_WorldTransform> transforms;
    for (std::size_t i = 0; i < entities.size(); ++i) {
        sets.emplace_back(
            ivec3(1),
            IRMath::Color{200, 120, 60, 255},
            EntityAnchor::CORNER,
            m_canvas
        );
        transforms.emplace_back(kOutside, IRMath::vec4(0, 0, 0, 1), vec3(1));
    }
    ASSERT_EQ(sets[0].voxelStartIdx_ / kChunk, sets[1].voxelStartIdx_ / kChunk);

    const auto rangeTick = [&] {
        configureUpdate(true, gateViewport(kCardinal));
        m_update.tick(IREntity::Archetype{}, entities, sets, transforms);
        m_update.endTick();
    };
    const auto isWrittenAt = [&](std::size_t index, vec3 translation) {
        const std::size_t slot = sets[index].voxelStartIdx_;
        return pool().getPositionGlobals()[slot].pos_ ==
               pool().getPositions()[slot].pos_ + pool().getPositionOffsets()[slot] + translation;
    };
    rangeTick();
    render(kCardinal);
    ASSERT_TRUE(isWrittenAt(1, kOutside));

    transforms[0].translation_ = kOutsideFar;
    transforms[1].translation_ = kInside;
    rangeTick();

    EXPECT_TRUE(isWrittenAt(0, kOutside)) << "the shared chunk's stored verdict must be a reject";
    EXPECT_TRUE(isWrittenAt(1, kInside));
}

class VoxelUpdateRangeTest : public ::testing::Test {
  protected:
    struct PoolResult {
        std::vector<IRRender::VoxelGpuPosition> globals_;
        std::vector<bool> uploadedSlots_;
        std::vector<IREntity::EntityId> owners_;
        C_VoxelPool::CullDebt cullDebt_;
    };

    struct RunResult {
        PoolResult first_;
        PoolResult second_;
        PoolResult allocationSpanningChunks_;
        vec3 allocationSpanningChunksPosition_{};
        bool allocationSpanningChunksUploaded_ = false;
        bool lastRowUploaded_ = false;
    };

    IREntity::EntityManager m_entities;

    static PoolResult capture(C_VoxelPool &pool) {
        PoolResult result;
        result.globals_ = pool.getPositionGlobals();
        result.uploadedSlots_.resize(result.globals_.size(), false);
        for (const auto &[start, count] : pool.getPendingPositionRanges()) {
            for (std::size_t slot = start; slot < start + count; ++slot) {
                result.uploadedSlots_[slot] = true;
            }
        }
        result.owners_ = pool.getEntityIds();
        result.cullDebt_ = pool.pendingCullDebt();
        return result;
    }

    static void prepareCullState(C_VoxelPool &pool) {
        pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
        pool.prepareChunkWorldBounds();
        pool.refreshOldestChunkWorldBounds(std::numeric_limits<std::size_t>::max());
        pool.clearPendingPositionRanges();
        static_cast<void>(pool.consumeCullRebuildCounters());
    }

    RunResult run(bool rangeTick) {
        const IREntity::EntityId firstCanvas =
            IREntity::createEntity(C_VoxelPool{ivec3(32, 32, 32)});
        const IREntity::EntityId secondCanvas =
            IREntity::createEntity(C_VoxelPool{ivec3(32, 32, 32)});
        const IREntity::EntityId spanningCanvas =
            IREntity::createEntity(C_VoxelPool{ivec3(32, 32, 32)});
        C_VoxelPool &firstPool = IREntity::getComponent<C_VoxelPool>(firstCanvas);
        C_VoxelPool &secondPool = IREntity::getComponent<C_VoxelPool>(secondCanvas);
        C_VoxelPool &spanningPool = IREntity::getComponent<C_VoxelPool>(spanningCanvas);

        constexpr int kExtraRows = 37;
        const int rowCount = Update::kGrainSize * 2 + kExtraRows;
        std::vector<IREntity::EntityId> entities;
        std::vector<C_VoxelSetNew> voxelSets;
        std::vector<C_WorldTransform> transforms;
        entities.reserve(static_cast<std::size_t>(rowCount));
        voxelSets.reserve(static_cast<std::size_t>(rowCount));
        transforms.reserve(static_cast<std::size_t>(rowCount));

        // A rejected neighbour in the spanning set's first chunk fills the
        // range tick's chunk verdict cache before the spanning set is tested.
        voxelSets.emplace_back(
            ivec3(1),
            IRMath::Color{180, 100, 40, 255},
            EntityAnchor::CORNER,
            spanningCanvas
        );
        spanningPool.getPositionGlobals()[voxelSets.back().voxelStartIdx_].pos_ = kOutside;
        const std::size_t neighbourChunk = voxelSets.back().voxelStartIdx_ / kChunk;
        entities.push_back(900000);
        transforms.emplace_back(kOutsideFar, IRMath::vec4(0, 0, 0, 1), vec3(1));

        voxelSets.emplace_back(
            ivec3(1),
            IRMath::Color{180, 100, 40, 255},
            EntityAnchor::CORNER,
            spanningCanvas
        );
        if (!voxelSets.back().growAllocation(spanningPool, kChunk + 44)) {
            ADD_FAILURE() << "fixture could not grow the allocation across chunks";
            return {};
        }
        const std::size_t spanningStart = voxelSets.back().voxelStartIdx_;
        EXPECT_EQ(spanningStart / kChunk, neighbourChunk);
        for (int i = 0; i < voxelSets.back().allocatedVoxels_; ++i) {
            spanningPool.getPositionGlobals()[spanningStart + static_cast<std::size_t>(i)].pos_ =
                kOutside;
        }
        const std::size_t visibleTail = spanningStart + static_cast<std::size_t>(kChunk + 8);
        spanningPool.getPositionGlobals()[visibleTail].pos_ = kInside;
        spanningPool.getColors()[visibleTail].color_.alpha_ = 255;
        entities.push_back(900001);
        transforms.emplace_back(kOutsideFar, IRMath::vec4(0, 0, 0, 1), vec3(1));

        for (int i = 2; i < rowCount; ++i) {
            const bool empty = i % 31 == 0;
            const bool first = i == rowCount - 1 || (i / 3) % 2 == 0;
            const IREntity::EntityId canvas = first ? firstCanvas : secondCanvas;
            if (empty) {
                voxelSets.emplace_back();
            } else {
                const ivec3 size = i == 7 ? ivec3(17, 17, 1) : ivec3(1);
                voxelSets.emplace_back(
                    size,
                    IRMath::Color{90, 170, 210, 255},
                    EntityAnchor::CORNER,
                    canvas
                );
            }
            C_VoxelSetNew &set = voxelSets.back();
            if (!empty && i % 17 == 0) {
                set.visible_ = false;
            }
            if (!empty && i % 19 == 0) {
                set.lodCulled_ = true;
            }
            if (!empty && i % 23 == 0) {
                set.canvasEntity_ = 987654321;
            }
            if (!empty && i % 13 == 0) {
                set.gpuTransformSlot_ = 1;
            }
            if (!empty && i % 11 == 0) {
                set.ownerEntityId_ = 77;
                (first ? firstPool : secondPool)
                    .setEntityIdForRange(set.voxelStartIdx_, set.allocatedVoxels_, 77);
            }
            entities.push_back(static_cast<IREntity::EntityId>(900001 + i));
            const vec3 translation = first ? vec3(static_cast<float>(i % 7), 0.0f, 0.0f) : kOutside;
            transforms.emplace_back(translation, IRMath::vec4(0, 0, 0, 1), vec3(1));
        }

        for (IRRender::VoxelGpuPosition &global : secondPool.getPositionGlobals()) {
            global.pos_ = kOutside;
        }
        prepareCullState(firstPool);
        prepareCullState(secondPool);
        prepareCullState(spanningPool);

        Update update;
        update.canvasToPool_[firstCanvas] = &firstPool;
        update.canvasToPool_[secondCanvas] = &secondPool;
        update.canvasToPool_[spanningCanvas] = &spanningPool;
        update.activeCanvas_ = IREntity::kNullEntity;
        update.activePool_ = nullptr;
        update.pendingByWorker_.assign(static_cast<std::size_t>(IRJob::workerCount()) + 1u, {});
        update.cullValid_ = true;
        update.viewport_ = gateViewport(kCardinal);

        if (rangeTick) {
            update.tick(IREntity::Archetype{}, entities, voxelSets, transforms);
        } else {
            for (int i = 0; i < rowCount; ++i) {
                update.tickDynamicRow(entities[i], voxelSets[i], transforms[i]);
            }
        }
        update.endTick();

        RunResult result{
            capture(firstPool),
            capture(secondPool),
            capture(spanningPool),
            spanningPool.getPositionGlobals()[spanningStart].pos_
        };
        result.allocationSpanningChunksUploaded_ =
            result.allocationSpanningChunks_.uploadedSlots_[spanningStart];
        const C_VoxelSetNew &lastSet = voxelSets.back();
        const PoolResult &lastPool =
            lastSet.canvasEntity_ == firstCanvas ? result.first_ : result.second_;
        result.lastRowUploaded_ = lastPool.uploadedSlots_[lastSet.voxelStartIdx_];
        return result;
    }

    static void expectPoolEqual(const PoolResult &actual, const PoolResult &expected) {
        ASSERT_EQ(actual.globals_.size(), expected.globals_.size());
        for (std::size_t i = 0; i < actual.globals_.size(); ++i) {
            EXPECT_EQ(actual.globals_[i].pos_, expected.globals_[i].pos_) << "slot " << i;
        }
        EXPECT_EQ(actual.uploadedSlots_, expected.uploadedSlots_);
        EXPECT_EQ(actual.owners_, expected.owners_);
        EXPECT_EQ(actual.cullDebt_.cardinalChunks_, expected.cullDebt_.cardinalChunks_);
        EXPECT_EQ(actual.cullDebt_.worldChunks_, expected.cullDebt_.worldChunks_);
    }

    void expectRangeMatchesRowOracle() {
        const RunResult expected = run(false);
        const RunResult actual = run(true);
        expectPoolEqual(actual.first_, expected.first_);
        expectPoolEqual(actual.second_, expected.second_);
        expectPoolEqual(actual.allocationSpanningChunks_, expected.allocationSpanningChunks_);
        EXPECT_EQ(actual.allocationSpanningChunksPosition_, kOutsideFar);
        EXPECT_TRUE(actual.allocationSpanningChunksUploaded_);
        EXPECT_TRUE(actual.lastRowUploaded_);
        EXPECT_TRUE(
            std::none_of(
                actual.second_.uploadedSlots_.begin(),
                actual.second_.uploadedSlots_.end(),
                [](bool uploaded) { return uploaded; }
            )
        );
    }
};

TEST_F(VoxelUpdateRangeTest, SerialRangeMatchesRowOracle) {
    expectRangeMatchesRowOracle();
}

TEST_F(VoxelUpdateRangeTest, ParallelRangeMatchesRowOracle) {
    std::unique_ptr<IRJob::JobManager> jobs = std::make_unique<IRJob::JobManager>(2);
    expectRangeMatchesRowOracle();
}

// `destinationBounds` is O(1) from the authored box, so it must contain every
// global the two pose writers produce for a set: the child-position baseline
// and each GRID arm (identity, inverse resample, zero-scale forward map).
class VoxelSetDestinationBoundsTest : public ::testing::Test {
  protected:
    IREntity::EntityManager m_entities;
    Update m_update;
    Rebuild m_rebuild;
    IREntity::EntityId m_canvas = IREntity::createEntity(C_VoxelPool{ivec3(32, 32, 32)});

    C_VoxelPool &pool() {
        return IREntity::getComponent<C_VoxelPool>(m_canvas);
    }

    IREntity::EntityId makeSized(EntityAnchor anchor) {
        return IREntity::createEntity(
            C_VoxelSetNew{ivec3(5, 4, 3), IRMath::Color{200, 120, 60, 255}, anchor, m_canvas}
        );
    }

    IREntity::EntityId makeDense() {
        const ivec3 boundsMin(3, -2, 1);
        const ivec3 size(4, 3, 2);
        std::vector<C_Voxel> voxels(static_cast<std::size_t>(size.x * size.y * size.z));
        for (C_Voxel &voxel : voxels) {
            voxel.color_ = IRMath::Color{60, 200, 90, 255};
        }
        return IREntity::createEntity(
            C_VoxelSetNew{boundsMin, boundsMin + size, voxels, EntityAnchor::CORNER, m_canvas}
        );
    }

    void expectWritesContained(IREntity::EntityId entity, const C_WorldTransform &transform) {
        C_VoxelSetNew &voxelSet = IREntity::getComponent<C_VoxelSetNew>(entity);
        ASSERT_GT(voxelSet.numVoxels_, 0);
        const IRComponents::ChunkWorldBounds bounds =
            IRPrefab::Voxel::destinationBounds(voxelSet, pool(), transform);

        m_update.canvasToPool_.clear();
        m_update.canvasToPool_[m_canvas] = &pool();
        m_update.pendingByWorker_.assign(static_cast<std::size_t>(IRJob::workerCount()) + 1u, {});
        m_update.cullValid_ = false;
        m_update.tickDynamicRow(entity, voxelSet, transform);
        m_update.endTick();
        for (int i = 0; i < voxelSet.numVoxels_; ++i) {
            const vec3 cell = pool().getPositionGlobals()[voxelSet.voxelStartIdx_ + i].pos_;
            EXPECT_TRUE(contains(bounds, cell)) << "child-position slot " << i;
        }

        m_rebuild.lastPool_ = nullptr;
        m_rebuild.cullValid_ = false;
        m_rebuild.tick(voxelSet, transform, C_RotationMode{});
        ASSERT_EQ(voxelSet.unadmittedDestinationCells_, 0);
        const IRComponents::ChunkWorldBounds regrown =
            IRPrefab::Voxel::destinationBounds(voxelSet, pool(), transform);
        EXPECT_EQ(regrown.worldMin_, bounds.worldMin_) << "growth keeps the authored origin";
        EXPECT_EQ(regrown.worldMax_, bounds.worldMax_);
        int live = 0;
        for (int i = 0; i < voxelSet.allocatedVoxels_; ++i) {
            const std::size_t slot = voxelSet.voxelStartIdx_ + static_cast<std::size_t>(i);
            if (pool().getColors()[slot].color_.alpha_ == 0) {
                continue;
            }
            ++live;
            EXPECT_TRUE(contains(bounds, pool().getPositionGlobals()[slot].pos_))
                << "GRID slot " << i;
        }
        EXPECT_GT(live, 0);
    }

    void expectEveryShapeContained(const C_WorldTransform &transform) {
        for (const EntityAnchor anchor :
             {EntityAnchor::CORNER, EntityAnchor::CENTER, EntityAnchor::GROUND}) {
            SCOPED_TRACE(::testing::Message() << "size ctor, anchor " << static_cast<int>(anchor));
            expectWritesContained(makeSized(anchor), transform);
        }
        SCOPED_TRACE("dense ctor, boundsMin (3,-2,1)");
        expectWritesContained(makeDense(), transform);
    }
};

TEST_F(VoxelSetDestinationBoundsTest, IdentityPoseWritesAreContained) {
    expectEveryShapeContained(
        C_WorldTransform{vec3(10.0f, -7.0f, 3.0f), IRMath::vec4(0, 0, 0, 1), vec3(1)}
    );
}

TEST_F(VoxelSetDestinationBoundsTest, RotatedScaledPoseWritesAreContained) {
    for (const vec3 scale : {vec3(1.7f, 0.6f, 1.2f), vec3(0.4f), vec3(2.5f)}) {
        SCOPED_TRACE(
            ::testing::Message() << "scale " << scale.x << "," << scale.y << "," << scale.z
        );
        expectEveryShapeContained(C_WorldTransform{vec3(-5.0f, 12.0f, 4.0f), kGridRotation, scale});
    }
}

TEST_F(VoxelSetDestinationBoundsTest, ZeroScaleForwardMapWritesAreContained) {
    expectEveryShapeContained(
        C_WorldTransform{vec3(-5.0f, 12.0f, 4.0f), kGridRotation, vec3(1.3f, 0.0f, 1.0f)}
    );
}

} // namespace
