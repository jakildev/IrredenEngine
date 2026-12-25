#include <gtest/gtest.h>

#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/modifier.hpp>
#include <irreden/common/modifier_compose.hpp>
#include <irreden/common/modifier_field_registry.hpp>
#include <irreden/common/systems/system_modifier_resolve_lambda.hpp>
#include <irreden/common/transform_modifier_fields.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>

#include <cstring>
#include <stdexcept>
#include <vector>

namespace {

using IRComponents::C_Modifiers;
using IRComponents::C_ResolvedFields;
using IRComponents::FieldBindingId;
using IRComponents::FieldValueType;
using IRComponents::kInvalidFieldId;
using IRComponents::Modifier;
using IRComponents::ResolvedField;
using IRComponents::TransformKind;

using IRPrefab::Modifier::detail::composeForField;
using IRPrefab::Modifier::detail::FieldRegistry;
using IRPrefab::Modifier::detail::globalFieldRegistry;

// ---- Field registry --------------------------------------------------------

TEST(ModifierRegistry, RegisterAssignsDenseSequentialIds) {
    FieldRegistry registry;

    EXPECT_EQ(registry.fieldCount(), 0u);

    auto idA = registry.registerField("field.a");
    auto idB = registry.registerField("field.b");
    auto idC = registry.registerField("field.c");

    EXPECT_EQ(idA, FieldBindingId{1});
    EXPECT_EQ(idB, FieldBindingId{2});
    EXPECT_EQ(idC, FieldBindingId{3});
    EXPECT_EQ(registry.fieldCount(), 3u);
}

TEST(ModifierRegistry, FieldNameRoundTrips) {
    FieldRegistry registry;
    auto idA = registry.registerField("velocity.x");
    auto idB = registry.registerField("velocity.y");

    EXPECT_STREQ(registry.fieldName(idA), "velocity.x");
    EXPECT_STREQ(registry.fieldName(idB), "velocity.y");
}

TEST(ModifierRegistry, InvalidIdReturnsNullName) {
    FieldRegistry registry;
    registry.registerField("field.a");

    EXPECT_EQ(registry.fieldName(kInvalidFieldId), nullptr);
    // Out-of-range id is also null (not a registered binding).
    EXPECT_EQ(registry.fieldName(FieldBindingId{42}), nullptr);
}

TEST(ModifierRegistry, RegisteredNameOutlivesTheCallersBuffer) {
    FieldRegistry registry;
    char buffer[] = "scratch.field";
    const auto id = registry.registerField(buffer);
    std::strcpy(buffer, "overwritten!!");

    EXPECT_STREQ(registry.fieldName(id), "scratch.field");
    EXPECT_EQ(registry.findFieldId("scratch.field"), id);
    EXPECT_EQ(registry.findFieldId(buffer), IRComponents::kInvalidFieldId);
}

TEST(ModifierRegistry, NullNameIsRejected) {
    FieldRegistry registry;

    EXPECT_EQ(registry.registerField(nullptr), IRComponents::kInvalidFieldId);
    EXPECT_EQ(registry.fieldCount(), 0u);
}

TEST(ModifierRegistry, RegisterDedupReturnsSameId) {
    FieldRegistry registry;
    auto id1 = registry.registerField("foo");
    auto id2 = registry.registerField("foo");
    EXPECT_EQ(id1, id2);
    EXPECT_NE(id1, IRComponents::kInvalidFieldId);
}

TEST(ModifierRegistry, RegisterDedupFieldCountDoesNotGrow) {
    FieldRegistry registry;
    registry.registerField("x");
    EXPECT_EQ(registry.fieldCount(), 1u);
    registry.registerField("x");
    EXPECT_EQ(registry.fieldCount(), 1u);
}

TEST(ModifierRegistry, RegisterVec3DedupReturnsSameId) {
    FieldRegistry registry;
    auto id1 = registry.registerFieldVec3("transform.translation");
    auto id2 = registry.registerFieldVec3("transform.translation");
    EXPECT_EQ(id1, id2);
    EXPECT_NE(id1, IRComponents::kInvalidFieldId);
}

// Each world owns its registry: a name registered in one world is absent
// from the next, and the transform fields hold the same ids in both.
TEST(ModifierRegistry, EachWorldRegistersItsOwnFields) {
    const auto expectTransformFields = []() {
        const auto translation = IRPrefab::TransformModifier::translationField();
        const auto scale = IRPrefab::TransformModifier::scaleField();
        EXPECT_STREQ(IRPrefab::Modifier::fieldName(translation), "TRANSFORM_TRANSLATION");
        EXPECT_STREQ(IRPrefab::Modifier::fieldName(scale), "TRANSFORM_SCALE");
        EXPECT_EQ(IRPrefab::Modifier::fieldType(translation), FieldValueType::VEC3);
        EXPECT_EQ(IRPrefab::Modifier::fieldType(scale), FieldValueType::VEC3);
    };
    constexpr const char *kFirstWorldOnly = "test.first_world_only";
    FieldBindingId firstTranslation = kInvalidFieldId;
    FieldBindingId firstScale = kInvalidFieldId;
    {
        IREntity::EntityManager entityManager;
        IRSystem::SystemManager systemManager;
        IRPrefab::Modifier::registerResolverPipeline();
        firstTranslation = IRPrefab::TransformModifier::translationField();
        firstScale = IRPrefab::TransformModifier::scaleField();
        const auto id = IRPrefab::Modifier::registerField(kFirstWorldOnly);
        EXPECT_NE(id, kInvalidFieldId);
        EXPECT_EQ(globalFieldRegistry().findFieldId(kFirstWorldOnly), id);
        EXPECT_EQ(&globalFieldRegistry(), &globalFieldRegistry());
        expectTransformFields();
    }
    {
        IREntity::EntityManager entityManager;
        IRSystem::SystemManager systemManager;
        IRPrefab::Modifier::registerResolverPipeline();
        EXPECT_EQ(globalFieldRegistry().findFieldId(kFirstWorldOnly), kInvalidFieldId);
        EXPECT_EQ(IRPrefab::TransformModifier::translationField(), firstTranslation);
        EXPECT_EQ(IRPrefab::TransformModifier::scaleField(), firstScale);
        expectTransformFields();
    }
}

// ---- Compose: structured transforms ---------------------------------------

namespace {

constexpr FieldBindingId kFieldA = FieldBindingId{1};
constexpr FieldBindingId kFieldB = FieldBindingId{2};

Modifier mk(FieldBindingId field, TransformKind kind, float param) {
    return Modifier{field, kind, param, IREntity::EntityId{0}, -1};
}

} // namespace

TEST(ModifierCompose, NoModifiersReturnsBase) {
    std::vector<Modifier> mods;
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 10.0f);
}

