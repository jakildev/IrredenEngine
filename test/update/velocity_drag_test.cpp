#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/components/component_velocity_drag.hpp>
#include <irreden/update/systems/system_velocity_drag.hpp>

namespace {

class VelocityDragTest : public testing::Test {
  protected:
    VelocityDragTest()
        : m_timeManager{}
        , m_entityManager{}
        , m_systemManager{}
        , m_system{IRSystem::createSystem<IRSystem::VELOCITY_DRAG>()} {
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, {m_system});
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    IRTime::TimeManager m_timeManager;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRSystem::SystemId m_system;
};

TEST_F(VelocityDragTest, RegisteredSystemDampsConfiguredVelocityOnUpdate) {
    const IREntity::EntityId entity = IREntity::createEntity(
        IRComponents::C_Velocity3D{IRMath::vec3(8.0f, 0.0f, 0.0f)},
        IRComponents::C_VelocityDrag{2.0f, 10.0f, 0.0f, 0.0f}
    );

    tick();

    EXPECT_LT(IREntity::getComponent<IRComponents::C_Velocity3D>(entity).velocity_.x, 8.0f);
}

} // namespace
