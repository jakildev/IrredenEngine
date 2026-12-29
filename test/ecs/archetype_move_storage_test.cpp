// A component's heap storage keeps its address across structural changes:
// an archetype move and the swap-and-pop that fills a removed row both move
// the row rather than copy it. `C_VoxelSetNew` relies on it — its spans alias
// its canvas's `C_VoxelPool` vectors, and a canvas changes archetype whenever a
// component is added to it after its sets have seeded. A whole-node attach
// moves every row of a node at once and keeps the rows in order.

#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
struct C_ForeignClearedProbe {
    int value_ = 0;
};
} // namespace

template <> inline constexpr bool IREntity::kClearedByForeignMove<C_ForeignClearedProbe> = true;

namespace {

using IRComponents::C_VoxelPool;
using IRComponents::C_VoxelSetNew;
using IRMath::Color;
using IRMath::ivec3;

struct C_HeapStorageProbe {
    std::vector<int> values_;
};

struct C_ArchetypeMoveTag {
    int value_ = 0;
};

struct C_NodeAttachValue {
    int value_ = 0;
};

constexpr std::size_t kProbeValues = 4096;

class ArchetypeMoveStorage : public ::testing::Test {
  protected:
    static IREntity::EntityId makeProbe() {
        return IREntity::createEntity(C_HeapStorageProbe{std::vector<int>(kProbeValues, 7)});
    }

    static const int *storageOf(IREntity::EntityId entity) {
        return IREntity::getComponent<C_HeapStorageProbe>(entity).values_.data();
    }

    // Probes with tag values 0, 1, ... in one archetype node, in row order.
    static std::vector<IREntity::EntityId> makeTaggedProbes(int count) {
        std::vector<IREntity::EntityId> entities;
        for (int i = 0; i < count; ++i) {
            entities.push_back(
                IREntity::createEntity(
                    C_HeapStorageProbe{std::vector<int>(kProbeValues, i)},
                    C_ArchetypeMoveTag{i}
                )
            );
        }
        return entities;
    }

    const IREntity::EntityRecord &recordOf(IREntity::EntityId entity) {
        return *m_entityManager.findRecord(entity);
    }

    static std::vector<C_NodeAttachValue> attachValues(int count) {
        std::vector<C_NodeAttachValue> values;
        for (int i = 0; i < count; ++i) {
            values.push_back(C_NodeAttachValue{100 + i});
        }
        return values;
    }

    IREntity::EntityManager m_entityManager;
};

TEST_F(ArchetypeMoveStorage, AddingAComponentKeepsStorageAddress) {
    const IREntity::EntityId entity = makeProbe();
    const int *before = storageOf(entity);

    IREntity::setComponent(entity, C_ArchetypeMoveTag{1});

    EXPECT_EQ(storageOf(entity), before);
    EXPECT_EQ(IREntity::getComponent<C_HeapStorageProbe>(entity).values_.size(), kProbeValues);
}

TEST_F(ArchetypeMoveStorage, RemovingAComponentKeepsStorageAddress) {
    const IREntity::EntityId entity = makeProbe();
    IREntity::setComponent(entity, C_ArchetypeMoveTag{1});
    const int *before = storageOf(entity);

    IREntity::removeComponent<C_ArchetypeMoveTag>(entity);

    EXPECT_EQ(storageOf(entity), before);
}

TEST_F(ArchetypeMoveStorage, RowPackedIntoAHoleKeepsStorageAddress) {
    const IREntity::EntityId removed = makeProbe();
    const IREntity::EntityId packed = makeProbe();
    const int *before = storageOf(packed);

    IREntity::destroyEntity(removed);
    IREntity::getEntityManager().destroyMarkedEntities();

    EXPECT_EQ(storageOf(packed), before);
    EXPECT_EQ(IREntity::getComponent<C_HeapStorageProbe>(packed).values_.size(), kProbeValues);
}

TEST_F(ArchetypeMoveStorage, WholeNodeAttachMovesEveryRowInRowOrder) {
    const std::vector<IREntity::EntityId> entities = makeTaggedProbes(4);
    const IREntity::ArchetypeNode &from = *recordOf(entities[0]).archetypeNode;
    const int *storage = storageOf(entities[2]);

    IREntity::setComponentForNodeDeferred(from, attachValues(4));
    EXPECT_FALSE(IREntity::getComponentOptional<C_NodeAttachValue>(entities[0]).has_value());
    IREntity::flushStructuralChanges();

    EXPECT_EQ(from.length_, 0);
    EXPECT_TRUE(from.entities_.empty());
    const IREntity::ArchetypeNode *to = recordOf(entities[0]).archetypeNode;
    ASSERT_NE(to, &from);
    for (int i = 0; i < 4; ++i) {
        const IREntity::EntityRecord &record = recordOf(entities[i]);
        EXPECT_EQ(record.archetypeNode, to);
        EXPECT_EQ(record.row, i);
        EXPECT_EQ(IREntity::getComponent<C_NodeAttachValue>(entities[i]).value_, 100 + i);
        EXPECT_EQ(IREntity::getComponent<C_ArchetypeMoveTag>(entities[i]).value_, i);
    }
    EXPECT_EQ(storageOf(entities[2]), storage);
}

TEST_F(ArchetypeMoveStorage, WholeNodeAttachAppendsBehindRowsTheDestinationHolds) {
    const IREntity::EntityId earlier = makeTaggedProbes(1).front();
    IREntity::setComponent(earlier, C_NodeAttachValue{7});
    const std::vector<IREntity::EntityId> entities = makeTaggedProbes(3);

    IREntity::setComponentForNodeDeferred(*recordOf(entities[0]).archetypeNode, attachValues(3));
    IREntity::flushStructuralChanges();

    EXPECT_EQ(recordOf(earlier).row, 0);
    EXPECT_EQ(IREntity::getComponent<C_NodeAttachValue>(earlier).value_, 7);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(recordOf(entities[i]).archetypeNode, recordOf(earlier).archetypeNode);
        EXPECT_EQ(recordOf(entities[i]).row, i + 1);
        EXPECT_EQ(IREntity::getComponent<C_NodeAttachValue>(entities[i]).value_, 100 + i);
        EXPECT_EQ(IREntity::getComponent<C_ArchetypeMoveTag>(entities[i]).value_, i);
    }
}

