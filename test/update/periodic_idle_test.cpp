#include <gtest/gtest.h>

#include "common/math_expect.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/transform_modifier_fields.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/update/components/component_periodic_idle.hpp>
#include <irreden/update/systems/system_periodic_idle.hpp>
#include <irreden/update/systems/system_periodic_idle_position_offset.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>

namespace {

using IRComponents::C_LocalTransform;
using IRComponents::C_Modifiers;
using IRComponents::C_PeriodicIdle;
using IRComponents::C_WorldTransform;
using IRComponents::ModifierVec3;
using IRComponents::TransformKind;
using IRMath::vec3;
using IRMath::vec4;
using IRTest::expectVec3Near;

constexpr int kTicksPerCycle = 8;
constexpr float kSecondsPerTick = 1.0f / static_cast<float>(IRConstants::kFPS);
constexpr float kPeriodSeconds = static_cast<float>(kTicksPerCycle) * kSecondsPerTick;
constexpr vec3 kAmplitude{0.0f, 2.0f, 4.0f};

// A triangle wave from -1 to 1 and back. The half-tick phase keeps every
// sample away from the stage and cycle boundaries, where float error would
// pick the side.
C_PeriodicIdle triangleIdle() {
    C_PeriodicIdle idle{
        kAmplitude,
        kPeriodSeconds,
        IRMath::kTwoPi * 0.5f / static_cast<float>(kTicksPerCycle)
    };
    idle.addStagePeriodRange(0.0f, IRMath::kPi, -1.0f, 1.0f, IRMath::kLinearInterpolation);
    idle.addStagePeriodRange(
        IRMath::kPi,
        IRMath::kTwoPi,
        1.0f,
        -1.0f,
        IRMath::kLinearInterpolation
    );
    return idle;
}

vec3 triangleAfter(int ticks) {
    const float cycle = (static_cast<float>(ticks % kTicksPerCycle) + 0.5f) / kTicksPerCycle;
    return kAmplitude * (cycle < 0.5f ? 4.0f * cycle - 1.0f : 3.0f - 4.0f * cycle);
}

class PeriodicIdleTest : public testing::Test {
  protected:
    PeriodicIdleTest() {
        m_systemManager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::PERIODIC_IDLE>(),
             IRSystem::createSystem<IRSystem::PERIODIC_IDLE_POSITION_OFFSET>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>()}
        );
    }

    void update() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
};

TEST_F(PeriodicIdleTest, UpdateWithoutEntitiesIsANoOp) {
    update();
    EXPECT_TRUE(
        IREntity::queryArchetypeNodesSimple(IREntity::getArchetype<C_PeriodicIdle>()).empty()
    );
}

TEST_F(PeriodicIdleTest, StagesAndCycleFlagAdvanceOnEveryUpdate) {
    // No C_Modifiers: the timer runs for cycle consumers that never move.
    const IREntity::EntityId entity =
        IREntity::createEntity(C_LocalTransform{vec3(1, 2, 3)}, triangleIdle());

    for (int tick = 1; tick <= 2 * kTicksPerCycle + 3; ++tick) {
        SCOPED_TRACE(tick);
        update();
        const C_PeriodicIdle &idle = IREntity::getComponent<C_PeriodicIdle>(entity);
        EXPECT_EQ(idle.tickCount_, tick);
        EXPECT_EQ(idle.cycleCompleted_, tick % kTicksPerCycle == 0);
        EXPECT_EQ(idle.currentStageIndex_, tick % kTicksPerCycle < kTicksPerCycle / 2 ? 0 : 1);
        expectVec3Near(idle.getValue(), triangleAfter(tick));
        expectVec3Near(
            IREntity::getComponent<C_WorldTransform>(entity).translation_,
            vec3(1, 2, 3)
        );
    }
}

TEST_F(PeriodicIdleTest, PauseHoldsTheCycleStartUntilTheResumeDelayRunsOut) {
    const vec3 origin(1, 2, 3);
    const IREntity::EntityId entity =
        IREntity::createEntity(C_LocalTransform{origin}, triangleIdle(), C_Modifiers{});
    const auto idle = [&]() -> C_PeriodicIdle & {
        return IREntity::getComponent<C_PeriodicIdle>(entity);
    };
    const auto world = [&] {
        return IREntity::getComponent<C_WorldTransform>(entity).translation_;
    };

    idle().requestPauseAtCycleStart();
    for (int tick = 1; tick < kTicksPerCycle; ++tick) {
        update();
        EXPECT_FALSE(idle().isPaused());
        expectVec3Near(world(), origin + triangleAfter(tick));
    }
    for (int tick = 0; tick < 3; ++tick) {
        update();
        EXPECT_TRUE(idle().isPaused());
        EXPECT_FALSE(idle().isPauseRequested());
        EXPECT_EQ(idle().tickCount_, kTicksPerCycle);
        expectVec3Near(world(), origin - kAmplitude);
    }

    idle().resumeWithDelay(1.5f * kSecondsPerTick);
    update();
    EXPECT_TRUE(idle().isPaused());
    update();
    EXPECT_FALSE(idle().isPaused());
    expectVec3Near(world(), origin - kAmplitude);
    update();
    // One tick from angle zero is an eighth of the cycle: halfway up stage 0.
    expectVec3Near(world(), origin - kAmplitude * 0.5f);
}

TEST_F(PeriodicIdleTest, BobComposesWithOtherModifiersAndTheParentChain) {
    constexpr IREntity::EntityId kOtherSource = 77;
    const auto translation = IRPrefab::TransformModifier::translationField();
    const auto scale = IRPrefab::TransformModifier::scaleField();
    C_Modifiers shared;
    shared.modifiersVec3_ = {
        ModifierVec3{translation, TransformKind::ADD, vec3(10, 0, 0), kOtherSource, -1},
        ModifierVec3{scale, TransformKind::MULTIPLY, vec3(2.0f), kOtherSource, -1},
    };
    const float halfAngle = IRMath::kHalfPi * 0.5f;
    const vec4 quarterTurnZ(0.0f, 0.0f, IRMath::sin(halfAngle), IRMath::cos(halfAngle));
    const IREntity::EntityId parent = IREntity::createEntity(
        C_LocalTransform{vec3(1, 2, 3), quarterTurnZ, vec3(1.0f)},
        triangleIdle(),
        shared
    );
    const IREntity::EntityId child =
        IREntity::createEntity(C_LocalTransform{vec3(1, 0, 0)}, triangleIdle(), C_Modifiers{});
    IREntity::setParent(child, parent);

    for (int tick = 1; tick <= kTicksPerCycle + 2; ++tick) {
        SCOPED_TRACE(tick);
        update();
        const vec3 bob = triangleAfter(tick);
        const C_WorldTransform &parentWorld = IREntity::getComponent<C_WorldTransform>(parent);
        expectVec3Near(parentWorld.translation_, vec3(11, 2, 3) + bob);
        expectVec3Near(parentWorld.scale_, vec3(2.0f));
        // The parent's scale and quarter turn carry the child's local x to
        // +2y; the child's own bob is added in world axes.
        expectVec3Near(
            IREntity::getComponent<C_WorldTransform>(child).translation_,
            vec3(11, 4, 3) + bob * 2.0f
        );
        EXPECT_EQ(IREntity::getComponent<C_Modifiers>(parent).modifiersVec3_.size(), 3u);
        EXPECT_EQ(IREntity::getComponent<C_Modifiers>(child).modifiersVec3_.size(), 1u);
    }
}

} // namespace