TEST(ModifierCompose, SingletonKindsMatchExpectedAndGenericPaths) {
    struct Case {
        TransformKind kind;
        float param;
        float expected;
    };
    const std::vector<Case> cases{
        {TransformKind::ADD, 2.0f, 12.0f},
        {TransformKind::MULTIPLY, 2.0f, 20.0f},
        {TransformKind::SET, 7.0f, 7.0f},
        {TransformKind::OVERRIDE, 8.0f, 8.0f},
        {TransformKind::CLAMP_MIN, 12.0f, 12.0f},
        {TransformKind::CLAMP_MAX, 8.0f, 8.0f},
    };

    for (const auto &testCase : cases) {
        SCOPED_TRACE(static_cast<int>(testCase.kind));
        const Modifier target = mk(kFieldA, testCase.kind, testCase.param);
        const Modifier unrelated = mk(kFieldB, TransformKind::ADD, 1000.0f);
        EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, {target}), testCase.expected);
        EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, {target, unrelated}), testCase.expected);
    }
}

TEST(ModifierCompose, AddOnly) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::ADD, 2.0f),
        mk(kFieldA, TransformKind::ADD, 3.0f),
    };
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 15.0f);
}

TEST(ModifierCompose, MultiplyOnly) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::MULTIPLY, 0.5f),
        mk(kFieldA, TransformKind::MULTIPLY, 0.5f),
    };
    EXPECT_FLOAT_EQ(composeForField(8.0f, kFieldA, mods), 2.0f);
}

