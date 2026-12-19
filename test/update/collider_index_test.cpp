#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/common/static_residents.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/collider_index.hpp>
#include <irreden/update/components/component_collider_index.hpp>
#include <irreden/update/components/component_collider_indexed.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collider_mover.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>

#include <stdexcept>
#include <vector>

namespace {

using IRComponents::C_ColliderIndex;
using IRComponents::C_ColliderIndexed;
using IRComponents::C_ColliderIso3DAABB;
using IRComponents::C_ColliderMover;
using IRComponents::C_CollisionLayer;
using IRComponents::C_ContactEvent;
using IRComponents::C_LocalTransform;
using IRComponents::C_Static;
using IRComponents::C_Velocity3D;
using IREntity::EntityId;
using IRMath::vec3;
using IRPrefab::Spatial::ColliderBox;
using IRPrefab::Spatial::ColliderHit;
using IRPrefab::Spatial::ColliderRecord;
namespace ColliderIndex = IRPrefab::ColliderIndex;
namespace Static = IRPrefab::Static;

// A quarter-block half extent keeps a box inside one 4-block cell, so a
// filed static collider is exactly one grid entry.
constexpr vec3 kHalfExtent{0.25f};
constexpr vec3 kStart{1.5f, 1.5f, 1.5f};
constexpr int kSettleFrames = 16;

class ColliderIndexTest : public testing::Test {
  protected:
    ColliderIndexTest()
        : m_entityManager{}
        , m_systemManager{} {
        m_propagate = IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>();
        m_build = IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>();
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, {m_propagate, m_build});
    }

    EntityId makeStatic(vec3 position) {
        return IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{kHalfExtent},
            C_CollisionLayer{},
            C_Static{}
        );
    }

    EntityId makeResponseStatic(vec3 position) {
        return IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{kHalfExtent},
            C_CollisionLayer{1u, 0u, true},
            C_Static{}
        );
    }

    std::vector<EntityId> makeResponseStatics(std::size_t count) {
        std::vector<EntityId> entities;
        entities.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            entities.push_back(
                makeResponseStatic(kStart + vec3(static_cast<float>(i), 0.0f, 0.0f))
            );
        }
        for (int frameIndex = 0; frameIndex < kSettleFrames; ++frameIndex) {
            frame();
        }
        return entities;
    }

    EntityId makeMover(vec3 position, bool withVelocity) {
        if (withVelocity) {
            return IREntity::createEntity(
                C_LocalTransform{position},
                C_ColliderIso3DAABB{kHalfExtent},
                C_CollisionLayer{},
                C_Velocity3D{0.0f, 0.0f, 0.0f}
            );
        }
        return IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{kHalfExtent},
            C_CollisionLayer{}
        );
    }

    // One update, with the drain where the World runs it.
    void frame() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
        Static::drain();
    }

    void settle(EntityId entity) {
        for (int i = 0; i < kSettleFrames && !Static::isSettled(entity); ++i) {
            frame();
        }
        ASSERT_TRUE(Static::isSettled(entity));
    }

    const C_ColliderIndex &index() const {
        const C_ColliderIndex *live = ColliderIndex::indexOrNull();
        EXPECT_NE(live, nullptr);
        return *live;
    }

    std::size_t staticEntries() const {
        return index().grid_.staticEntryCount();
    }

    std::uint64_t buildRows() {
        return IRSystem::getSystemParams<IRSystem::System<IRSystem::BUILD_COLLIDER_INDEX>>(m_build)
            ->rows_;
    }

    // Every collider the grid files over [min, max], statics and movers.
    std::vector<ColliderHit> collidersIn(vec3 min, vec3 max) {
        std::vector<ColliderHit> hits;
        index().grid_.query(
            ColliderHit{ColliderRecord{IREntity::kNullEntity, ColliderBox{min, max}, ~0u, ~0u, 0u}},
            hits
        );
        return hits;
    }

    bool filedAt(EntityId entity, vec3 position) {
        for (const ColliderHit &hit : collidersIn(position - vec3(0.5f), position + vec3(0.5f))) {
            if (hit.record_.id_ == entity) {
                return true;
            }
        }
        return false;
    }

    const ColliderHit &moverRecord(EntityId entity) {
        const C_ColliderMover &mover = IREntity::getComponent<C_ColliderMover>(entity);
        EXPECT_EQ(mover.tick_, index().tick_);
        return index().movers_.at(mover.record_);
    }

    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRSystem::SystemId m_propagate = IRSystem::kNullSystemId;
    IRSystem::SystemId m_build = IRSystem::kNullSystemId;
};

