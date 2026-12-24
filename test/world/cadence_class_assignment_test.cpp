#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/world/world_snapshot.hpp>

#include <irreden/common/components/component_chunk_membership.hpp>
#include <irreden/common/static_residents.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/cadence_class_tags.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/world/cadence_class.hpp>
#include <irreden/world/chunk_coord.hpp>
#include <irreden/world/systems/system_assign_cadence_class.hpp>
#include <irreden/world/systems/system_propagate_chunk_membership.hpp>

#include <cstdint>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string>

// How an entity takes the class of its chunk (docs/design/cadence-classes.md,
// "How an entity takes its class"). Class 1 runs every second update and class
// 2 every fourth, so a change waits for an update both classes are due in.

namespace {

using IRComponents::C_ChunkMembership;
using IRComponents::C_Static;
using IRComponents::C_WorldTransform;
using IREntity::EntityId;
using IRMath::ivec3;
using IRMath::vec3;
using IRSystem::CadenceClassId;

constexpr ivec3 kPlainChunk{0, 0, 0};
constexpr ivec3 kHalfChunk{1, 0, 0};
constexpr ivec3 kQuarterChunk{2, 0, 0};
constexpr CadenceClassId kHalf = 1;
constexpr CadenceClassId kQuarter = 2;

struct World {
    World() {
        assign_ = IRSystem::createSystem<IRSystem::ASSIGN_CADENCE_CLASS>();
        systems_.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::PROPAGATE_CHUNK_MEMBERSHIP>(), assign_}
        );
        IRSystem::setCadenceClass(kHalf, 2);
        IRSystem::setCadenceClass(kQuarter, 4);
    }

    void setTable() {
        IRPrefab::CadenceClass::setChunkClass(kHalfChunk, kHalf);
        IRPrefab::CadenceClass::setChunkClass(kQuarterChunk, kQuarter);
    }

    void tick(int updates = 1) {
        for (int i = 0; i < updates; ++i) {
            systems_.executePipeline(IRTime::Events::UPDATE);
        }
    }

    std::uint64_t retagged() const {
        return IRSystem::getSystemParams<IRSystem::System<IRSystem::ASSIGN_CADENCE_CLASS>>(assign_)
            ->retagged_;
    }

    IREntity::EntityManager entities_;
    IRSystem::SystemManager systems_;
    IRSystem::SystemId assign_ = IRSystem::kNullSystemId;
};

C_WorldTransform centeredIn(ivec3 chunk) {
    return C_WorldTransform{
        IRWorld::Chunk::chunkCenterWorld(chunk),
        IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f),
        vec3(1.0f)
    };
}

EntityId makeMember(ivec3 chunk) {
    return IREntity::createEntity(centeredIn(chunk), C_ChunkMembership{chunk});
}

// The class tag the entity carries, or none.
std::optional<CadenceClassId> tagOf(EntityId entity) {
    const auto &type = IREntity::getEntityManager().findRecord(entity)->archetypeNode->type_;
    const IRSystem::CadenceClassTags tags = IRSystem::CadenceClassTags::find();
    const CadenceClassId cls = tags.classOf(type);
    return tags.carries(type, cls) ? std::optional<CadenceClassId>{cls} : std::nullopt;
}

TEST(CadenceClassTableTest, UnsetChunksAreInClassZeroAndClassZeroErases) {
    IREntity::EntityManager entities;
    EXPECT_EQ(IRPrefab::CadenceClass::chunkClass(kHalfChunk), 0);
    IRPrefab::CadenceClass::setChunkClass(kHalfChunk, kHalf);
    EXPECT_EQ(IRPrefab::CadenceClass::chunkClass(kHalfChunk), kHalf);
    EXPECT_EQ(IRPrefab::CadenceClass::chunkClass(kPlainChunk), 0);
    IRPrefab::CadenceClass::setChunkClass(kHalfChunk, 0);
    EXPECT_EQ(IRPrefab::CadenceClass::chunkClass(kHalfChunk), 0);
    EXPECT_TRUE(IREntity::singleton<IRComponents::C_ChunkCadenceClasses>().classes_.empty());
}