TEST(ModifierCompose, AddThenMultiplyAppliesInPushOrder) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::ADD, 5.0f),
        mk(kFieldA, TransformKind::MULTIPLY, 2.0f),
    };
    // (10 + 5) * 2 = 30
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 30.0f);
}

TEST(ModifierCompose, MultiplyThenAddAppliesInPushOrder) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::MULTIPLY, 2.0f),
        mk(kFieldA, TransformKind::ADD, 5.0f),
    };
    // 10 * 2 + 5 = 25
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 25.0f);
}

TEST(ModifierCompose, SetReplacesValue) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::ADD, 5.0f),
        mk(kFieldA, TransformKind::SET, 100.0f),
        mk(kFieldA, TransformKind::ADD, 1.0f),
    };
    // (10 + 5) → SET 100 → 100 + 1 = 101
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 101.0f);
}

TEST(ModifierCompose, ClampMinAlwaysAfterAlgebra) {
    std::vector<Modifier> mods{
        // Clamp pushed BEFORE the multiply, but the resolver applies
        // clamps after all algebra.
        mk(kFieldA, TransformKind::CLAMP_MIN, 5.0f),
        mk(kFieldA, TransformKind::MULTIPLY, 0.0f),
    };
    // Value goes to 0 from MULTIPLY; CLAMP_MIN 5 then bounds it to 5.
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 5.0f);
}

TEST(ModifierCompose, ClampMaxAlwaysAfterAlgebra) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::CLAMP_MAX, 50.0f),
        mk(kFieldA, TransformKind::MULTIPLY, 100.0f),
    };
    // 10 * 100 = 1000; clamp_max 50 → 50.
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 50.0f);
}

TEST(ModifierCompose, OverrideShortCircuitsPriorModifiers) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::ADD, 5.0f),
        mk(kFieldA, TransformKind::MULTIPLY, 10.0f),
        mk(kFieldA, TransformKind::OVERRIDE, 7.0f),
    };
    // OVERRIDE discards everything earlier; nothing follows it. Value = 7.
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 7.0f);
}

TEST(ModifierCompose, OverrideLetsLaterModifiersApply) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::ADD, 100.0f),
        mk(kFieldA, TransformKind::OVERRIDE, 5.0f),
        mk(kFieldA, TransformKind::ADD, 2.0f),
        mk(kFieldA, TransformKind::CLAMP_MAX, 6.0f),
    };
    // OVERRIDE → 5; ADD 2 → 7; CLAMP_MAX 6 → 6.
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 6.0f);
}

TEST(ModifierCompose, LatestOverrideWins) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::OVERRIDE, 1.0f),
        mk(kFieldA, TransformKind::ADD, 99.0f), // discarded by override #2
        mk(kFieldA, TransformKind::OVERRIDE, 2.0f),
    };
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 2.0f);
}

TEST(ModifierCompose, OtherFieldsDoNotInfluenceTarget) {
    std::vector<Modifier> mods{
        mk(kFieldA, TransformKind::ADD, 5.0f),
        mk(kFieldB, TransformKind::ADD, 1000.0f),
        mk(kFieldA, TransformKind::MULTIPLY, 2.0f),
    };
    // Only kFieldA's modifiers apply: (10 + 5) * 2 = 30.
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, mods), 30.0f);
}

// ---- Compose: globals + entity layering ----------------------------------

TEST(ModifierComposeGlobals, GlobalsApplyBeforeEntity) {
    std::vector<Modifier> globals{
        mk(kFieldA, TransformKind::ADD, 5.0f),
    };
    std::vector<Modifier> entity{
        mk(kFieldA, TransformKind::MULTIPLY, 2.0f),
    };
    // Globals first: 10 + 5 = 15. Then entity: 15 * 2 = 30.
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, globals, entity), 30.0f);
}

TEST(ModifierComposeGlobals, EntityOverrideTrumpsGlobalAlgebra) {
    std::vector<Modifier> globals{
        mk(kFieldA, TransformKind::ADD, 100.0f),
    };
    std::vector<Modifier> entity{
        mk(kFieldA, TransformKind::OVERRIDE, 1.0f),
    };
    // Entity OVERRIDE discards globals' contribution.
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, globals, entity), 1.0f);
}

