#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/modifier.hpp>
#include <irreden/common/systems/system_modifier_resolve_global.hpp>

// MODIFIER_RESOLVE_GLOBAL composes (globals ++ entity modifiers). The globals
// are the C_GlobalModifiers singleton's, resolved once per pipeline
// execution: with no singleton an entity's own modifiers compose alone, and a
// singleton created between two executions reaches the second.

namespace {

using IRComponents::C_GlobalModifiers;
using IRComponents::C_Modifiers;
using IRComponents::C_ResolvedFields;
using IRComponents::FieldBindingId;
using IRComponents::Modifier;
using IRComponents::TransformKind;
using IREntity::EntityId;

constexpr float kBase = 10.0f;
constexpr float kEntityAdd = 2.0f;
constexpr float kGlobalAdd = 100.0f;

class ModifierResolveGlobalTest : public testing::Test {
  protected:
    ModifierResolveGlobalTest()
        : m_time_manager{}
        , m_entity_manager{}
        , m_system_manager{} {
        m_field = IRPrefab::Modifier::registerField("test.resolve_global");
        m_system_manager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::MODIFIER_RESOLVE_GLOBAL>()}
        );
    }

    EntityId makeModifiedEntity() {
        C_Modifiers modifiers;
        modifiers.modifiers_.push_back(
            Modifier{m_field, TransformKind::ADD, kEntityAdd, IREntity::kNullEntity, -1}
        );
        return IREntity::createEntity(modifiers, C_ResolvedFields{});
    }

    void addGlobalModifier() {
        auto &globals = IREntity::getComponent<C_GlobalModifiers>(
            IREntity::singletonEntity<C_GlobalModifiers>()
        );
        globals.modifiers_.push_back(
            Modifier{m_field, TransformKind::ADD, kGlobalAdd, IREntity::kNullEntity, -1}
        );
    }

    // Seeds the field with its base, as a consumer system does ahead of the
    // resolver, then runs the resolver.
    float resolve(EntityId entity) {
        IREntity::getComponent<C_ResolvedFields>(entity).reset(m_field, kBase);
        m_system_manager.executePipeline(IRTime::Events::UPDATE);
        return IREntity::getComponent<C_ResolvedFields>(entity).get(m_field);
    }

    IRTime::TimeManager m_time_manager;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    FieldBindingId m_field{IRComponents::kInvalidFieldId};
};

TEST_F(ModifierResolveGlobalTest, NoSingletonComposesEntityModifiersAlone) {
    const EntityId entity = makeModifiedEntity();

    EXPECT_FLOAT_EQ(resolve(entity), kBase + kEntityAdd);
}

TEST_F(ModifierResolveGlobalTest, SingletonGlobalsComposeWithEntityModifiers) {
    const EntityId entity = makeModifiedEntity();
    addGlobalModifier();

    EXPECT_FLOAT_EQ(resolve(entity), kBase + kGlobalAdd + kEntityAdd);
}

TEST_F(ModifierResolveGlobalTest, SingletonCreatedBetweenExecutionsReachesTheNext) {
    const EntityId entity = makeModifiedEntity();
    ASSERT_FLOAT_EQ(resolve(entity), kBase + kEntityAdd);

    addGlobalModifier();

    EXPECT_FLOAT_EQ(resolve(entity), kBase + kGlobalAdd + kEntityAdd);
}

} // namespace