#ifndef IR_RELEASE
TEST(CadenceClassTableTest, AChunkCannotTakeAnUnknownClass) {
    IREntity::EntityManager entities;
    EXPECT_THROW(
        IRPrefab::CadenceClass::setChunkClass(kHalfChunk, IRSystem::kCadenceClassCount),
        std::runtime_error
    );
    EXPECT_EQ(IRPrefab::CadenceClass::chunkClass(kHalfChunk), IRSystem::kDefaultCadenceClass);
}
#endif

TEST(CadenceClassAssignmentTest, AdoptTagsEachNewMemberWhenItsClassIsDue) {
    World world;
    world.setTable();
    const EntityId plain = makeMember(kPlainChunk);
    const EntityId half = makeMember(kHalfChunk);
    const EntityId quarter = makeMember(kQuarterChunk);
    const EntityId outsider = IREntity::createEntity(centeredIn(kHalfChunk));

    world.tick();
    EXPECT_EQ(tagOf(plain), CadenceClassId{0});
    EXPECT_EQ(tagOf(half), std::nullopt);
    EXPECT_EQ(tagOf(quarter), std::nullopt);
    world.tick();
    EXPECT_EQ(tagOf(half), kHalf);
    EXPECT_EQ(tagOf(quarter), std::nullopt);
    world.tick(2);
    EXPECT_EQ(tagOf(quarter), kQuarter);
    EXPECT_EQ(tagOf(outsider), std::nullopt);
    world.tick(4);
    EXPECT_EQ(world.retagged(), 0u);
    EXPECT_EQ(tagOf(outsider), std::nullopt);
}

TEST(CadenceClassAssignmentTest, CrossingABorderSwapsTheTagWhenBothClassesAreDue) {
    World world;
    world.setTable();
    const EntityId crossing = makeMember(kHalfChunk);
    const EntityId staying = makeMember(kHalfChunk);
    world.tick(4);
    ASSERT_EQ(tagOf(crossing), kHalf);

    IREntity::getComponent<C_WorldTransform>(crossing).translation_ =
        centeredIn(kQuarterChunk).translation_;
    for (int update = 5; update < 8; ++update) {
        world.tick();
        EXPECT_EQ(tagOf(crossing), kHalf) << update;
    }
    world.tick();
    EXPECT_EQ(tagOf(crossing), kQuarter);
    EXPECT_EQ(world.retagged(), 1u);
    EXPECT_EQ(tagOf(staying), kHalf);
}

TEST(CadenceClassAssignmentTest, ARowLeavingAChunkThatChangesClassInTheSameUpdateIsRetagged) {
    World world;
    world.setTable();
    const EntityId crossing = makeMember(kQuarterChunk);
    world.tick(4);
    ASSERT_EQ(tagOf(crossing), kQuarter);

    IREntity::getComponent<C_WorldTransform>(crossing).translation_ =
        IRWorld::Chunk::chunkCenterWorld(kPlainChunk);
    IRPrefab::CadenceClass::setChunkClass(kQuarterChunk, 0);
    world.tick(4);
    EXPECT_EQ(tagOf(crossing), CadenceClassId{0});
}

TEST(CadenceClassAssignmentTest, AnEntityThatCrossesBackBeforeTheChangeKeepsItsTag) {
    World world;
    world.setTable();
    const EntityId crossing = makeMember(kHalfChunk);
    world.tick(4);
    auto &transform = IREntity::getComponent<C_WorldTransform>(crossing);
    transform.translation_ = centeredIn(kQuarterChunk).translation_;
    world.tick();
    transform.translation_ = centeredIn(kHalfChunk).translation_;
    world.tick(3);
    EXPECT_EQ(tagOf(crossing), kHalf);
    EXPECT_EQ(world.retagged(), 0u);
}