TEST(ModifierComposeGlobals, GlobalOverrideStillApplied) {
    std::vector<Modifier> globals{
        mk(kFieldA, TransformKind::OVERRIDE, 7.0f),
    };
    std::vector<Modifier> entity;
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, globals, entity), 7.0f);
}

TEST(ModifierComposeGlobals, ClampSpansBothVectors) {
    std::vector<Modifier> globals{
        mk(kFieldA, TransformKind::CLAMP_MAX, 20.0f),
    };
    std::vector<Modifier> entity{
        mk(kFieldA, TransformKind::ADD, 100.0f),
    };
    // 10 + 100 = 110; clamp_max 20 (from globals, but applied last) → 20.
    EXPECT_FLOAT_EQ(composeForField(10.0f, kFieldA, globals, entity), 20.0f);
}

// ---- C_ResolvedFields helpers --------------------------------------------

TEST(CResolvedFields, ResetInsertsAndUpdates) {
    C_ResolvedFields rf;
    rf.reset(kFieldA, 1.0f);
    ASSERT_EQ(rf.fields_.size(), 1u);
    EXPECT_FLOAT_EQ(rf.get(kFieldA), 1.0f);

    rf.reset(kFieldA, 7.0f); // overwrite, no duplicate insert
    ASSERT_EQ(rf.fields_.size(), 1u);
    EXPECT_FLOAT_EQ(rf.get(kFieldA), 7.0f);

    rf.reset(kFieldB, 3.0f); // new field appends
    ASSERT_EQ(rf.fields_.size(), 2u);
    EXPECT_FLOAT_EQ(rf.get(kFieldB), 3.0f);
}

TEST(CResolvedFields, ComposeFromSeededBaseMatchesEachPrefix) {
    C_ResolvedFields rf;
    rf.reset(kFieldA, 10.0f);
    const float base = rf.get(kFieldA);
    const Modifier add = mk(kFieldA, TransformKind::ADD, 5.0f);
    const Modifier multiply = mk(kFieldA, TransformKind::MULTIPLY, 2.0f);
    const Modifier clampMax = mk(kFieldA, TransformKind::CLAMP_MAX, 25.0f);

    EXPECT_FLOAT_EQ(composeForField(base, kFieldA, {add}), 15.0f);
    EXPECT_FLOAT_EQ(composeForField(base, kFieldA, {add, multiply}), 30.0f);
    EXPECT_FLOAT_EQ(composeForField(base, kFieldA, {add, multiply, clampMax}), 25.0f);
}

TEST(CResolvedFields, GetFallbackForUnknownField) {
    C_ResolvedFields rf;
    rf.reset(kFieldA, 1.0f);
    EXPECT_FLOAT_EQ(rf.get(kFieldB, -1.0f), -1.0f);
}

// ---- Decay semantics: in-place via std::remove_if -----------------------

namespace {

// Mirror the per-system tick: drop entries where `tickAndExpired` reports true.
// Templated so the same harness covers both Modifier and LambdaModifier.
template <typename T> void decayOnce(std::vector<T> &v) {
    auto end = std::remove_if(v.begin(), v.end(), IRComponents::detail::tickAndExpired<T>);
    v.erase(end, v.end());
}

IRComponents::LambdaModifier
mkLambda(FieldBindingId field, std::function<float(float)> fn, std::int32_t ticksRemaining) {
    return IRComponents::LambdaModifier{
        field,
        std::move(fn),
        IREntity::EntityId{0},
        ticksRemaining
    };
}

} // namespace

TEST(ModifierDecay, MinusOneSentinelIsKeptForever) {
    std::vector<Modifier> mods{
        Modifier{kFieldA, TransformKind::ADD, 1.0f, IREntity::EntityId{0}, -1},
    };
    decayOnce(mods);
    EXPECT_EQ(mods.size(), 1u);
}

TEST(ModifierDecay, ExactExpiryDropsAtZero) {
    std::vector<Modifier> mods{
        Modifier{kFieldA, TransformKind::ADD, 1.0f, IREntity::EntityId{0}, 1},
    };
    decayOnce(mods);
    EXPECT_EQ(mods.size(), 0u);
}

