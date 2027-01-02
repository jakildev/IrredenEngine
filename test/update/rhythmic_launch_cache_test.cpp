#include <gtest/gtest.h>

#include "common/allocation_counter.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/time/time_manager.hpp>
#include <irreden/update/systems/system_rhythmic_launch.hpp>

#include <vector>

namespace {

using namespace IRComponents;
using IREntity::EntityId;
using IREntity::getComponent;
using IRMath::vec3;
using LaunchSystem = IRSystem::System<IRSystem::RHYTHMIC_LAUNCH>;

struct C_ExtraColumn {
    int value_ = 0;
};

class RhythmicLaunchCacheTest : public testing::Test {
  protected:
    static EntityId platform(float height) {
        C_WorldTransform world;
        world.translation_.z = height;
        return IREntity::createEntity(world, C_Velocity3D{vec3(0, 0, -3.0f)});
    }

    static EntityId rider(EntityId support, bool extra = false) {
        C_ContactEvent contact;
        contact.touching_ = true;
        contact.otherEntity_ = support;
        C_RhythmicLaunch launch{1000.0f, vec3(0), 1.0f};
        if (extra) {
            return IREntity::createEntity(C_Velocity3D{}, contact, launch, C_ExtraColumn{});
        }
        return IREntity::createEntity(C_Velocity3D{}, contact, launch);
    }

    void tick(EntityId body) {
        m_system.tick(
            getComponent<C_LocalTransform>(body),
            getComponent<C_Velocity3D>(body),
            getComponent<C_ContactEvent>(body),
            getComponent<C_RhythmicLaunch>(body)
        );
    }

    static float height(EntityId body) {
        return getComponent<C_LocalTransform>(body).translation_.z;
    }

    static vec3 &velocity(EntityId body) {
        return getComponent<C_Velocity3D>(body).velocity_;
    }