TEST_F(ColliderIndexTest, StaticColliderIsFiledWhenItSettlesAndNotVisitedAfter) {
    const EntityId collider = makeStatic(kStart);
    settle(collider);

    EXPECT_EQ(staticEntries(), 1u);
    EXPECT_TRUE(filedAt(collider, kStart));
    EXPECT_TRUE(IREntity::getComponentOptional<C_ColliderIndexed>(collider).has_value());
    EXPECT_FALSE(IREntity::getComponentOptional<C_ColliderMover>(collider).has_value());

    frame();
    EXPECT_EQ(buildRows(), 0u);
    EXPECT_EQ(staticEntries(), 1u);
}

TEST_F(ColliderIndexTest, ThawEvictsAndTheColliderBecomesAMover) {
    const EntityId collider = makeStatic(kStart);
    settle(collider);
    ASSERT_EQ(staticEntries(), 1u);

    Static::thaw(collider);
    frame();
    frame();
    EXPECT_EQ(staticEntries(), 0u);
    EXPECT_FALSE(IREntity::getComponentOptional<C_ColliderIndexed>(collider).has_value());
    EXPECT_EQ(index().grid_.moverEntryCount(), 1u);
    EXPECT_TRUE(filedAt(collider, kStart));
}

TEST_F(ColliderIndexTest, DestroyRemovesTheEntryAtOnce) {
    const EntityId eager = makeStatic(kStart);
    const EntityId marked = makeStatic(kStart + vec3(8.0f));
    settle(eager);
    settle(marked);
    ASSERT_EQ(staticEntries(), 2u);

    IREntity::getEntityManager().destroyEntity(eager);
    EXPECT_EQ(staticEntries(), 1u);
    EXPECT_FALSE(filedAt(eager, kStart));

    IREntity::destroyEntity(marked);
    IREntity::getEntityManager().destroyMarkedEntities();
    EXPECT_EQ(staticEntries(), 0u);
}

// A consumer's lazy build files a first-seen static at once, but its
// membership waits for the structural flush; a destroy in between must still
// take the entry out.
TEST_F(ColliderIndexTest, DestroyBeforeTheMembershipFlushRemovesTheEntry) {
    const EntityId eager = makeStatic(kStart);
    const EntityId marked = makeStatic(kStart + vec3(8.0f));
    const EntityId kept = makeStatic(kStart + vec3(16.0f));
    m_systemManager.executeSystem(m_propagate);
    ASSERT_TRUE(ColliderIndex::build().built_);
    ASSERT_EQ(staticEntries(), 3u);
    ASSERT_FALSE(IREntity::getComponentOptional<C_ColliderIndexed>(eager).has_value());

    IREntity::getEntityManager().destroyEntity(eager);
    IREntity::destroyEntity(marked);
    IREntity::getEntityManager().destroyMarkedEntities();
    IREntity::flushStructuralChanges();

    EXPECT_EQ(staticEntries(), 1u);
    for (const ColliderHit &hit : collidersIn(vec3(-64.0f), vec3(64.0f))) {
        EXPECT_NE(hit.record_.id_, eager);
        EXPECT_NE(hit.record_.id_, marked);
    }
    EXPECT_TRUE(IREntity::getComponentOptional<C_ColliderIndexed>(kept).has_value());

    frame();
    EXPECT_EQ(staticEntries(), 1u);
}

TEST_F(ColliderIndexTest, ConsecutiveDestroysCrossingTheDirectLimitRebuildTheList) {
    std::vector<EntityId> statics =
        makeResponseStatics(ColliderIndex::kMaxDirectResponseSolids + 1u);
    ASSERT_EQ(index().staticSolidCount_, ColliderIndex::kMaxDirectResponseSolids + 1u);

    IREntity::getEntityManager().destroyEntity(statics[0]);
    IREntity::getEntityManager().destroyEntity(statics[1]);
    frame();

    EXPECT_EQ(index().staticSolidCount_, ColliderIndex::kMaxDirectResponseSolids - 1u);
    EXPECT_EQ(index().staticResponseSolids_.size(), ColliderIndex::kMaxDirectResponseSolids - 1u);
}