TEST(ModifierDecay, SixtyTickModifierExpiresAtSixty) {
    std::vector<Modifier> mods{
        Modifier{kFieldA, TransformKind::ADD, 1.0f, IREntity::EntityId{0}, 60},
    };
    for (int i = 0; i < 59; ++i) {
        decayOnce(mods);
        EXPECT_EQ(mods.size(), 1u) << "premature drop at tick " << i;
    }
    decayOnce(mods); // 60th tick decrements to 0 → drop
    EXPECT_EQ(mods.size(), 0u);
}

TEST(ModifierDecay, SourceRemovalKeepsOnlyMatchingSourceOut) {
    // Mirror the removeBySource sweep on a single vector.
    std::vector<Modifier> mods{
        Modifier{kFieldA, TransformKind::ADD, 1.0f, IREntity::EntityId{1}, -1},
        Modifier{kFieldA, TransformKind::ADD, 2.0f, IREntity::EntityId{2}, -1},
        Modifier{kFieldA, TransformKind::ADD, 3.0f, IREntity::EntityId{1}, -1},
    };
    auto target = IREntity::EntityId{1};
    mods.erase(
        std::remove_if(
            mods.begin(),
            mods.end(),
            [&](const Modifier &m) { return m.source_ == target; }
        ),
        mods.end()
    );
    ASSERT_EQ(mods.size(), 1u);
    EXPECT_EQ(mods[0].source_, IREntity::EntityId{2});
    EXPECT_FLOAT_EQ(mods[0].param_, 2.0f);
}

// ---- Auto-sweep on entity destruction (pre-destroy hook integration) ----

class IRModifierAutoSweepTest : public testing::Test {
  protected:
    IRModifierAutoSweepTest()
        : m_entity_manager{} {
        // Mirror what registerResolverPipeline() wires up, without
        // creating the SystemManager-backed resolver systems (this test
        // only exercises the pre-destroy hook + sweep, not the resolver
        // pipeline). Stash the hook id so the destructor can unregister
        // it before the next test instance reinstalls one.
        m_hook_id =
            IREntity::getEntityManager().registerPreDestroyHook([](IREntity::EntityId destroyed) {
                IRPrefab::Modifier::removeBySource(destroyed);
            });
        // Register a scalar field explicitly so push() routes into the
        // scalar vector regardless of what other tests have populated
        // the global registry with first. Bare `FieldBindingId{1}`
        // relies on id 1 being scalar-typed, but the global registry
        // is shared across all tests — a vec3 / quat registration that
        // lands first in the suite's execution order would otherwise
        // make this push silently no-op.
        m_scalar_field = IRPrefab::Modifier::registerField("test.modifier_autosweep_scalar");
    }

    ~IRModifierAutoSweepTest() override {
        IREntity::getEntityManager().unregisterPreDestroyHook(m_hook_id);
    }

    IREntity::EntityManager m_entity_manager;
    IREntity::PreDestroyHookId m_hook_id{IREntity::kInvalidPreDestroyHookId};
    IRComponents::FieldBindingId m_scalar_field{IRComponents::kInvalidFieldId};
};

TEST_F(IRModifierAutoSweepTest, DestroyingSourceStripsModifiersFromTarget) {
    auto source = IREntity::createEntity();
    auto target = IREntity::createEntity(IRComponents::C_Modifiers{});

    IRPrefab::Modifier::push(target, m_scalar_field, TransformKind::ADD, 5.0f, source);
    auto &modsBefore = IREntity::getComponent<IRComponents::C_Modifiers>(target).modifiers_;
    ASSERT_EQ(modsBefore.size(), 1u);
    EXPECT_EQ(modsBefore[0].source_, source);

    m_entity_manager.destroyEntity(source);

    auto &modsAfter = IREntity::getComponent<IRComponents::C_Modifiers>(target).modifiers_;
    EXPECT_EQ(modsAfter.size(), 0u);
}

