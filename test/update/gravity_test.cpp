#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/update/components/component_gravity_3d.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/update/systems/system_gravity.hpp>

namespace {

using IRComponents::C_Gravity3D;
using IRComponents::C_HasGravity;
using IRComponents::C_Velocity3D;
using IREntity::EntityId;
using IRMath::vec3;

class Gravity3DTest : public testing::Test {
  protected:
    Gravity3DTest()
        : m_timeManager{}
        , m_entityManager{}
        , m_systemManager{}
        , m_gravitySystem{IRSystem::createSystem<IRSystem::GRAVITY_3D>()} {
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, {m_gravitySystem});
    }

    static EntityId makeVelocityEntity() {
        return IREntity::createEntity(C_Velocity3D{}, C_HasGravity{});
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    static vec3 velocity(EntityId entity) {
        return IREntity::getComponent<C_Velocity3D>(entity).velocity_;
    }

    IRTime::TimeManager m_timeManager;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRSystem::SystemId m_gravitySystem;
};

TEST_F(Gravity3DTest, SystemCreationMaterializesSingletonAndLegacyAccessorForwards) {
    C_Gravity3D *gravity = IREntity::singletonOrNull<C_Gravity3D>();
    ASSERT_NE(gravity, nullptr);
    EXPECT_EQ(&IRSystem::System<IRSystem::GRAVITY_3D>::gravity(), gravity);
}

TEST_F(Gravity3DTest, ConfiguredSingletonDrivesTheNextUpdateTick) {
    C_Gravity3D &gravity = IREntity::singleton<C_Gravity3D>();
    gravity.setDirection(vec3(1.0f, 2.0f, 3.0f));
    gravity.setMagnitude(42.0f);
    const EntityId entity = makeVelocityEntity();

    tick();

    const vec3 expected = gravity.getVector() * vec3(IRTime::deltaTime(IRTime::UPDATE));
    EXPECT_EQ(velocity(entity), expected);
}

TEST_F(Gravity3DTest, VelocityWithoutGravityTagRemainsUnchanged) {
    C_Gravity3D &gravity = IREntity::singleton<C_Gravity3D>();
    gravity.setMagnitude(42.0f);
    const EntityId entity = IREntity::createEntity(C_Velocity3D{});

    tick();

    EXPECT_EQ(velocity(entity), vec3(0.0f));
}

TEST_F(Gravity3DTest, ConfiguredSingletonSurvivesGameplayReset) {
    C_Gravity3D &gravity = IREntity::singleton<C_Gravity3D>();
    gravity.setDirection(vec3(-2.0f, 1.0f, 4.0f));
    gravity.setMagnitude(17.0f);
    const vec3 configured = gravity.getVector();

    IREntity::resetGameplay();

    EXPECT_EQ(IREntity::singleton<C_Gravity3D>().getVector(), configured);
    const EntityId entity = makeVelocityEntity();
    tick();
    EXPECT_EQ(velocity(entity), configured * vec3(IRTime::deltaTime(IRTime::UPDATE)));
}

TEST_F(Gravity3DTest, NewWorldStartsFromTheComponentDefault) {
    EXPECT_EQ(IREntity::singleton<C_Gravity3D>().getVector(), C_Gravity3D{}.getVector());
}

} // namespace