TEST(CadenceClassAssignmentTest, AChunkChangeMovesItsRowsAndNoOthers) {
    World world;
    world.setTable();
    const EntityId first = makeMember(kHalfChunk);
    const EntityId second = makeMember(kHalfChunk);
    const EntityId plain = makeMember(kPlainChunk);
    const EntityId frozen = makeMember(kHalfChunk);
    IREntity::setComponent(frozen, C_Static{});
    world.tick(4);
    ASSERT_EQ(tagOf(first), kHalf);
    ASSERT_EQ(tagOf(frozen), std::nullopt);
    const auto *frozenNode = IREntity::getEntityManager().findRecord(frozen)->archetypeNode;

    IRPrefab::CadenceClass::setChunkClass(kHalfChunk, kQuarter);
    world.tick(3);
    EXPECT_EQ(tagOf(first), kHalf);
    world.tick();
    EXPECT_EQ(tagOf(first), kQuarter);
    EXPECT_EQ(tagOf(second), kQuarter);
    EXPECT_EQ(tagOf(plain), CadenceClassId{0});
    EXPECT_EQ(world.retagged(), 2u);
    EXPECT_EQ(IREntity::getEntityManager().findRecord(frozen)->archetypeNode, frozenNode);

    // Two changes of one chunk before the assign step find the rows by the
    // class they carry.
    IRPrefab::CadenceClass::setChunkClass(kHalfChunk, kHalf);
    IRPrefab::CadenceClass::setChunkClass(kHalfChunk, 0);
    world.tick(4);
    EXPECT_EQ(tagOf(first), CadenceClassId{0});
    EXPECT_EQ(tagOf(second), CadenceClassId{0});
}

TEST(CadenceClassAssignmentTest, AStaticRowLosesItsTagAndAThawedOneIsAdoptedAgain) {
    World world;
    world.setTable();
    const EntityId member = makeMember(kHalfChunk);
    world.tick(2);
    ASSERT_EQ(tagOf(member), kHalf);
    IRPrefab::Static::freeze(member);
    IREntity::flushStructuralChanges();
    world.tick();
    EXPECT_EQ(tagOf(member), std::nullopt);
    world.tick(4);
    EXPECT_EQ(tagOf(member), std::nullopt);
    EXPECT_EQ(world.retagged(), 0u);

    IRPrefab::Static::thaw(member);
    IREntity::flushStructuralChanges();
    world.tick(2);
    EXPECT_EQ(tagOf(member), kHalf);
}

TEST(CadenceClassAssignmentTest, WithoutMembershipPropagationTheBuiltChunkDecides) {
    IREntity::EntityManager entities;
    IRSystem::SystemManager systems;
    systems.registerPipeline(
        IRTime::Events::UPDATE,
        {IRSystem::createSystem<IRSystem::ASSIGN_CADENCE_CLASS>()}
    );
    IRPrefab::CadenceClass::setChunkClass(kHalfChunk, kHalf);
    const EntityId member = makeMember(kHalfChunk);
    systems.executePipeline(IRTime::Events::UPDATE);
    EXPECT_EQ(tagOf(member), kHalf);
}

TEST(CadenceClassAssignmentTest, ALoadedWorldTakesTheTagsOfTheTableItIsGiven) {
    const std::string path = testing::TempDir() + "cadence_class_assignment.irws";
    World world;
    world.setTable();
    makeMember(kPlainChunk);
    makeMember(kHalfChunk);
    world.tick(4);
    ASSERT_TRUE(IRWorld::saveWorld(path).ok());
    world.entities_.destroyAllEntities();
    const IRWorld::LoadResult loaded = IRWorld::loadWorld(path);
    ASSERT_TRUE(loaded.ok()) << loaded.status_.message_;
    std::remove(path.c_str());
    EXPECT_EQ(IRPrefab::CadenceClass::chunkClass(kHalfChunk), 0);
    // Cadence 1, so the class is due in the first update after the load.
    IRSystem::setCadenceClass(kHalf, 1);
    world.setTable();

    int plain = 0;
    int half = 0;
    const auto count = [&]() {
        plain = 0;
        half = 0;
        for (const auto *node :
             IREntity::queryArchetypeNodesSimple(IREntity::getArchetype<C_ChunkMembership>())) {
            for (int row = 0; row < node->length_; ++row) {
                const auto tag = tagOf(node->entities_[row] & IREntity::IR_ENTITY_ID_BITS);
                plain += tag == CadenceClassId{0} ? 1 : 0;
                half += tag == kHalf ? 1 : 0;
            }
        }
    };
    count();
    EXPECT_EQ(plain + half, 0);
    world.tick();
    count();
    EXPECT_EQ(plain, 1);
    EXPECT_EQ(half, 1);
}

} // namespace