TEST_F(IRModifierAutoSweepTest, DestroyingSourceLeavesUnrelatedModifiersAlone) {
    auto sourceA = IREntity::createEntity();
    auto sourceB = IREntity::createEntity();
    auto target = IREntity::createEntity(IRComponents::C_Modifiers{});

    IRPrefab::Modifier::push(target, m_scalar_field, TransformKind::ADD, 5.0f, sourceA);
    IRPrefab::Modifier::push(target, m_scalar_field, TransformKind::ADD, 7.0f, sourceB);

    m_entity_manager.destroyEntity(sourceA);

    auto &mods = IREntity::getComponent<IRComponents::C_Modifiers>(target).modifiers_;
    ASSERT_EQ(mods.size(), 1u);
    EXPECT_EQ(mods[0].source_, sourceB);
    EXPECT_FLOAT_EQ(mods[0].param_, 7.0f);
}

TEST_F(IRModifierAutoSweepTest, DestroyingSourceStripsLambdaModifiers) {
    auto source = IREntity::createEntity();
    auto target = IREntity::createEntity(IRComponents::C_LambdaModifiers{});

    IRPrefab::Modifier::pushLambda(
        target,
        m_scalar_field,
        [](float v) { return v * 2.0f; },
        source
    );
    auto &lambdasBefore =
        IREntity::getComponent<IRComponents::C_LambdaModifiers>(target).modifiers_;
    ASSERT_EQ(lambdasBefore.size(), 1u);

    m_entity_manager.destroyEntity(source);

    auto &lambdasAfter = IREntity::getComponent<IRComponents::C_LambdaModifiers>(target).modifiers_;
    EXPECT_EQ(lambdasAfter.size(), 0u);
}

// ---- Lambda resolve system ---------------------------------------------------

class ModifierResolveLambdaSystem : public testing::Test {
  protected:
    // The global field registry is shared by every test in the binary; a
    // uniquely named field is scalar-typed whatever registered first.
    ModifierResolveLambdaSystem()
        : m_scalar_field{IRPrefab::Modifier::registerField("test.modifier_resolve_lambda_scalar")} {
    }

    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    FieldBindingId m_scalar_field;
};

TEST_F(ModifierResolveLambdaSystem, LambdaTransformsTheResolvedValue) {
    IRComponents::C_LambdaModifiers lambdas;
    lambdas.modifiers_.push_back(
        IRComponents::LambdaModifier{
            m_scalar_field,
            [](float v) { return v * v; },
            IREntity::kNullEntity,
            -1
        }
    );
    const auto entity = IREntity::createEntity(lambdas, C_ResolvedFields{});
    IREntity::getComponent<C_ResolvedFields>(entity).reset(m_scalar_field, 4.0f);

    m_system_manager.executeSystem(IRSystem::createSystem<IRSystem::MODIFIER_RESOLVE_LAMBDA>());

    EXPECT_FLOAT_EQ(IREntity::getComponent<C_ResolvedFields>(entity).get(m_scalar_field), 16.0f);
}

// ---- Lambda decay semantics (mirrors ModifierDecay above) -------------------
//
// LAMBDA_MODIFIER_DECAY shares the decrement-and-prune predicate with the
// structured-modifier decay path. These tests confirm the predicate behaves
// identically on LambdaModifier (which holds a std::function and is NOT
// trivially-copyable, so erase() also runs the captured callable's destructor).

TEST(LambdaModifierDecay, MinusOneSentinelIsKeptForever) {
    std::vector<IRComponents::LambdaModifier> lambdas;
    lambdas.push_back(mkLambda(kFieldA, [](float v) { return v + 1.0f; }, -1));
    decayOnce(lambdas);
    ASSERT_EQ(lambdas.size(), 1u);
    EXPECT_EQ(lambdas[0].ticksRemaining_, -1);
}

TEST(LambdaModifierDecay, ExactExpiryDropsAtZero) {
    std::vector<IRComponents::LambdaModifier> lambdas;
    lambdas.push_back(mkLambda(kFieldA, [](float v) { return v + 1.0f; }, 1));
    decayOnce(lambdas);
    EXPECT_EQ(lambdas.size(), 0u);
}