TEST_F(ArchetypeMoveStorage, WholeNodeAttachSetsEachEntityWhenTheNodeChangedBeforeTheFlush) {
    std::vector<IREntity::EntityId> entities = makeTaggedProbes(4);
    IREntity::setComponentForNodeDeferred(*recordOf(entities[0]).archetypeNode, attachValues(4));
    m_entityManager.destroyEntity(entities[1]);
    const IREntity::EntityId joined = makeTaggedProbes(1).front();

    IREntity::flushStructuralChanges();

    EXPECT_FALSE(IREntity::entityExists(entities[1]));
    for (const int i : {0, 2, 3}) {
        EXPECT_EQ(IREntity::getComponent<C_NodeAttachValue>(entities[i]).value_, 100 + i);
        EXPECT_EQ(IREntity::getComponent<C_ArchetypeMoveTag>(entities[i]).value_, i);
    }
    EXPECT_FALSE(IREntity::getComponentOptional<C_NodeAttachValue>(joined).has_value());
}

TEST_F(ArchetypeMoveStorage, WholeNodeAttachDropsAForeignClearedComponentLikeASingleAttach) {
    std::vector<IREntity::EntityId> entities;
    for (int i = 0; i < 3; ++i) {
        entities.push_back(IREntity::createEntity(C_ArchetypeMoveTag{i}, C_ForeignClearedProbe{i}));
    }

    IREntity::setComponentForNodeDeferred(*recordOf(entities[0]).archetypeNode, attachValues(3));
    IREntity::flushStructuralChanges();

    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(IREntity::getComponent<C_NodeAttachValue>(entities[i]).value_, 100 + i);
        EXPECT_EQ(IREntity::getComponent<C_ArchetypeMoveTag>(entities[i]).value_, i);
        EXPECT_FALSE(
            IREntity::getComponentOptional<C_ForeignClearedProbe>(entities[i]).has_value()
        );
    }
}

#ifndef IR_RELEASE
TEST_F(ArchetypeMoveStorage, WholeNodeAttachAssertsOnAValueCountThatMissesTheRows) {
    const std::vector<IREntity::EntityId> entities = makeTaggedProbes(3);
    // IR_ASSERT throws in an assert build.
    EXPECT_THROW(
        IREntity::setComponentForNodeDeferred(
            *recordOf(entities[0]).archetypeNode,
            attachValues(2)
        ),
        std::runtime_error
    );
}
#endif

// Two canvases join the same archetype one after the other, so the second
// move grows the destination column and relocates the first canvas's pool.
TEST_F(ArchetypeMoveStorage, ResidentSetSpansFollowTheirCanvasThroughArchetypeMoves) {
    const ivec3 poolSize{8, 8, 8};
    const IREntity::EntityId canvasA = IREntity::createEntity(C_VoxelPool{poolSize});
    const IREntity::EntityId canvasB = IREntity::createEntity(C_VoxelPool{poolSize});
    IREntity::getComponent<C_VoxelPool>(canvasA).allocateVoxels(3);
    IREntity::getComponent<C_VoxelPool>(canvasB).allocateVoxels(7);
    const IREntity::EntityId setA =
        IREntity::createEntity(C_VoxelSetNew{ivec3(4), Color{200, 100, 50, 255}, false, canvasA});
    const IREntity::EntityId setB =
        IREntity::createEntity(C_VoxelSetNew{ivec3(2), Color{10, 20, 30, 255}, false, canvasB});

    IREntity::setComponent(canvasA, C_ArchetypeMoveTag{1});
    IREntity::setComponent(canvasB, C_ArchetypeMoveTag{2});

    for (const auto [canvas, object] : {std::pair{canvasA, setA}, std::pair{canvasB, setB}}) {
        auto &pool = IREntity::getComponent<C_VoxelPool>(canvas);
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(object);
        ASSERT_GT(set.numVoxels_, 0);
        const std::size_t start = set.voxelStartIdx_;
        EXPECT_EQ(start, canvas == canvasA ? 3u : 7u);
        EXPECT_EQ(set.positionOffsets().data(), pool.getPositionOffsets().data() + start);
        EXPECT_EQ(set.voxels().data(), pool.getColors().data() + start);
        EXPECT_EQ(set.positions().data(), pool.getPositions().data() + start);
        EXPECT_EQ(set.globalPositions().data(), pool.getPositionGlobals().data() + start);
        EXPECT_EQ(set.authoredRecords().data(), pool.getColors().data() + start);
    }
    EXPECT_EQ(
        IREntity::getComponent<C_VoxelSetNew>(setA).authoredRecords()[0].color_.toPackedRGBA(),
        (Color{200, 100, 50, 255}).toPackedRGBA()
    );
}

} // namespace