TEST_F(ColliderIndexTest, ConsecutiveThawsCrossingTheDirectLimitRebuildTheList) {
    std::vector<EntityId> statics =
        makeResponseStatics(ColliderIndex::kMaxDirectResponseSolids + 1u);
    ASSERT_EQ(index().staticSolidCount_, ColliderIndex::kMaxDirectResponseSolids + 1u);

    Static::thaw(statics[0]);
    Static::thaw(statics[1]);
    frame();

    EXPECT_EQ(index().staticSolidCount_, ColliderIndex::kMaxDirectResponseSolids - 1u);
    EXPECT_EQ(index().staticResponseSolids_.size(), ColliderIndex::kMaxDirectResponseSolids - 1u);
}

TEST_F(ColliderIndexTest, ResetGameplayCrossingTheDirectLimitDoesNotReadAnEmptyList) {
    makeResponseStatics(ColliderIndex::kMaxDirectResponseSolids + 36u);
    ASSERT_GT(index().staticSolidCount_, ColliderIndex::kMaxDirectResponseSolids);

    EXPECT_NO_THROW(IREntity::resetGameplay());
}

// A world teardown takes the index with it; the index the next scene builds in
// the same manager must be the only one a destroy updates.
TEST_F(ColliderIndexTest, DestroyAfterAWorldTeardownAndRebuildUpdatesTheCountsOnce) {
    makeResponseStatics(3u);
    ASSERT_EQ(index().staticSolidCount_, 3u);
    m_entityManager.destroyAllEntities();

    const std::vector<EntityId> statics = makeResponseStatics(3u);
    ASSERT_EQ(index().staticSolidCount_, 3u);
    ASSERT_EQ(index().staticResponseSolids_.size(), 3u);

    EXPECT_NO_THROW(IREntity::getEntityManager().destroyEntity(statics[1]));

    EXPECT_EQ(index().staticSolidCount_, 2u);
    ASSERT_EQ(index().staticResponseSolids_.size(), 2u);
    EXPECT_EQ(index().staticResponseSolids_[0].id_, statics[0]);
    EXPECT_EQ(index().staticResponseSolids_[1].id_, statics[2]);
    EXPECT_EQ(staticEntries(), 2u);
}

TEST_F(ColliderIndexTest, ResettleFilesTheColliderAgainFromItsNewBox) {
    const EntityId collider = makeStatic(kStart);
    settle(collider);
    const vec3 moved = kStart + vec3(8.0f, 0.0f, 0.0f);
    IREntity::getComponent<C_LocalTransform>(collider).translation_ = moved;
    Static::resettle(collider);
    frame();
    EXPECT_FALSE(Static::isSettled(collider));
    EXPECT_EQ(staticEntries(), 1u);
    EXPECT_TRUE(filedAt(collider, moved));
    EXPECT_FALSE(filedAt(collider, kStart));

    settle(collider);
    EXPECT_EQ(staticEntries(), 1u);
    EXPECT_TRUE(filedAt(collider, moved));
}

TEST_F(ColliderIndexTest, ResettleWithANewLayerFilesTheColliderAgainUnderIt) {
    const EntityId collider = makeStatic(kStart);
    settle(collider);
    IREntity::getComponent<C_CollisionLayer>(collider) = C_CollisionLayer{4u, 6u, false};
    Static::resettle(collider);
    frame();

    EXPECT_EQ(staticEntries(), 1u);
    const std::vector<ColliderHit> hits = collidersIn(kStart - vec3(0.5f), kStart + vec3(0.5f));
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits.front().record_.layer_, 4u);
    EXPECT_EQ(hits.front().record_.mask_, 6u);
    EXPECT_EQ(hits.front().record_.flags_ & ColliderIndex::kSolid, 0u);
}

TEST_F(ColliderIndexTest, LaterAttachmentReturnsTheColliderToSettlingAndRefilesIt) {
    const EntityId collider = makeStatic(kStart);
    settle(collider);
    IREntity::setComponent(collider, C_ContactEvent{});
    ASSERT_FALSE(Static::isSettled(collider));

    frame();
    EXPECT_EQ(buildRows(), 1u);
    EXPECT_EQ(staticEntries(), 1u);
    const std::vector<ColliderHit> hits = collidersIn(kStart - vec3(0.5f), kStart + vec3(0.5f));
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_NE(hits.front().record_.flags_ & ColliderIndex::kListener, 0u);

    settle(collider);
    EXPECT_EQ(staticEntries(), 1u);
    EXPECT_TRUE(filedAt(collider, kStart));
}