TEST(LambdaModifierDecay, SixtyTickLambdaExpiresAtSixty) {
    std::vector<IRComponents::LambdaModifier> lambdas;
    lambdas.push_back(mkLambda(kFieldA, [](float v) { return v + 1.0f; }, 60));
    for (int i = 0; i < 59; ++i) {
        decayOnce(lambdas);
        ASSERT_EQ(lambdas.size(), 1u) << "premature drop at tick " << i;
    }
    decayOnce(lambdas); // 60th tick decrements to 0 → drop
    EXPECT_EQ(lambdas.size(), 0u);
}

TEST(LambdaModifierDecay, MixedSentinelAndExpiringEntries) {
    std::vector<IRComponents::LambdaModifier> lambdas;
    lambdas.push_back(mkLambda(kFieldA, [](float v) { return v * 2.0f; }, -1));
    lambdas.push_back(mkLambda(kFieldB, [](float v) { return v + 5.0f; }, 2));
    lambdas.push_back(mkLambda(kFieldA, [](float v) { return v - 1.0f; }, -1));

    decayOnce(lambdas);
    ASSERT_EQ(lambdas.size(), 3u);
    EXPECT_EQ(lambdas[1].ticksRemaining_, 1);

    decayOnce(lambdas);
    ASSERT_EQ(lambdas.size(), 2u);
    EXPECT_EQ(lambdas[0].field_, kFieldA);
    EXPECT_EQ(lambdas[1].field_, kFieldA);
}

TEST(LambdaModifierDecay, DropRunsCapturedDestructor) {
    // Pruning must run the captured callable's destructor — std::function
    // can hold heap state. Captured shared_ptr witnesses use_count drop.
    auto witness = std::make_shared<int>(7);
    std::vector<IRComponents::LambdaModifier> lambdas;
    lambdas.push_back(
        mkLambda(kFieldA, [witness](float v) { return v + static_cast<float>(*witness); }, 1)
    );
    EXPECT_EQ(witness.use_count(), 2L); // one capture + outer

    decayOnce(lambdas);
    EXPECT_EQ(lambdas.size(), 0u);
    EXPECT_EQ(witness.use_count(), 1L); // capture released
}

// ---- upsertBySource: scalar -------------------------------------------------

class IRModifierScalarUpsertTest : public testing::Test {
  protected:
    IRModifierScalarUpsertTest()
        : m_entity_manager{} {
        m_field = IRPrefab::Modifier::registerField("test.upsert_scalar");
    }

    IREntity::EntityManager m_entity_manager;
    IRComponents::FieldBindingId m_field{IRComponents::kInvalidFieldId};
};

TEST_F(IRModifierScalarUpsertTest, FirstCallAppends) {
    auto source = IREntity::createEntity();
    auto target = IREntity::createEntity(IRComponents::C_Modifiers{});

    IRPrefab::Modifier::upsertBySource(
        target, m_field, TransformKind::ADD, 1.0f, source
    );

    auto &mods = IREntity::getComponent<IRComponents::C_Modifiers>(target).modifiers_;
    ASSERT_EQ(mods.size(), 1u);
    EXPECT_FLOAT_EQ(mods[0].param_, 1.0f);
    EXPECT_EQ(mods[0].ticksRemaining_, -1);
}

TEST_F(IRModifierScalarUpsertTest, SecondCallOverwrites) {
    auto source = IREntity::createEntity();
    auto target = IREntity::createEntity(IRComponents::C_Modifiers{});

    IRPrefab::Modifier::upsertBySource(
        target, m_field, TransformKind::ADD, 1.0f, source
    );
    IRPrefab::Modifier::upsertBySource(
        target, m_field, TransformKind::ADD, 9.0f, source
    );

    auto &mods = IREntity::getComponent<IRComponents::C_Modifiers>(target).modifiers_;
    ASSERT_EQ(mods.size(), 1u);
    EXPECT_FLOAT_EQ(mods[0].param_, 9.0f);
    EXPECT_EQ(mods[0].ticksRemaining_, -1);
}

