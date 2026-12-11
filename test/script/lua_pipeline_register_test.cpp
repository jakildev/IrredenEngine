#include <gtest/gtest.h>

#include <irreden/common/components/component_local_transform.hpp>
#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/components/component_modifiers_lua.hpp>
#include <irreden/common/modifier.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/system/system_manager.hpp>
#include <irreden/time/time_manager.hpp>
#include <irreden/update/systems/system_lifetime.hpp>

#include <string>

namespace {

using IRComponents::C_LambdaModifiers;
using IRComponents::C_Modifiers;
using IRComponents::C_ResolvedFields;
using IRComponents::FieldBindingId;
using IRComponents::kInvalidFieldId;
using IRComponents::TransformKind;
using IREntity::EntityId;

// The Lua state must outlive managers that may own captured sol::function
// references. See test/CLAUDE.md §"Lua seam tests".
class LuaPipelineRegisterTest : public testing::Test {
  protected:
    LuaPipelineRegisterTest()
        : m_lua{}
        , m_entity_manager{}
        , m_system_manager{} {
        m_lua.bindLuaDrivenEcs();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

// ---- IRTime / IRSystem.SystemName enum ------------------------------------

TEST_F(LuaPipelineRegisterTest, IRTimeEventsBound) {
    auto &lua = m_lua.lua();
    EXPECT_EQ(lua.script("return IRTime.UPDATE").get<int>(), static_cast<int>(IRTime::UPDATE));
    EXPECT_EQ(lua.script("return IRTime.RENDER").get<int>(), static_cast<int>(IRTime::RENDER));
    EXPECT_EQ(lua.script("return IRTime.INPUT").get<int>(), static_cast<int>(IRTime::INPUT));
    EXPECT_EQ(lua.script("return IRTime.START").get<int>(), static_cast<int>(IRTime::START));
    EXPECT_EQ(lua.script("return IRTime.END").get<int>(), static_cast<int>(IRTime::END));
}

TEST_F(LuaPipelineRegisterTest, SystemNameEnumBound) {
    auto &lua = m_lua.lua();
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.LIFETIME").get<int>(),
        static_cast<int>(IRSystem::LIFETIME)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.MODIFIER_DECAY").get<int>(),
        static_cast<int>(IRSystem::MODIFIER_DECAY)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.FRAMEBUFFER_TO_SCREEN").get<int>(),
        static_cast<int>(IRSystem::FRAMEBUFFER_TO_SCREEN)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.GUI_CANVAS_TO_SCREEN").get<int>(),
        static_cast<int>(IRSystem::GUI_CANVAS_TO_SCREEN)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.FRAMEBUFFER_GLITCH").get<int>(),
        static_cast<int>(IRSystem::FRAMEBUFFER_GLITCH)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.IMAGE_TO_FRAMEBUFFER").get<int>(),
        static_cast<int>(IRSystem::IMAGE_TO_FRAMEBUFFER)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.TRIXEL_GLITCH").get<int>(),
        static_cast<int>(IRSystem::TRIXEL_GLITCH)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.FRAMEBUFFER_POST_EFFECTS").get<int>(),
        static_cast<int>(IRSystem::FRAMEBUFFER_POST_EFFECTS)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.PROPAGATE_CANVAS_PARTS").get<int>(),
        static_cast<int>(IRSystem::PROPAGATE_CANVAS_PARTS)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.CANVAS_RESIDENCY").get<int>(),
        static_cast<int>(IRSystem::CANVAS_RESIDENCY)
    );
    EXPECT_EQ(
        lua.script("return IRSystem.SystemName.PERF_HUD").get<int>(),
        static_cast<int>(IRSystem::PERF_HUD)
    );
}

TEST_F(LuaPipelineRegisterTest, WidgetRenderSystemNamesBound) {
    struct Row {
        const char *name_;
        IRSystem::SystemName value_;
    };
#define IR_WIDGET_ROW(name)                                                                        \
    Row {                                                                                          \
        #name, IRSystem::name                                                                      \
    }
    const Row rows[] = {
        IR_WIDGET_ROW(WIDGET_RENDER_PANEL),
        IR_WIDGET_ROW(WIDGET_RENDER_LABEL),
        IR_WIDGET_ROW(WIDGET_RENDER_BUTTON),
        IR_WIDGET_ROW(WIDGET_RENDER_SLIDER),
        IR_WIDGET_ROW(WIDGET_RENDER_CHECKBOX),
        IR_WIDGET_ROW(WIDGET_RENDER_LIST),
        IR_WIDGET_ROW(WIDGET_RENDER_DROPDOWN),
        IR_WIDGET_ROW(WIDGET_RENDER_RADIO),
        IR_WIDGET_ROW(WIDGET_RENDER_TEXT_INPUT),
        IR_WIDGET_ROW(WIDGET_RENDER_NUMBER_FIELD),
        IR_WIDGET_ROW(WIDGET_RENDER_SCROLL),
        IR_WIDGET_ROW(WIDGET_RENDER_COLOR_SWATCH),
        IR_WIDGET_ROW(WIDGET_RENDER_IMAGE),
        IR_WIDGET_ROW(WIDGET_RENDER_SPLITTER),
        IR_WIDGET_ROW(WIDGET_RENDER_DOCK_PREVIEW),
        IR_WIDGET_ROW(WIDGET_RENDER_HINTS),
    };
#undef IR_WIDGET_ROW
    sol::table names = m_lua.lua()["IRSystem"]["SystemName"];
    for (const Row &row : rows) {
        const sol::optional<int> bound = names[row.name_];
        ASSERT_TRUE(bound.has_value()) << row.name_;
        EXPECT_EQ(*bound, static_cast<int>(row.value_)) << row.name_;
    }
}

// ---- IRComponent.C_Name handle (C++ component handle exposure) -----------

TEST_F(LuaPipelineRegisterTest, CppComponentHandleAvailableAfterRegisterType) {
    m_lua.registerTypeFromTraits<IRComponents::C_LocalTransform>();
    auto &lua = m_lua.lua();
    // Handle table should exist with a non-zero componentId.
    auto tableResult = lua.safe_script(
        "return type(IRComponent.C_LocalTransform) == 'table'",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(tableResult.valid()) << tableResult.get<sol::error>().what();
    EXPECT_TRUE(tableResult.get<bool>());

    auto idResult = lua.safe_script(
        "return (IRComponent.C_LocalTransform.componentId or 0) ~= 0",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(idResult.valid());
    EXPECT_TRUE(idResult.get<bool>());

    // The handle should be usable directly in a components list.
    auto sysResult = lua.safe_script(
        R"(
        local sysId = IRSystem.registerSystem({
            name = "HandleTestSys",
            components = { IRComponent.C_LocalTransform },
            tick = function(arch) end,
        })
        return type(sysId) == "number"
    )",
        sol::script_pass_on_error
    );
    if (!sysResult.valid()) {
        sol::error err = sysResult;
        FAIL() << err.what();
    }
    EXPECT_TRUE(sysResult.get<bool>());
}

// ---- registerPrefabSystem + IRSystem.systemId -----------------------------

TEST_F(LuaPipelineRegisterTest, SystemIdReturnsCachedPrefabSystemId) {
    const IRSystem::SystemId expected = m_lua.registerPrefabSystem<IRSystem::LIFETIME>();
    auto &lua = m_lua.lua();
    const auto actual =
        lua.script("return IRSystem.systemId(IRSystem.SystemName.LIFETIME)").get<lua_Integer>();
    EXPECT_EQ(static_cast<IRSystem::SystemId>(actual), expected);
}

TEST_F(LuaPipelineRegisterTest, SystemIdRaisesForUnregisteredName) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "return IRSystem.systemId(IRSystem.SystemName.LIFETIME)",
        sol::script_pass_on_error
    );
    EXPECT_FALSE(result.valid());
}

TEST_F(LuaPipelineRegisterTest, RegisterPrefabSystemIsIdempotent) {
    const auto first = m_lua.registerPrefabSystem<IRSystem::LIFETIME>();
    const auto second = m_lua.registerPrefabSystem<IRSystem::LIFETIME>();
    EXPECT_EQ(first, second);
}

// ---- IRSystem.findSystem (SystemManager registry) --------------------------

TEST_F(LuaPipelineRegisterTest, FindSystemReturnsTheRegisteredId) {
    const IRSystem::SystemId expected = m_lua.registerPrefabSystem<IRSystem::LIFETIME>();
    auto result = m_lua.lua().safe_script(
        "return IRSystem.findSystem(IRSystem.SystemName.LIFETIME)",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_EQ(static_cast<IRSystem::SystemId>(result.get<lua_Integer>()), expected);
}

// A C++ runner built the stage itself with no `registerPrefabSystem*` call:
// `systemId` and `findSystem` both read the `SystemManager` registry, so both
// resolve it to the id `createSystem` returned.
TEST_F(LuaPipelineRegisterTest, SystemIdAndFindSystemResolveASystemCreatedWithoutAMirrorCall) {
    const IRSystem::SystemId expected = IRSystem::createSystem<IRSystem::LIFETIME>();
    auto &lua = m_lua.lua();

    auto viaSystemId = lua.safe_script(
        "return IRSystem.systemId(IRSystem.SystemName.LIFETIME)",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(viaSystemId.valid()) << sol::error{viaSystemId}.what();
    EXPECT_EQ(static_cast<IRSystem::SystemId>(viaSystemId.get<lua_Integer>()), expected);

    auto viaRegistry = lua.safe_script(
        "return IRSystem.findSystem(IRSystem.SystemName.LIFETIME)",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(viaRegistry.valid()) << sol::error{viaRegistry}.what();
    EXPECT_EQ(static_cast<IRSystem::SystemId>(viaRegistry.get<lua_Integer>()), expected);

    // registerPrefabSystem after a direct create returns the registered id
    // rather than creating a duplicate.
    EXPECT_EQ(m_lua.registerPrefabSystem<IRSystem::LIFETIME>(), expected);
}

TEST_F(LuaPipelineRegisterTest, FindSystemReturnsNilForAnUnregisteredName) {
    auto result = m_lua.lua().safe_script(
        R"(
        return IRSystem.findSystem(IRSystem.SystemName.TRIXEL_TO_FRAMEBUFFER) == nil,
               IRSystem.findSystem(IRSystem.SystemName.NULL_SYSTEM) == nil,
               IRSystem.findSystem(IRSystem.SystemName.FRAMEBUFFER_GLITCH) == nil
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_TRUE(result.get<bool>(0));
    EXPECT_TRUE(result.get<bool>(1));
    EXPECT_TRUE(result.get<bool>(2));
}

TEST_F(LuaPipelineRegisterTest, FindSystemRaisesForAValueThatIsNotASystemName) {
    auto &lua = m_lua.lua();
    lua["g_pastLast"] = static_cast<lua_Integer>(IRSystem::TEST_CADENCE_SPEC_DEFAULT) + 1;
    const char *badCalls[] = {
        "IRSystem.findSystem(IRSystem.SystemName.NO_SUCH_SYSTEM)",
        "IRSystem.findSystem(nil)",
        "IRSystem.findSystem('LIFETIME')",
        "IRSystem.findSystem('1')",
        "IRSystem.findSystem(1.5)",
        "IRSystem.findSystem(0/0)",
        "IRSystem.findSystem(-1)",
        "IRSystem.findSystem(g_pastLast)",
    };
    for (const char *call : badCalls) {
        auto result = lua.safe_script(call, sol::script_pass_on_error);
        ASSERT_FALSE(result.valid()) << call;
        const std::string message = sol::error{result}.what();
        EXPECT_NE(message.find("IRSystem.findSystem"), std::string::npos) << message;
    }

    // Positive control: both ends of the range are accepted, so the rejections
    // above are about the argument rather than the call.
    lua["g_last"] = static_cast<lua_Integer>(IRSystem::TEST_CADENCE_SPEC_DEFAULT);
    auto last = lua.safe_script(
        "return IRSystem.findSystem(g_last) == nil and IRSystem.findSystem(0) == nil",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(last.valid()) << sol::error{last}.what();
    EXPECT_TRUE(last.get<bool>());
}

// ---- registerPipeline: mixed prefab + Lua system ---------------------------

TEST_F(LuaPipelineRegisterTest, RegisterPipelineAcceptsMixedSystemIds) {
    m_lua.registerPrefabSystem<IRSystem::LIFETIME>();
    auto &lua = m_lua.lua();
    // Use a Lua-defined component so the test fixture doesn't need a
    // creation-style lua_component_pack with `C_LocalTransform` registered.
    auto result = lua.safe_script(
        R"(
        local Marker = IRComponent.register("PipelineMarker", { count = 0 })
        local luaSysId = IRSystem.registerSystem({
            name = "PipelineTestLuaSys",
            components = { Marker },
            tick = function(arch) end,
        })
        IRSystem.registerPipeline(IRTime.UPDATE, {
            IRSystem.systemId(IRSystem.SystemName.LIFETIME),
            luaSysId,
        })
        return true
    )",
        sol::script_pass_on_error
    );
    // Expectation: pipeline registration succeeds; we don't assert a
    // particular execution order here because the systemmanager-side
    // execution test would require driving the game loop. The end-to-end
    // demo (creations/demos/lua_pipeline_demo) covers loop integration.
    if (!result.valid()) {
        sol::error err = result;
        FAIL() << err.what();
    } else {
        EXPECT_TRUE(result.get<bool>());
    }
}

// ---- IRModifier.Transform enum --------------------------------------------

TEST_F(LuaPipelineRegisterTest, ModifierTransformEnumBound) {
    auto &lua = m_lua.lua();
    EXPECT_EQ(
        lua.script("return IRModifier.Transform.ADD").get<int>(),
        static_cast<int>(TransformKind::ADD)
    );
    EXPECT_EQ(
        lua.script("return IRModifier.Transform.MULTIPLY").get<int>(),
        static_cast<int>(TransformKind::MULTIPLY)
    );
    EXPECT_EQ(
        lua.script("return IRModifier.Transform.SET").get<int>(),
        static_cast<int>(TransformKind::SET)
    );
    EXPECT_EQ(
        lua.script("return IRModifier.Transform.CLAMP_MIN").get<int>(),
        static_cast<int>(TransformKind::CLAMP_MIN)
    );
    EXPECT_EQ(
        lua.script("return IRModifier.Transform.CLAMP_MAX").get<int>(),
        static_cast<int>(TransformKind::CLAMP_MAX)
    );
    EXPECT_EQ(
        lua.script("return IRModifier.Transform.OVERRIDE").get<int>(),
        static_cast<int>(TransformKind::OVERRIDE)
    );
}

// ---- registerField + fieldId ----------------------------------------------

TEST_F(LuaPipelineRegisterTest, RegisterFieldRoundTripsByName) {
    auto &lua = m_lua.lua();
    auto registered =
        lua.script("return IRModifier.registerField('lua.pipeline.test.alpha')").get<lua_Integer>();
    EXPECT_GT(registered, 0);

    auto looked =
        lua.script("return IRModifier.fieldId('lua.pipeline.test.alpha')").get<lua_Integer>();
    EXPECT_EQ(looked, registered);

    auto missing = lua.script("return IRModifier.fieldId('lua.pipeline.test.never.registered')")
                       .get<lua_Integer>();
    EXPECT_EQ(missing, static_cast<lua_Integer>(kInvalidFieldId));
}

// ---- IRModifier.add against a Lua-typed component (the plan's claim) ------

TEST_F(LuaPipelineRegisterTest, AddMultiplyHalvesResolvedFieldFromLua) {
    // Use a test-unique component name so the global field registry
    // (process-lifetime singleton; each `IRComponent.register` call
    // appends to it without dedup) doesn't accumulate duplicate
    // "Hp.current" entries across the test suite. The plan's
    // verification example uses `Hp.current`; this test runs the same
    // mechanism under `T102Hp.current` to keep cross-test isolation.
    auto &lua = m_lua.lua();
    auto setup = lua.safe_script(
        R"(
        local Hp = IRComponent.register("T102Hp", { current = 100 })
        return Hp.fields.current.bindingId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(setup.valid()) << "T102Hp registration failed";
    const auto fieldId = static_cast<FieldBindingId>(setup.get<lua_Integer>());
    EXPECT_NE(fieldId, kInvalidFieldId);

    const EntityId entity = IREntity::createEntity(C_Modifiers{});
    lua["g_entity"] = static_cast<lua_Integer>(entity);

    // Lua applies the canonical `IRModifier.add(entity, "T102Hp.current",
    // { transform = MULTIPLY, value = 0.5 })` (plan's verification with
    // a test-unique field name).
    auto add = lua.safe_script(
        R"(
        IRModifier.add(g_entity, "T102Hp.current", {
            transform = IRModifier.Transform.MULTIPLY,
            value = 0.5,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(add.valid()) << "IRModifier.add failed";

    // applyToField shares the resolver evaluator with the pipeline; if
    // base 100 composes to 50 here, C_ResolvedFields would carry the
    // same value after the resolver tick (the plan's "halved value"
    // claim). Verifying the composition without driving the loop keeps
    // this an isolated unit test; the demo creation covers the loop
    // integration.
    const float resolved = IRPrefab::Modifier::applyToField(entity, fieldId, 100.0f);
    EXPECT_FLOAT_EQ(resolved, 50.0f);

    // The Lua-side `IRModifier.applyToField` mirrors the C++ surface and
    // should report the same composed value.
    auto fromLua = lua.script("return IRModifier.applyToField(g_entity, 'T102Hp.current', 100.0)")
                       .get<float>();
    EXPECT_FLOAT_EQ(fromLua, 50.0f);
}

// ---- IRModifier vec3 surface ----------------------------------------------

TEST_F(LuaPipelineRegisterTest, AddVec3ComposesPerAxisFromLua) {
    auto &lua = m_lua.lua();
    const EntityId entity = IREntity::createEntity(C_Modifiers{});
    lua["g_entity"] = static_cast<lua_Integer>(entity);

    auto setup = lua.safe_script(
        R"(
        local field = IRModifier.registerFieldVec3("lua.test.bob_offset")
        IRModifier.addVec3(g_entity, field, {
            transform = IRModifier.Transform.ADD,
            value = { x = 1.0, y = 2.0, z = 3.0 },
        })
        return field
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(setup.valid()) << "addVec3 setup failed";
    const auto fieldId = static_cast<FieldBindingId>(setup.get<lua_Integer>());

    const IRMath::vec3 base{10.0f, 10.0f, 10.0f};
    const IRMath::vec3 resolved = IRPrefab::Modifier::applyToFieldVec3(entity, fieldId, base);
    EXPECT_FLOAT_EQ(resolved.x, 11.0f);
    EXPECT_FLOAT_EQ(resolved.y, 12.0f);
    EXPECT_FLOAT_EQ(resolved.z, 13.0f);
}

TEST_F(LuaPipelineRegisterTest, AddVec3AgainstScalarFieldIsNoOp) {
    auto &lua = m_lua.lua();
    const EntityId entity = IREntity::createEntity(C_Modifiers{});
    lua["g_entity"] = static_cast<lua_Integer>(entity);

    auto result = lua.safe_script(
        R"(
        local scalarField = IRModifier.registerField("lua.test.cross_typed_scalar")
        IRModifier.addVec3(g_entity, scalarField, {
            transform = IRModifier.Transform.ADD,
            value = { x = 1.0, y = 2.0, z = 3.0 },
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << "addVec3 raised on scalar-typed field";

    // Neither vector should have an entry — the wrong-type push was a no-op.
    const auto &c = IREntity::getComponent<C_Modifiers>(entity);
    EXPECT_EQ(c.modifiers_.size(), 0u);
    EXPECT_EQ(c.modifiersVec3_.size(), 0u);
}

TEST_F(LuaPipelineRegisterTest, AddRejectsUnknownFieldName) {
    auto &lua = m_lua.lua();
    const EntityId entity = IREntity::createEntity(C_Modifiers{});
    lua["g_entity"] = static_cast<lua_Integer>(entity);
    auto result = lua.safe_script(
        R"(
        IRModifier.add(g_entity, "no.such.field", {
            transform = IRModifier.Transform.ADD,
            value = 1.0,
        })
    )",
        sol::script_pass_on_error
    );
    EXPECT_FALSE(result.valid());
}

TEST_F(LuaPipelineRegisterTest, ModifierScalarTransformsComposeFromLua) {
    auto &lua = m_lua.lua();
    const FieldBindingId field =
        IRPrefab::Modifier::registerField("lua.pipeline.scalar.transforms");
    lua["g_field"] = static_cast<lua_Integer>(field);

    const auto compose = [&](TransformKind transform, float value, float base) {
        const EntityId entity = IREntity::createEntity(C_Modifiers{});
        lua["g_entity"] = static_cast<lua_Integer>(entity);
        lua["g_transform"] = static_cast<lua_Integer>(transform);
        lua["g_value"] = value;
        lua["g_base"] = base;
        auto result = lua.safe_script(
            R"(
            IRModifier.add(g_entity, g_field, {
                transform = g_transform,
                value = g_value,
                source = g_entity,
            })
            return IRModifier.applyToField(g_entity, g_field, g_base)
        )",
            sol::script_pass_on_error
        );
        EXPECT_TRUE(result.valid()) << (result.valid() ? "" : sol::error{result}.what());
        return result.valid() ? result.get<float>() : 0.0f;
    };

    EXPECT_FLOAT_EQ(compose(TransformKind::ADD, 5.0f, 10.0f), 15.0f);
    EXPECT_FLOAT_EQ(compose(TransformKind::SET, 99.0f, 1.0f), 99.0f);
    EXPECT_FLOAT_EQ(compose(TransformKind::CLAMP_MIN, 20.0f, 5.0f), 20.0f);
    EXPECT_FLOAT_EQ(compose(TransformKind::CLAMP_MAX, 8.0f, 100.0f), 8.0f);
    EXPECT_FLOAT_EQ(compose(TransformKind::OVERRIDE, 42.0f, 1.0f), 42.0f);
}

TEST_F(LuaPipelineRegisterTest, ModifierRemoveBySourceRestoresBaseValue) {
    auto &lua = m_lua.lua();
    const FieldBindingId field = IRPrefab::Modifier::registerField("lua.pipeline.remove.source");
    const EntityId target = IREntity::createEntity(C_Modifiers{});
    const EntityId source = IREntity::createEntity();
    lua["g_field"] = static_cast<lua_Integer>(field);
    lua["g_target"] = static_cast<lua_Integer>(target);
    lua["g_source"] = static_cast<lua_Integer>(source);

    auto result = lua.safe_script(
        R"(
        IRModifier.add(g_target, g_field, {
            transform = IRModifier.Transform.ADD,
            value = 100.0,
            source = g_source,
        })
        local before = IRModifier.applyToField(g_target, g_field, 3.0)
        IRModifier.removeBySource(g_source)
        local after = IRModifier.applyToField(g_target, g_field, 3.0)
        return before, after
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_FLOAT_EQ(result.get<float>(0), 103.0f);
    EXPECT_FLOAT_EQ(result.get<float>(1), 3.0f);
}

TEST_F(LuaPipelineRegisterTest, ModifierLambdaIsStoredAndCallable) {
    auto &lua = m_lua.lua();
    const FieldBindingId field = IRPrefab::Modifier::registerField("lua.pipeline.lambda");
    const EntityId entity = IREntity::createEntity(C_Modifiers{}, C_LambdaModifiers{});
    lua["g_field"] = static_cast<lua_Integer>(field);
    lua["g_entity"] = static_cast<lua_Integer>(entity);

    auto result = lua.safe_script(
        R"(
        IRModifier.addLambda(g_entity, g_field, function(base)
            return base * 2.0
        end, { source = g_entity })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();

    const auto &modifiers = IREntity::getComponent<C_LambdaModifiers>(entity).modifiers_;
    ASSERT_EQ(modifiers.size(), 1u);
    EXPECT_EQ(modifiers[0].field_, field);
    EXPECT_EQ(modifiers[0].source_, entity);
    EXPECT_FLOAT_EQ(modifiers[0].fn_(5.0f), 10.0f);
}

TEST_F(LuaPipelineRegisterTest, ModifierGlobalAddCreatesExpectedRecord) {
    auto &lua = m_lua.lua();
    const FieldBindingId field = IRPrefab::Modifier::registerField("lua.pipeline.global");
    const EntityId globals = IREntity::singletonEntity<IRComponents::C_GlobalModifiers>();
    lua["g_field"] = static_cast<lua_Integer>(field);

    auto result = lua.safe_script(
        R"(
        IRModifier.addGlobal(g_field, {
            transform = IRModifier.Transform.ADD,
            value = 5.0,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();

    const auto &modifiers =
        IREntity::getComponent<IRComponents::C_GlobalModifiers>(globals).modifiers_;
    ASSERT_EQ(modifiers.size(), 1u);
    EXPECT_EQ(modifiers[0].field_, field);
    EXPECT_FLOAT_EQ(modifiers[0].param_, 5.0f);
    EXPECT_EQ(modifiers[0].kind_, TransformKind::ADD);
}

class ModifierLuaReflectionDecayTest : public testing::Test {
  protected:
    ModifierLuaReflectionDecayTest() {
        m_lua.bindLuaDrivenEcs();
        m_lua.registerTypeFromTraits<IRComponents::Modifier>();
        m_lua.registerTypeFromTraits<C_Modifiers>();
        m_field_id = IRPrefab::Modifier::registerField("lua.reflection.decay");
        m_entity = IREntity::createEntity(C_Modifiers{});
        m_lua.lua()["testField"] = static_cast<lua_Integer>(m_field_id);
        m_system_manager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::MODIFIER_DECAY>()}
        );
    }

    void pass() {
        m_system_manager.executePipeline(IRTime::Events::UPDATE);
    }

    static bool decayArmed() {
        return IRPrefab::Modifier::detail::globalFieldRegistry().decayArmed();
    }

    C_Modifiers &mods() {
        return IREntity::getComponent<C_Modifiers>(m_entity);
    }

    IRScript::LuaScript m_lua;
    IRTime::TimeManager m_time_manager;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    FieldBindingId m_field_id = 0;
    EntityId m_entity = 0;
};

TEST_F(ModifierLuaReflectionDecayTest, ModifierAddedThroughVectorExpires) {
    pass();
    ASSERT_FALSE(decayArmed());

    m_lua.lua()["mods"] = &mods();
    m_lua.lua()["stray"] =
        IRComponents::Modifier{m_field_id, TransformKind::ADD, 1.0f, IREntity::kNullEntity, 3};
    auto result = m_lua.lua().safe_script("mods.modifiers:add(stray)");
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    ASSERT_EQ(mods().modifiers_.size(), 1u);
    EXPECT_EQ(mods().modifiers_[0].ticksRemaining_, 3);
    EXPECT_TRUE(decayArmed());

    pass();
    pass();
    EXPECT_EQ(mods().modifiers_.size(), 1u);
    pass();
    EXPECT_TRUE(mods().modifiers_.empty());
    EXPECT_FALSE(decayArmed());
}

TEST_F(ModifierLuaReflectionDecayTest, ModifierWrittenThroughRetainedVectorExpires) {
    const char *const writes[] = {
        "held:add(stray)",
        "held[#held + 1] = stray",
        "held:insert(1, stray)",
    };
    m_lua.lua()["mods"] = &mods();
    m_lua.lua()["stray"] =
        IRComponents::Modifier{m_field_id, TransformKind::ADD, 1.0f, IREntity::kNullEntity, 2};
    for (const char *write : writes) {
        SCOPED_TRACE(write);
        auto held = m_lua.lua().safe_script("held = mods.modifiers");
        ASSERT_TRUE(held.valid()) << sol::error{held}.what();
        pass();
        ASSERT_FALSE(decayArmed());

        auto result = m_lua.lua().safe_script(write);
        ASSERT_TRUE(result.valid()) << sol::error{result}.what();
        ASSERT_EQ(mods().modifiers_.size(), 1u);
        EXPECT_TRUE(decayArmed());

        pass();
        EXPECT_EQ(mods().modifiers_.size(), 1u);
        pass();
        EXPECT_TRUE(mods().modifiers_.empty());
        EXPECT_FALSE(decayArmed());
    }
}

TEST_F(ModifierLuaReflectionDecayTest, ReadingTheVectorDoesNotArm) {
    IRPrefab::Modifier::upsertBySource(
        m_entity,
        m_field_id,
        TransformKind::ADD,
        1.0f,
        IREntity::kNullEntity
    );
    pass();
    ASSERT_FALSE(decayArmed());

    m_lua.lua()["mods"] = &mods();
    auto result =
        m_lua.lua().safe_script("local v = mods.modifiers; return #v + v[1].ticksRemaining");
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_EQ(result.get<int>(), 0);
    EXPECT_FALSE(decayArmed());
}

TEST_F(ModifierLuaReflectionDecayTest, LifetimeWrittenOnHeldEntryExpires) {
    IRPrefab::Modifier::upsertBySource(
        m_entity,
        m_field_id,
        TransformKind::ADD,
        1.0f,
        IREntity::kNullEntity
    );
    pass();
    ASSERT_FALSE(decayArmed());

    m_lua.lua()["entry"] = &mods().modifiers_[0];
    auto result = m_lua.lua().safe_script("entry.ticksRemaining = 2");
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_TRUE(decayArmed());

    pass();
    EXPECT_EQ(mods().modifiers_.size(), 1u);
    pass();
    EXPECT_TRUE(mods().modifiers_.empty());
    EXPECT_FALSE(decayArmed());
}

TEST_F(ModifierLuaReflectionDecayTest, SteadyLifetimeWriteDoesNotArm) {
    IRPrefab::Modifier::upsertBySource(
        m_entity,
        m_field_id,
        TransformKind::ADD,
        1.0f,
        IREntity::kNullEntity
    );
    pass();
    ASSERT_FALSE(decayArmed());

    m_lua.lua()["entry"] = &mods().modifiers_[0];
    auto result = m_lua.lua().safe_script("entry.ticksRemaining = -1; return entry.ticksRemaining");
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_EQ(result.get<int>(), -1);
    EXPECT_FALSE(decayArmed());
}

// ---- IRSystem.appendSystem / insertSystemBefore/After ----------------
//
// The gap these close: a runtime whose C++ pipeline is built before
// main.lua runs (the midi runtime) had no way for Lua to add a system
// without `registerPipeline` REPLACING — and double-creating — the
// already-registered C++ systems. appendSystem composes onto the live
// pipeline instead.

TEST_F(LuaPipelineRegisterTest, AppendSystemComposesOntoPreBuiltPipeline) {
    // A C++ prefab system is registered into UPDATE *before* the script
    // runs (simulating initSystems()); a Lua-authored system then joins
    // via IRSystem.appendSystem. The C++ system must survive.
    const IRSystem::SystemId lifetime = m_lua.registerPrefabSystem<IRSystem::LIFETIME>();
    auto &lua = m_lua.lua();

    auto result = lua.safe_script(
        R"(
        -- "Pre-built C++ pipeline" (one prefab system).
        IRSystem.registerPipeline(IRTime.UPDATE, {
            IRSystem.systemId(IRSystem.SystemName.LIFETIME),
        })
        -- Lua-authored system appended afterward.
        local Marker = IRComponent.register("AppendMarker", { dummy = 0 })
        local luaSys = IRSystem.registerSystem({
            name = "AppendedLuaSys",
            components = { Marker },
            tick = function(arch) end,
        })
        IRSystem.appendSystem(IRTime.UPDATE, luaSys)
        return luaSys
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    const auto luaSys = static_cast<IRSystem::SystemId>(result.get<lua_Integer>());

    // The pre-built C++ system survived AND the Lua system was appended.
    const auto &groups = m_system_manager.getPipelineGroups(IRTime::Events::UPDATE);
    ASSERT_EQ(groups.size(), 2u);
    ASSERT_EQ(groups[0].size(), 1u);
    ASSERT_EQ(groups[1].size(), 1u);
    EXPECT_EQ(groups[0][0], lifetime);
    EXPECT_EQ(groups[1][0], luaSys);
}

TEST_F(LuaPipelineRegisterTest, AppendedLuaSystemTicksAlongsidePreBuiltPipeline) {
    // Prove the appended Lua system actually RUNS in the live pipeline —
    // not just that the group structure looks right. A Lua global is
    // bumped once per archetype tick of the appended system.
    m_lua.registerPrefabSystem<IRSystem::LIFETIME>();
    auto &lua = m_lua.lua();
    lua["g_appendTickCount"] = 0;

    auto setup = lua.safe_script(
        R"(
        Marker = IRComponent.register("AppendTickMarker", { dummy = 0 })
        IRSystem.registerPipeline(IRTime.UPDATE, {
            IRSystem.systemId(IRSystem.SystemName.LIFETIME),
        })
        local sys = IRSystem.registerSystem({
            name = "AppendTickSys",
            components = { Marker },
            tick = function(arch)
                g_appendTickCount = g_appendTickCount + 1
            end,
        })
        IRSystem.appendSystem(IRTime.UPDATE, sys)
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(setup.valid()) << sol::error{setup}.what();

    // An entity in the Marker archetype so the appended system body fires.
    const EntityId entity = IREntity::createEntity(C_Modifiers{});
    lua["g_entity"] = static_cast<lua_Integer>(entity);
    auto attach = lua.safe_script(
        "IREntity.addLuaComponent(LuaEntity.new(g_entity), Marker)",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(attach.valid()) << sol::error{attach}.what();

    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    EXPECT_EQ(lua["g_appendTickCount"].get<int>(), 1);
}

TEST_F(LuaPipelineRegisterTest, InsertSystemBeforeViaLuaPlacesGroup) {
    const IRSystem::SystemId lifetime = m_lua.registerPrefabSystem<IRSystem::LIFETIME>();
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        R"(
        IRSystem.registerPipeline(IRTime.UPDATE, {
            IRSystem.systemId(IRSystem.SystemName.LIFETIME),
        })
        local Marker = IRComponent.register("InsertMarker", { dummy = 0 })
        local luaSys = IRSystem.registerSystem({
            name = "InsertedLuaSys",
            components = { Marker },
            tick = function(arch) end,
        })
        IRSystem.insertSystemBefore(IRTime.UPDATE, luaSys,
            IRSystem.systemId(IRSystem.SystemName.LIFETIME))
        return luaSys
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    const auto luaSys = static_cast<IRSystem::SystemId>(result.get<lua_Integer>());

    const auto &groups = m_system_manager.getPipelineGroups(IRTime::Events::UPDATE);
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0][0], luaSys); // inserted before the prefab system
    EXPECT_EQ(groups[1][0], lifetime);
}

TEST_F(LuaPipelineRegisterTest, InsertSystemAfterViaLuaPlacesGroup) {
    const IRSystem::SystemId lifetime = m_lua.registerPrefabSystem<IRSystem::LIFETIME>();
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        R"(
        IRSystem.registerPipeline(IRTime.UPDATE, {
            IRSystem.systemId(IRSystem.SystemName.LIFETIME),
        })
        local Marker = IRComponent.register("InsertAfterMarker", { dummy = 0 })
        local luaSys = IRSystem.registerSystem({
            name = "InsertedAfterLuaSys",
            components = { Marker },
            tick = function(arch) end,
        })
        IRSystem.insertSystemAfter(IRTime.UPDATE, luaSys,
            IRSystem.systemId(IRSystem.SystemName.LIFETIME))
        return luaSys
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    const auto luaSys = static_cast<IRSystem::SystemId>(result.get<lua_Integer>());

    const auto &groups = m_system_manager.getPipelineGroups(IRTime::Events::UPDATE);
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0][0], lifetime); // prefab system before the inserted one
    EXPECT_EQ(groups[1][0], luaSys);   // inserted after the prefab system
}

TEST_F(LuaPipelineRegisterTest, InsertSystemBeforeAcceptsAFindSystemAnchor) {
    const IRSystem::SystemId lifetime = IRSystem::createSystem<IRSystem::LIFETIME>();
    IRSystem::registerPipeline(IRTime::Events::UPDATE, {lifetime});
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        R"(
        local Marker = IRComponent.register("FindAnchorMarker", { dummy = 0 })
        local luaSys = IRSystem.registerSystem({
            name = "FindAnchorLuaSys",
            components = { Marker },
            tick = function(arch) end,
        })
        IRSystem.insertSystemBefore(IRTime.UPDATE, luaSys,
            IRSystem.findSystem(IRSystem.SystemName.LIFETIME))
        return luaSys
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    const auto luaSys = static_cast<IRSystem::SystemId>(result.get<lua_Integer>());

    const auto &groups = m_system_manager.getPipelineGroups(IRTime::Events::UPDATE);
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0][0], luaSys);
    EXPECT_EQ(groups[1][0], lifetime);
}

TEST_F(LuaPipelineRegisterTest, AppendSystemRejectsInvalidEvent) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script("IRSystem.appendSystem(999, 0)", sol::script_pass_on_error);
    EXPECT_FALSE(result.valid());
}

// ---- Cadence bindings — the Lua seam --------------------------------

// The six `IRSystem.*` cadence functions are a surface of their own: driving
// `SystemManager` directly (test/system/system_cadence_test.cpp) proves
// nothing about the sol2 layer in front of it. Own fixture so the file's
// existing cases stay untouched; it additionally carries a TimeManager because
// `accumulatedDeltaTime` reads `IRTime::deltaTime(UPDATE)`, which asserts on a
// null `g_timeManager`. A bare TimeManager constructs standalone (no window /
// GL) and its UPDATE dt is the constant fixed step, so the value is
// deterministic here.
class LuaCadenceTest : public testing::Test {
  protected:
    LuaCadenceTest() {
        m_lua.bindLuaDrivenEcs();
    }

    // Registers a Lua system throttled to cadence 3 with ONE matched entity,
    // then runs `ticks` UPDATE ticks. The matched entity is mandatory — a Lua
    // system's body fires per matched *archetype*, so with zero entities the
    // body never runs and any fire-count assertion passes vacuously.
    //
    // The body writes back what it observes from inside the throttled tick:
    // `g_tickCount` counts fires, `g_acc` / `g_dt` snapshot the accumulated
    // readbacks. Cadence is set AFTER the pipeline join, so the join seeds
    // `lastRun = 0` and the system is due at `now >= lastRun + 3`.
    void runThrottledLuaSystem(int ticks) {
        auto &lua = m_lua.lua();
        lua["g_tickCount"] = 0;
        lua["g_acc"] = 0;
        lua["g_dt"] = 0.0;
        lua["g_entity"] = static_cast<lua_Integer>(IREntity::createEntity(C_Modifiers{}));

        auto setup = lua.safe_script(
            R"(
            Marker = IRComponent.register("CadenceThrottleMarker", { dummy = 0 })
            g_sys = IRSystem.registerSystem({
                name = "CadenceThrottleSys",
                components = { Marker },
                tick = function(arch)
                    g_tickCount = g_tickCount + 1
                    g_acc = IRSystem.getAccumulatedTicks(g_sys)
                    g_dt = IRSystem.accumulatedDeltaTime(g_sys)
                end,
            })
            IREntity.addLuaComponent(LuaEntity.new(g_entity), Marker)
            IRSystem.registerPipeline(IRTime.UPDATE, { g_sys })
            IRSystem.setSystemCadence(g_sys, 3)
        )",
            sol::script_pass_on_error
        );
        ASSERT_TRUE(setup.valid()) << sol::error{setup}.what();

        for (int i = 0; i < ticks; ++i) {
            m_system_manager.executePipeline(IRTime::Events::UPDATE);
        }
    }

    // Registers a tickless Lua system into the `g_sys` global — just something
    // for the guard tests to aim a bad argument at.
    void registerBareLuaSystem() {
        auto setup = m_lua.lua().safe_script(
            R"(
            local Marker = IRComponent.register("CadenceGuardMarker", { dummy = 0 })
            g_sys = IRSystem.registerSystem({
                name = "CadenceGuardSys",
                components = { Marker },
                tick = function(arch) end,
            })
        )",
            sol::script_pass_on_error
        );
        ASSERT_TRUE(setup.valid()) << sol::error{setup}.what();
    }

    // Member order is load-bearing: LuaScript FIRST so it is destroyed LAST —
    // sol::function references captured in dynamic-system bodies lua_unref
    // during manager teardown. See test/CLAUDE.md §"Lua seam tests".
    IRScript::LuaScript m_lua;
    IRTime::TimeManager m_time_manager;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

TEST_F(LuaCadenceTest, SetGetRoundTripThroughLua) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        R"(
        local Marker = IRComponent.register("CadenceRoundTripMarker", { dummy = 0 })
        local sys = IRSystem.registerSystem({
            name = "CadenceRoundTripSys",
            components = { Marker },
            tick = function(arch) end,
        })

        IRSystem.setSystemCadence(sys, 4)
        IRSystem.setSystemCadenceOffset(sys, 3)
        g_cadence = IRSystem.getSystemCadence(sys)
        g_offset = IRSystem.getSystemCadenceOffset(sys)

        -- The offset setter reduces into [0, cadence) against the CURRENT
        -- cadence, so the manager's normalization has to survive the seam
        -- intact: 7 against cadence 5 reads back as 2.
        IRSystem.setSystemCadence(sys, 5)
        IRSystem.setSystemCadenceOffset(sys, 7)
        g_cadence_after = IRSystem.getSystemCadence(sys)
        g_offset_normalized = IRSystem.getSystemCadenceOffset(sys)
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();

    EXPECT_EQ(lua["g_cadence"].get<int>(), 4);
    EXPECT_EQ(lua["g_offset"].get<int>(), 3);
    EXPECT_EQ(lua["g_cadence_after"].get<int>(), 5);
    EXPECT_EQ(lua["g_offset_normalized"].get<int>(), 2);
}

TEST_F(LuaCadenceTest, ThrottledLuaSystemFiresOneInNAndReadsAccumulatedTicks) {
    runThrottledLuaSystem(/*ticks=*/9);

    auto &lua = m_lua.lua();
    // Due at now >= lastRun + 3: fires on phase ticks 3, 6, 9 — an observable
    // count, not a pass-at-default.
    EXPECT_EQ(lua["g_tickCount"].get<int>(), 3);
    // Read from inside the throttled body: each run covers 3 phase ticks.
    EXPECT_EQ(lua["g_acc"].get<int>(), 3);
}

TEST_F(LuaCadenceTest, AccumulatedDeltaTimeScalesTicksByFixedStep) {
    runThrottledLuaSystem(/*ticks=*/9);

    auto &lua = m_lua.lua();
    ASSERT_EQ(lua["g_tickCount"].get<int>(), 3);
    // The seam must return ticks SCALED by the fixed UPDATE step, not the raw
    // tick count. DOUBLE_EQ, not EQ: the engine computes 3 * (1/60) while the
    // expectation writes 3/60, which can differ by an ULP.
    EXPECT_DOUBLE_EQ(lua["g_dt"].get<double>(), 3.0 / static_cast<double>(IRConstants::kFPS));
}

TEST_F(LuaCadenceTest, CadenceBelowOneRaisesLuaError) {
    registerBareLuaSystem();
    auto &lua = m_lua.lua();

    // The Lua seam THROWS on cadence < 1 where the C++ manager normalizes
    // 0 -> 1. The Lua seam deliberately throws while the C++ manager
    // normalizes; assert the throw.
    auto result = lua.safe_script("IRSystem.setSystemCadence(g_sys, 0)", sol::script_pass_on_error);
    ASSERT_FALSE(result.valid());
    const std::string message = sol::error{result}.what();
    EXPECT_NE(message.find("cadence must be >= 1"), std::string::npos) << message;

    // Positive control: the guard rejects the ARGUMENT, not the call. Without
    // this, a broken `g_sys` would produce the same red-to-green reading,
    // since the binding throws before it ever reaches the manager.
    auto legal = lua.safe_script("IRSystem.setSystemCadence(g_sys, 1)", sol::script_pass_on_error);
    EXPECT_TRUE(legal.valid()) << sol::error{legal}.what();
}

TEST_F(LuaCadenceTest, NegativeOffsetRaisesLuaError) {
    registerBareLuaSystem();
    auto &lua = m_lua.lua();

    auto result =
        lua.safe_script("IRSystem.setSystemCadenceOffset(g_sys, -1)", sol::script_pass_on_error);
    ASSERT_FALSE(result.valid());
    const std::string message = sol::error{result}.what();
    EXPECT_NE(message.find("offset must be >= 0"), std::string::npos) << message;

    // Positive control, as above: the same sysId accepts a legal offset.
    auto legal =
        lua.safe_script("IRSystem.setSystemCadenceOffset(g_sys, 0)", sol::script_pass_on_error);
    EXPECT_TRUE(legal.valid()) << sol::error{legal}.what();
}

} // namespace