TEST_F(ColliderIndexTest, MoverFirstDispatchIsUnsweptAndItsSecondCarriesItsDisplacement) {
    const EntityId swept = makeMover(kStart, true);
    const EntityId unswept = makeMover(kStart + vec3(8.0f), false);
    frame();
    EXPECT_EQ(moverRecord(swept).displacement_, vec3(0.0f));
    EXPECT_EQ(moverRecord(swept).record_.flags_ & ColliderIndex::kSwept, 0u);

    const vec3 step{2.0f, 0.0f, 0.0f};
    IREntity::getComponent<C_LocalTransform>(swept).translation_ += step;
    IREntity::getComponent<C_LocalTransform>(unswept).translation_ += step;
    frame();
    EXPECT_EQ(moverRecord(swept).displacement_, step);
    EXPECT_NE(moverRecord(swept).record_.flags_ & ColliderIndex::kSwept, 0u);
    EXPECT_EQ(moverRecord(unswept).displacement_, vec3(0.0f));
    EXPECT_EQ(moverRecord(unswept).record_.flags_ & ColliderIndex::kSwept, 0u);
    EXPECT_EQ(staticEntries(), 0u);
    EXPECT_EQ(index().grid_.moverEntryCount(), 2u);
    EXPECT_TRUE(filedAt(swept, kStart + step));
}

TEST_F(ColliderIndexTest, ColliderBackFromAThawIsNotSweptFromAStaleStart) {
    const EntityId collider = makeMover(kStart, true);
    frame();
    frame();
    ASSERT_EQ(Static::freeze(collider), Static::FreezeResult::FROZEN);
    settle(collider);
    Static::thaw(collider);
    IREntity::flushStructuralChanges();
    IREntity::getComponent<C_LocalTransform>(collider).translation_ += vec3(3.0f, 0.0f, 0.0f);
    frame();
    EXPECT_EQ(moverRecord(collider).displacement_, vec3(0.0f));
    EXPECT_EQ(moverRecord(collider).record_.flags_ & ColliderIndex::kSwept, 0u);

    IREntity::getComponent<C_LocalTransform>(collider).translation_ += vec3(1.0f, 0.0f, 0.0f);
    frame();
    EXPECT_EQ(moverRecord(collider).displacement_, vec3(1.0f, 0.0f, 0.0f));
}

TEST_F(ColliderIndexTest, SecondBuildInOneUpdateIsANoOp) {
    const EntityId settled = makeStatic(kStart);
    makeStatic(kStart + vec3(8.0f));
    makeMover(kStart + vec3(16.0f), true);
    settle(settled);
    frame();
    const std::uint64_t tick = index().tick_;
    const std::size_t statics = staticEntries();
    const std::size_t movers = index().grid_.moverEntryCount();
    const IRPrefab::Spatial::ColliderGridCapacity capacity = index().grid_.capacity();

    const ColliderIndex::BuildCounts counts = ColliderIndex::build();
    EXPECT_FALSE(counts.built_);
    EXPECT_EQ(counts.rows_, 0u);
    EXPECT_EQ(index().tick_, tick);
    EXPECT_EQ(staticEntries(), statics);
    EXPECT_EQ(index().grid_.moverEntryCount(), movers);
    EXPECT_EQ(index().grid_.capacity(), capacity);
}

#ifndef IR_RELEASE
TEST_F(ColliderIndexTest, SystemAssertsWhenRegisteredAfterAConsumer) {
    const IRSystem::SystemId consumer =
        IRSystem::createFrameSystem("ColliderIndexConsumer", []() { ColliderIndex::build(); });
    m_systemManager.registerPipeline(IRTime::Events::UPDATE, {m_propagate, consumer, m_build});
    makeMover(kStart, true);
    // IR_ASSERT throws in an assert build.
    EXPECT_THROW(m_systemManager.executePipeline(IRTime::Events::UPDATE), std::runtime_error);
}
#endif

} // namespace