TEST_F(IRModifierScalarUpsertTest, OverridesPriorTickRemaining) {
    auto source = IREntity::createEntity();
    auto target = IREntity::createEntity(IRComponents::C_Modifiers{});

    IRPrefab::Modifier::push(target, m_field, TransformKind::ADD, 1.0f, source, 1);
    ASSERT_EQ(IREntity::getComponent<IRComponents::C_Modifiers>(target).modifiers_.size(), 1u);

    IRPrefab::Modifier::upsertBySource(target, m_field, TransformKind::ADD, 5.0f, source);

    auto &mods = IREntity::getComponent<IRComponents::C_Modifiers>(target).modifiers_;
    ASSERT_EQ(mods.size(), 1u);
    EXPECT_EQ(mods[0].ticksRemaining_, -1);
    EXPECT_FLOAT_EQ(mods[0].param_, 5.0f);
}

// ---- upsertBySourceGlobal: scalar -------------------------------------------

class IRModifierGlobalScalarUpsertTest : public testing::Test {
  protected:
    IRModifierGlobalScalarUpsertTest()
        : m_entity_manager{} {
        IREntity::singletonEntity<IRComponents::C_GlobalModifiers>();
        m_field = IRPrefab::Modifier::registerField("test.upsert_global_scalar");
    }

    IREntity::EntityManager m_entity_manager;
    IRComponents::FieldBindingId m_field{IRComponents::kInvalidFieldId};
};

TEST_F(IRModifierGlobalScalarUpsertTest, FirstCallAppends) {
    auto source = IREntity::createEntity();

    IRPrefab::Modifier::upsertBySourceGlobal(m_field, TransformKind::ADD, 3.0f, source);

    auto &c = IREntity::getComponent<IRComponents::C_GlobalModifiers>(
        IRPrefab::Modifier::globalsEntity()
    );
    ASSERT_EQ(c.modifiers_.size(), 1u);
    EXPECT_FLOAT_EQ(c.modifiers_[0].param_, 3.0f);
    EXPECT_EQ(c.modifiers_[0].ticksRemaining_, -1);
}

TEST_F(IRModifierGlobalScalarUpsertTest, SecondCallOverwrites) {
    auto source = IREntity::createEntity();

    IRPrefab::Modifier::upsertBySourceGlobal(m_field, TransformKind::ADD, 3.0f, source);
    IRPrefab::Modifier::upsertBySourceGlobal(m_field, TransformKind::ADD, 7.0f, source);

    auto &c = IREntity::getComponent<IRComponents::C_GlobalModifiers>(
        IRPrefab::Modifier::globalsEntity()
    );
    ASSERT_EQ(c.modifiers_.size(), 1u);
    EXPECT_FLOAT_EQ(c.modifiers_[0].param_, 7.0f);
    EXPECT_EQ(c.modifiers_[0].ticksRemaining_, -1);
}

// ---- upsertBySourceInPlace: scalar ------------------------------------------

TEST(ModifierUpsertInPlaceScalar, RepeatedCallStaysSizeOne) {
    IRComponents::C_Modifiers mods;
    constexpr IRComponents::FieldBindingId kField{7};
    auto source = IREntity::EntityId{42};

    for (int i = 0; i < 100; ++i) {
        IRPrefab::Modifier::upsertBySourceInPlace(
            mods, kField, IRComponents::TransformKind::ADD, static_cast<float>(i), source
        );
    }

    ASSERT_EQ(mods.modifiers_.size(), 1u);
    EXPECT_FLOAT_EQ(mods.modifiers_[0].param_, 99.0f);
    EXPECT_EQ(mods.modifiers_[0].ticksRemaining_, -1);
}

// ---- Resolver pipeline registration ------------------------------------------

TEST(ModifierResolverPipeline, RegistersAgainInASecondWorld) {
    for (int world = 0; world < 2; ++world) {
        IREntity::EntityManager entityManager;
        IRSystem::SystemManager systemManager;
        IRPrefab::Modifier::registerResolverPipeline();
        EXPECT_NE(IRSystem::findSystem(IRSystem::MODIFIER_DECAY), IRSystem::kNullSystemId);
    }
}

#ifndef IR_RELEASE
TEST(ModifierResolverPipeline, SecondCallInOneWorldAsserts) {
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;
    IRPrefab::Modifier::registerResolverPipeline();

    EXPECT_THROW(IRPrefab::Modifier::registerResolverPipeline(), std::runtime_error);
}
#endif

} // namespace