    IRTime::TimeManager m_time;
    IREntity::EntityManager m_entities;
    IRSystem::SystemManager m_systems;
    LaunchSystem m_system;
};

TEST_F(RhythmicLaunchCacheTest, ReusesNodesAcrossArchetypesAndLandingBursts) {
    std::vector<EntityId> platforms;
    std::vector<EntityId> bodies;
    auto grow = [&](size_t count) {
        while (bodies.size() < count) {
            platforms.push_back(platform(static_cast<float>(bodies.size() + 10)));
            bodies.push_back(rider(platforms.front(), bodies.size() % 2 != 0));
        }
    };
    auto dispatch = [&](size_t distinct, bool landing = false) {
        const bool growing = distinct > bodies.size();
        if (growing) {
            grow(distinct);
        }
        SCOPED_TRACE(
            testing::Message() << bodies.size() << " bodies on " << distinct << " platforms"
        );
        for (size_t i = 0; i < bodies.size(); ++i) {
            auto &contact = getComponent<C_ContactEvent>(bodies[i]);
            contact.otherEntity_ = platforms[i % distinct];
            contact.entered_ = landing;
            getComponent<C_RhythmicLaunch>(bodies[i]).grounded_ = !landing;
            getComponent<C_LocalTransform>(bodies[i]).translation_.z = -100;
        }
        IRTest::AllocationCounter begin;
        m_system.beginTick();
        const auto beginCount = begin.allocations();
        if (!growing) {
            EXPECT_EQ(beginCount, 0u);
        }

        const auto archetype = IREntity::
            getArchetype<C_LocalTransform, C_Velocity3D, C_ContactEvent, C_RhythmicLaunch>();
        const auto nodes = IREntity::queryArchetypeNodesSimple(archetype);
        ASSERT_EQ(nodes.size(), 2u);
        size_t allocations = 0;
        for (auto *node : nodes) {
            auto &positions = IREntity::getComponentData<C_LocalTransform>(node);
            auto &velocities = IREntity::getComponentData<C_Velocity3D>(node);
            auto &contacts = IREntity::getComponentData<C_ContactEvent>(node);
            auto &launches = IREntity::getComponentData<C_RhythmicLaunch>(node);
            IRTest::AllocationCounter ticks;
            for (int i = 0; i < node->length_; ++i) {
                m_system.tick(positions[i], velocities[i], contacts[i], launches[i]);
            }
            allocations += ticks.allocations();
        }
        EXPECT_EQ(allocations, 0u);
        EXPECT_EQ(m_system.platformCache_.size(), distinct);
        for (size_t i = 0; i < bodies.size(); ++i) {
            EXPECT_TRUE(m_system.platformCache_.contains(platforms[i % distinct]));
            EXPECT_FLOAT_EQ(height(bodies[i]), static_cast<float>(i % distinct + 9));
        }
    };

    grow(16);
    m_system.beginTick();
    for (auto body : bodies) {
        tick(body);
    }
    dispatch(1);
    dispatch(4);
    dispatch(8);
    dispatch(8);
    dispatch(16, true);
    dispatch(24);
    dispatch(1);
}

TEST_F(RhythmicLaunchCacheTest, RefreshesMovedMarkedAndDestroyedPlatforms) {
    const auto moving = platform(10);
    const auto doomed = platform(30);
    const auto marked = platform(40);
    const auto movingRider = rider(moving);
    const auto doomedRider = rider(doomed);
    const auto markedRider = rider(marked);
    auto dispatch = [&] {
        m_system.beginTick();
        tick(movingRider);
        tick(doomedRider);
        tick(markedRider);
    };
    dispatch();
    EXPECT_FLOAT_EQ(height(movingRider), 9);
    EXPECT_FLOAT_EQ(height(doomedRider), 29);
    EXPECT_FLOAT_EQ(height(markedRider), 39);

    IREntity::setComponent(moving, C_ExtraColumn{});
    getComponent<C_WorldTransform>(moving).translation_.z = 11;
    velocity(moving) = vec3(1, 2, -7);
    m_entities.destroyEntity(doomed);
    IREntity::destroyEntity(marked);
    dispatch();
    EXPECT_FLOAT_EQ(height(movingRider), 10);
    EXPECT_EQ(velocity(movingRider), vec3(1, 2, -7));
    EXPECT_FLOAT_EQ(height(doomedRider), -1);
    EXPECT_EQ(velocity(doomedRider), vec3(0));
    EXPECT_EQ(getComponent<C_RhythmicLaunch>(doomedRider).lastPlatformEntity_, doomed);
    EXPECT_FLOAT_EQ(height(markedRider), 39);
    EXPECT_TRUE(m_system.platformCache_.contains(marked));
    EXPECT_FALSE(m_system.platformCache_.contains(doomed));

    m_entities.destroyMarkedEntities();
    dispatch();
    EXPECT_FLOAT_EQ(height(markedRider), -1);
    EXPECT_EQ(velocity(markedRider), vec3(0));
    EXPECT_EQ(m_system.platformCache_.size(), 1u);
    EXPECT_TRUE(m_system.platformCache_.contains(moving));
}

TEST_F(RhythmicLaunchCacheTest, StackedRiderReadsVelocityAtFirstContact) {
    const auto lower = rider(platform(10));
    const auto upper = rider(lower);
    velocity(lower).z = -50;
    m_system.beginTick();
    tick(lower);
    tick(upper);
    EXPECT_FLOAT_EQ(velocity(upper).z, -3);

    velocity(lower).z = -50;
    m_system.beginTick();
    tick(upper);
    tick(lower);
    EXPECT_FLOAT_EQ(velocity(upper).z, -50);
}

TEST_F(RhythmicLaunchCacheTest, LandsWithoutBeginTick) {
    const auto body = rider(platform(10));
    getComponent<C_RhythmicLaunch>(body).grounded_ = false;
    getComponent<C_ContactEvent>(body).entered_ = true;
    tick(body);
    EXPECT_FLOAT_EQ(height(body), 9);
    EXPECT_TRUE(getComponent<C_RhythmicLaunch>(body).grounded_);
}

TEST_F(RhythmicLaunchCacheTest, CopiesOwnIndependentSnapshots) {
    const auto support = platform(10);
    const auto body = rider(support);
    rider(support);
    m_system.beginTick();
    tick(body);
    LaunchSystem copy(m_system);
    LaunchSystem assigned;
    assigned = m_system;
    m_system.beginTick();
    EXPECT_FLOAT_EQ(copy.platformCache_.at(support).position_.z, 10);
    copy.beginTick();
    EXPECT_FLOAT_EQ(assigned.platformCache_.at(support).position_.z, 10);
    EXPECT_FLOAT_EQ(assigned.platformCache_.at(support).velocity_.z, -3);
}

} // namespace
