#include <gtest/gtest.h>

#include <irreden/common/modifier.hpp>
#include <irreden/common/modifier_field_registry.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/render/components/component_zoom_level_lua.hpp>
#include <irreden/script/lua_component_data.hpp>
#include <irreden/script/lua_script.hpp>

#include <cstdint>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace {

// LuaScript first so its sol::state outlives sol::function-bearing columns
// held by the EntityManager. See test/CLAUDE.md §"Lua seam tests".
class LuaComponentTest : public testing::Test {
  protected:
    LuaComponentTest()
        : m_lua{}
        , m_entity_manager{} {
        m_lua.bindLuaDrivenEcs();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
};

// ---- Type inference --------------------------------------------------------

TEST_F(LuaComponentTest, IntegerDefaultsInferAsInt32) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "C_Hp = IRComponent.register('Hp', { current = 100, max = 100 })\n"
        "return C_Hp.componentId, C_Hp.fields.current.type, C_Hp.fields.max.type"
    );
    ASSERT_TRUE(result.valid());
    auto [id, currentTy, maxTy] = result.get<std::tuple<lua_Integer, std::string, std::string>>();
    EXPECT_GT(id, 0);
    EXPECT_EQ(currentTy, "int32");
    EXPECT_EQ(maxTy, "int32");
}

TEST_F(LuaComponentTest, FloatDefaultsInferAsFloat) {
    auto &lua = m_lua.lua();
    // Numeric defaults need a fractional component for the inference to
    // resolve to float. LuaJIT (Lua 5.1 base) has no integer subtype, so
    // a whole-number literal written as `0.0` is indistinguishable from
    // `0` at the C API level — both round-trip through sol2 as int. Use
    // explicit `{type="float", default=N}` for whole-number floats.
    auto result = lua.safe_script(
        "local C = IRComponent.register('Velocity', { x = 0.5, y = 1.5, z = -3.14 })\n"
        "return C.fields.x.type, C.fields.y.type, C.fields.z.type"
    );
    ASSERT_TRUE(result.valid());
    auto [x, y, z] = result.get<std::tuple<std::string, std::string, std::string>>();
    EXPECT_EQ(x, "float");
    EXPECT_EQ(y, "float");
    EXPECT_EQ(z, "float");
}

TEST_F(LuaComponentTest, WholeNumberLiteralsAlwaysInferAsInt32UnderLuaJIT) {
    // Companion to FloatDefaultsInferAsFloat documenting the LuaJIT
    // limitation: a whole-number literal written with a decimal point
    // (`0.0`) infers as int32 because Lua 5.1's number type has no
    // integer subtype distinction. Tests authoring this contract
    // explicitly so a future regression (e.g. accidental switch to a
    // dual-num LuaJIT build) is loud.
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('VelocityWhole', { x = 0.0, y = 1.0, z = -3.0 })\n"
        "return C.fields.x.type, C.fields.y.type, C.fields.z.type"
    );
    ASSERT_TRUE(result.valid());
    auto [x, y, z] = result.get<std::tuple<std::string, std::string, std::string>>();
    EXPECT_EQ(x, "int32");
    EXPECT_EQ(y, "int32");
    EXPECT_EQ(z, "int32");
}

TEST_F(LuaComponentTest, MixedDefaultsInferPerField) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('Mixed', { tag = 'hello', alive = true, count = 42, weight "
        "= 3.5 })\n"
        "return C.fields.tag.type, C.fields.alive.type, C.fields.count.type, C.fields.weight.type"
    );
    ASSERT_TRUE(result.valid());
    auto [tag, alive, count, weight] =
        result.get<std::tuple<std::string, std::string, std::string, std::string>>();
    EXPECT_EQ(tag, "string");
    EXPECT_EQ(alive, "bool");
    EXPECT_EQ(count, "int32");
    EXPECT_EQ(weight, "float");
}

TEST_F(LuaComponentTest, ExplicitTypeFormForcesFloatOverIntegerDefault) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('HpForced', {\n"
        "    current = { type = 'float', default = 100 },\n"
        "})\n"
        "return C.fields.current.type"
    );
    ASSERT_TRUE(result.valid());
    EXPECT_EQ(result.get<std::string>(), "float");
}

TEST_F(LuaComponentTest, IntegerAndBooleanAliasesMatchCanonicalTags) {
    auto result = m_lua.lua().safe_script(
        "local C = IRComponent.register('Aliases', {\n"
        "    count = { type = 'integer', default = 17 },\n"
        "    enabled = { type = 'boolean', default = true },\n"
        "})\n"
        "return C.fields.count.type, C.fields.enabled.type"
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    auto [count, enabled] = result.get<std::tuple<std::string, std::string>>();
    EXPECT_EQ(count, "int32");
    EXPECT_EQ(enabled, "bool");
}

TEST_F(LuaComponentTest, IntegerOverflowFailsInShortAndExplicitForms) {
    for (const char *schema :
         {"{ value = 2147483648 }", "{ value = { type = 'integer', default = 2147483648 } }"}) {
        auto result = m_lua.lua().safe_script(
            std::string{"IRComponent.register('Overflow', "} + schema + ")",
            sol::script_pass_on_error
        );
        ASSERT_FALSE(result.valid());
        EXPECT_NE(
            std::string{sol::error{result}.what()}.find("out of int32 range"),
            std::string::npos
        );
    }
}

TEST_F(LuaComponentTest, WrongTypedExplicitDefaultsKeepTypeSpecificFallbacks) {
    auto result = m_lua.lua().safe_script(
        "local C = IRComponent.register('Fallbacks', {\n"
        "    count = { type = 'integer', default = 'wrong' },\n"
        "    enabled = { type = 'boolean', default = 9 },\n"
        "})\n"
        "return C.componentId"
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    const auto componentId = result.get<IREntity::ComponentId>();
    const auto entity = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(entity, componentId);
    auto [data, row] = m_entity_manager.getComponentDataAndRow(entity, componentId);
    const auto *typed = static_cast<const IRScript::IComponentDataLuaTyped *>(data);
    const int countIndex = typed->findFieldIndex("count");
    const int enabledIndex = typed->findFieldIndex("enabled");
    ASSERT_GE(countIndex, 0);
    ASSERT_GE(enabledIndex, 0);
    EXPECT_EQ(std::get<std::vector<std::int32_t>>(typed->columnAt(countIndex))[row], 0);
    EXPECT_EQ(std::get<std::vector<std::uint8_t>>(typed->columnAt(enabledIndex))[row], 0);
}

TEST_F(LuaComponentTest, ExplicitTableFormAcceptsOpaqueTablePayload) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('TagPayload', {\n"
        "    payload = { type = 'table', default = {} },\n"
        "})\n"
        "return C.fields.payload.type"
    );
    ASSERT_TRUE(result.valid());
    EXPECT_EQ(result.get<std::string>(), "table");
}

TEST_F(LuaComponentTest, NestedTableShortFormFailsAtRegistration) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('Bad', { stuff = { 1, 2, 3 } })",
        sol::script_pass_on_error
    );
    EXPECT_FALSE(result.valid());
}

TEST_F(LuaComponentTest, UnknownExplicitTypeTagFailsWithFieldName) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('Bad', {\n"
        "    weirdField = { type = 'mat4', default = 0 }\n"
        "})",
        sol::script_pass_on_error
    );
    ASSERT_FALSE(result.valid());
    sol::error err = result;
    const std::string msg = err.what();
    EXPECT_NE(msg.find("weirdField"), std::string::npos);
    // 'quat'/'quaternion'/'vec4' are valid aliases; 'mat4' exercises the
    // unknown-tag error path.
    EXPECT_NE(msg.find("mat4"), std::string::npos);
}

// A registered math userdata in short form must remain distinct from the
// explicit `{ type = ..., default = ... }` table form. Sol can report userdata
// as table-compatible, so schema parsing must discriminate with `get_type()`.
//
TEST_F(LuaComponentTest, Vec3ShortFormUserdataDefaultInfersVec3Type) {
    auto &lua = m_lua.lua();
    lua.new_usertype<IRMath::vec3>(
        "vec3",
        sol::constructors<IRMath::vec3(float, float, float)>(),
        "x",
        &IRMath::vec3::x,
        "y",
        &IRMath::vec3::y,
        "z",
        &IRMath::vec3::z
    );
    auto result = lua.safe_script(
        "local C = IRComponent.register('VecShortForm', { pos = vec3.new(1, 2, 3) })\n"
        "return C.fields.pos.type",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_EQ(result.get<std::string>(), "vec3");
}

TEST_F(LuaComponentTest, Ivec3AndVec4ShortFormUserdataDefaultsInferPackedTypes) {
    auto &lua = m_lua.lua();
    lua.new_usertype<IRMath::ivec3>("ivec3", sol::constructors<IRMath::ivec3(int, int, int)>());
    lua.new_usertype<IRMath::vec4>(
        "vec4",
        sol::constructors<IRMath::vec4(float, float, float, float)>()
    );
    auto result = lua.safe_script(
        "local C = IRComponent.register('PackedShortForm', {\n"
        "    cell = ivec3.new(1, 2, 3),\n"
        "    rotation = vec4.new(0, 0, 0, 1),\n"
        "})\n"
        "return C.fields.cell.type, C.fields.rotation.type",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    auto [cell, rotation] = result.get<std::tuple<std::string, std::string>>();
    EXPECT_EQ(cell, "ivec3");
    EXPECT_EQ(rotation, "vec4");
}

// ---- Identity rule ---------------------------------------------------------

TEST_F(LuaComponentTest, DuplicateRegistrationFails) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script("IRComponent.register('Dup', { x = 0 })").valid());
    auto result =
        lua.safe_script("IRComponent.register('Dup', { x = 1 })", sol::script_pass_on_error);
    ASSERT_FALSE(result.valid());
    sol::error err = result;
    const std::string msg = err.what();
    EXPECT_NE(msg.find("Dup"), std::string::npos);
}

TEST_F(LuaComponentTest, ComponentNamedListLeavesListCallable) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "IRComponent.register('list', { x = 0 })\n"
        "return IRComponent.list()[1].name",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_EQ(result.get<std::string>(), "list");
}

// `IRComponent.C_ZoomLevel` normally holds the table handle
// `recordComponentLuaName` populated when the C++ type registered.
// Simulate that slot being clobbered with a C_ZoomLevel USERDATA instance —
// `existingHandle.is<sol::table>()` reads TRUE for userdata, so the guard
// must discriminate with `get_type()` and fall back to a fresh registration.
TEST_F(LuaComponentTest, RegisterCoexistenceFallsBackWhenHandleSlotIsCorrupted) {
    IRScript::bindLuaType<IRComponents::C_ZoomLevel>(m_lua);
    auto &lua = m_lua.lua();

    auto result = lua.safe_script(
        "IRComponent.C_ZoomLevel = C_ZoomLevel.new(2.0)\n"
        "local h = IRComponent.register('C_ZoomLevel', {})\n"
        "return type(h), h.componentId ~= nil",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    auto [luaType, hasComponentId] = result.get<std::tuple<std::string, bool>>();
    EXPECT_EQ(luaType, "table");
    EXPECT_TRUE(hasComponentId);
}

// ---- Native storage --------------------------------------------------------

TEST_F(LuaComponentTest, AttachToHundredEntitiesReadsBackAsRealInt32Column) {
    auto &lua = m_lua.lua();
    auto registerResult = lua.safe_script(
        "C_Hp = IRComponent.register('Hp', { current = 100, max = 100 })\n"
        "return C_Hp.componentId"
    );
    ASSERT_TRUE(registerResult.valid());
    const IREntity::ComponentId componentId = registerResult.get<lua_Integer>();
    EXPECT_GT(componentId, 0u);

    // Attach to 100 entities. The smoke contract is "column is a real
    // int32 vector after 100 attaches"; the attach call site itself is
    // exercised by OverridesAtAttachTimeWriteThroughToColumn.
    std::vector<IREntity::EntityId> entities;
    entities.reserve(100);
    for (int i = 0; i < 100; ++i) {
        entities.push_back(IREntity::createEntity());
        m_entity_manager.addComponentDynamic(entities.back(), componentId);
    }

    int sampledColumns = 0;
    int totalRows = 0;
    auto nodes = IREntity::queryArchetypeNodesSimple({componentId});
    ASSERT_FALSE(nodes.empty()) << "Hp archetype node missing after attach";
    for (auto *node : nodes) {
        auto *data = node->components_.at(componentId).get();
        auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);
        ASSERT_NE(typed, nullptr);
        ASSERT_EQ(typed->schema().size(), 2u);

        // Field order is Lua-hash-iteration-order — not stable across
        // runs. Look up by name; the contract is that both fields are
        // INT32 columns with default 100.
        const int currentIdx = typed->findFieldIndex("current");
        const int maxIdx = typed->findFieldIndex("max");
        ASSERT_GE(currentIdx, 0);
        ASSERT_GE(maxIdx, 0);
        EXPECT_EQ(typed->schema()[currentIdx].type_, IRScript::LuaFieldType::INT32);
        EXPECT_EQ(typed->schema()[maxIdx].type_, IRScript::LuaFieldType::INT32);

        const auto *currentCol =
            std::get_if<std::vector<std::int32_t>>(&typed->columnAt(currentIdx));
        const auto *maxCol = std::get_if<std::vector<std::int32_t>>(&typed->columnAt(maxIdx));
        ASSERT_NE(currentCol, nullptr) << "current column is not std::vector<int32_t>";
        ASSERT_NE(maxCol, nullptr) << "max column is not std::vector<int32_t>";
        ASSERT_EQ(currentCol->size(), maxCol->size());
        for (std::size_t i = 0; i < currentCol->size(); ++i) {
            EXPECT_EQ((*currentCol)[i], 100);
            EXPECT_EQ((*maxCol)[i], 100);
        }
        sampledColumns++;
        totalRows += static_cast<int>(currentCol->size());
    }
    EXPECT_EQ(sampledColumns, static_cast<int>(nodes.size()));
    EXPECT_EQ(totalRows, 100);
}

TEST_F(LuaComponentTest, OverridesAtAttachTimeWriteThroughToColumn) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(
        lua.safe_script("C_Hp = IRComponent.register('HpOverride', { current = 100, max = 100 })")
            .valid()
    );
    const IREntity::ComponentId componentId = m_entity_manager.getComponentTypeByName("HpOverride");
    ASSERT_GT(componentId, 0u);

    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, componentId);

    auto [data, row] = m_entity_manager.getComponentDataAndRow(e, componentId);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);
    const auto &col = typed->columnAt(typed->findFieldIndex("current"));
    const auto *intCol = std::get_if<std::vector<std::int32_t>>(&col);
    ASSERT_NE(intCol, nullptr);
    EXPECT_EQ((*intCol)[row], 100);
}

// ---- Field-binding registry visibility -------------------------------------

TEST_F(LuaComponentTest, ScalarFieldsAutoRegisterIntoFieldBindingRegistry) {
    auto &lua = m_lua.lua();
    const std::size_t before = IRPrefab::Modifier::detail::globalFieldRegistry().fieldCount();

    auto result = lua.safe_script(
        "C_Hp = IRComponent.register('FieldRegHp', { current = 100, max = 100 })\n"
        "return C_Hp.fields.current.bindingId, C_Hp.fields.max.bindingId"
    );
    ASSERT_TRUE(result.valid());
    auto [currentId, maxId] = result.get<std::tuple<lua_Integer, lua_Integer>>();
    EXPECT_GT(currentId, 0);
    EXPECT_GT(maxId, 0);
    EXPECT_NE(currentId, maxId);

    const std::size_t after = IRPrefab::Modifier::detail::globalFieldRegistry().fieldCount();
    EXPECT_EQ(after - before, 2u);

    auto &registry = IRPrefab::Modifier::detail::globalFieldRegistry();
    EXPECT_STREQ(
        registry.fieldName(static_cast<IRComponents::FieldBindingId>(currentId)),
        "FieldRegHp.current"
    );
    EXPECT_STREQ(
        registry.fieldName(static_cast<IRComponents::FieldBindingId>(maxId)),
        "FieldRegHp.max"
    );
}

TEST_F(LuaComponentTest, NonScalarFieldsHaveInvalidBindingId) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('NonScalar', {\n"
        "    label = 'x',\n"
        "    payload = { type = 'table', default = {} },\n"
        "})\n"
        "return C.fields.label.bindingId, C.fields.payload.bindingId"
    );
    ASSERT_TRUE(result.valid());
    auto [labelId, payloadId] = result.get<std::tuple<lua_Integer, lua_Integer>>();
    EXPECT_EQ(labelId, static_cast<lua_Integer>(IRComponents::kInvalidFieldId));
    EXPECT_EQ(payloadId, static_cast<lua_Integer>(IRComponents::kInvalidFieldId));
}

// A `table`-typed field's default is a vec3 USERDATA, not a real table — a
// registration mistake. `columnAppendDefault`'s `sol::table` arm must
// reject it (`is<sol::table>()` reads TRUE for userdata) and fall back to a
// default-constructed (invalid/nil) `sol::table{}` — the same "no default"
// outcome every other wrong-typed default already produces — rather than
// storing a `sol::table` wrapper around the userdata reference. Read back
// through `readFieldAt`, which must push `sol::type::none`; a `sol::table`
// wrapper does not change the userdata's actual Lua-side type.
TEST_F(LuaComponentTest, TableFieldDefaultIgnoresUserdataDefault) {
    auto &lua = m_lua.lua();
    lua.new_usertype<IRMath::vec3>(
        "vec3",
        sol::constructors<IRMath::vec3(float, float, float)>(),
        "x",
        &IRMath::vec3::x,
        "y",
        &IRMath::vec3::y,
        "z",
        &IRMath::vec3::z
    );
    ASSERT_TRUE(lua.safe_script(
                       "C_TablePayload = IRComponent.register('TablePayload', {\n"
                       "    payload = { type = 'table', default = vec3.new(1, 2, 3) },\n"
                       "})"
    )
                    .valid());
    const IREntity::ComponentId componentId =
        m_entity_manager.getComponentTypeByName("TablePayload");
    ASSERT_NE(componentId, IREntity::kNullComponent);

    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, componentId);

    auto [data, row] = m_entity_manager.getComponentDataAndRow(e, componentId);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);

    sol::object payload = typed->readFieldAt(row, typed->findFieldIndex("payload"), lua);
    EXPECT_NE(payload.get_type(), sol::type::userdata)
        << "vec3 userdata default landed in the column";
}

// ---- Packed vec3 / ivec3 field kinds ----------------------------------

TEST_F(LuaComponentTest, Vec3AndIvec3FieldsStoreAsNativeColumnsAndRoundTrip) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script(
                       "C_Vec = IRComponent.register('VecBody', {\n"
                       "    pos = { type = 'vec3', default = { 1.5, 2.5, 3.5 } },\n"
                       "    cell = { type = 'ivec3', default = { x = 4, y = 5, z = 6 } },\n"
                       "})"
    )
                    .valid());
    const IREntity::ComponentId componentId = m_entity_manager.getComponentTypeByName("VecBody");

    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, componentId);

    auto [data, row] = m_entity_manager.getComponentDataAndRow(e, componentId);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);

    // Packed fields materialise as real IRMath::vec3 / IRMath::ivec3 columns —
    // byte-identical to a hand-written C++ component.
    const auto &posCol = typed->columnAt(typed->findFieldIndex("pos"));
    const auto *vec3Col = std::get_if<std::vector<IRMath::vec3>>(&posCol);
    ASSERT_NE(vec3Col, nullptr);
    EXPECT_FLOAT_EQ((*vec3Col)[row].x, 1.5f);
    EXPECT_FLOAT_EQ((*vec3Col)[row].y, 2.5f);
    EXPECT_FLOAT_EQ((*vec3Col)[row].z, 3.5f);

    const auto &cellCol = typed->columnAt(typed->findFieldIndex("cell"));
    const auto *ivec3Col = std::get_if<std::vector<IRMath::ivec3>>(&cellCol);
    ASSERT_NE(ivec3Col, nullptr);
    EXPECT_EQ((*ivec3Col)[row], IRMath::ivec3(4, 5, 6)); // named { x, y, z } default

    // write→read round-trip through the sol::object accessors: writeFieldAt
    // accepts an { x, y, z } table; readFieldAt returns one.
    typed->writeFieldAt(
        row,
        typed->findFieldIndex("pos"),
        sol::make_object(lua, lua.create_table_with("x", 10.0, "y", 20.0, "z", 30.0))
    );
    EXPECT_FLOAT_EQ((*vec3Col)[row].x, 10.0f);

    sol::object readBack = typed->readFieldAt(row, typed->findFieldIndex("pos"), lua);
    ASSERT_TRUE(readBack.is<sol::table>());
    sol::table t = readBack.as<sol::table>();
    EXPECT_FLOAT_EQ(t["x"].get<float>(), 10.0f);
    EXPECT_FLOAT_EQ(t["y"].get<float>(), 20.0f);
    EXPECT_FLOAT_EQ(t["z"].get<float>(), 30.0f);
}

TEST_F(LuaComponentTest, Vec4AndQuatFieldsStoreAsNativeColumnAndRoundTrip) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script(
                       "C_Q = IRComponent.register('QuatBody', {\n"
                       "    rot = { type = 'quat', default = { 0, 0, 0, 1 } },\n"
                       "    dir = { type = 'vec4', default = { 1, 2, 3, 4 } },\n"
                       "    spin = { type = 'quaternion' },\n" // omitted default -> identity
                       "})"
    )
                    .valid());
    const IREntity::ComponentId componentId = m_entity_manager.getComponentTypeByName("QuatBody");

    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, componentId);

    auto [data, row] = m_entity_manager.getComponentDataAndRow(e, componentId);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);

    // quat / vec4 both materialise as one IRMath::vec4 column — a quat is a
    // vec4, so the tag alias shares storage (no redundant QUAT variant).
    const auto &rotCol = typed->columnAt(typed->findFieldIndex("rot"));
    const auto *vec4Col = std::get_if<std::vector<IRMath::vec4>>(&rotCol);
    ASSERT_NE(vec4Col, nullptr);
    EXPECT_EQ((*vec4Col)[row], IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f));

    const auto &dirCol = typed->columnAt(typed->findFieldIndex("dir"));
    const auto *dirVec4 = std::get_if<std::vector<IRMath::vec4>>(&dirCol);
    ASSERT_NE(dirVec4, nullptr);
    EXPECT_EQ((*dirVec4)[row], IRMath::vec4(1.0f, 2.0f, 3.0f, 4.0f)); // positional default

    // Omitted default resolves to identity (0,0,0,1) via quatFromLua, NOT the
    // zero-vec that vec3 fields default to.
    const auto &spinCol = typed->columnAt(typed->findFieldIndex("spin"));
    const auto *spinVec4 = std::get_if<std::vector<IRMath::vec4>>(&spinCol);
    ASSERT_NE(spinVec4, nullptr);
    EXPECT_EQ((*spinVec4)[row], IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f));

    // write→read round-trip: writeFieldAt accepts an { x, y, z, w } table,
    // readFieldAt returns one (with .w the scalar).
    typed->writeFieldAt(
        row,
        typed->findFieldIndex("rot"),
        sol::make_object(lua, lua.create_table_with("x", 0.1, "y", 0.2, "z", 0.3, "w", 0.4))
    );
    EXPECT_FLOAT_EQ((*vec4Col)[row].w, 0.4f);

    sol::object readBack = typed->readFieldAt(row, typed->findFieldIndex("rot"), lua);
    ASSERT_TRUE(readBack.is<sol::table>());
    sol::table t = readBack.as<sol::table>();
    EXPECT_FLOAT_EQ(t["x"].get<float>(), 0.1f);
    EXPECT_FLOAT_EQ(t["y"].get<float>(), 0.2f);
    EXPECT_FLOAT_EQ(t["z"].get<float>(), 0.3f);
    EXPECT_FLOAT_EQ(t["w"].get<float>(), 0.4f);
}

// Every `writeFieldAt` arm leaves its column UNCHANGED when the incoming value
// is the wrong type — that is how the int / float / string arms behave. The
// vector arms must match the usertype BEFORE the table type to hold that line:
// `is<sol::table>()` is TRUE for userdata, so a table-first test makes the
// `|| is<IRMath::vec3>()` half dead and hands any userdata straight to the
// helper, where a `vec4` written to a vec3 field silently overwrites the
// column. Asserting the stored value SURVIVES is the only assertion that
// catches it — such a write neither raises nor changes the column's type.
//
TEST_F(LuaComponentTest, VectorFieldWriteIgnoresWrongTypedUserdata) {
    auto &lua = m_lua.lua();
    // Registered so the wrong-typed userdata has a metatable that answers
    // x/y/z — the silent-coercion shape, not the raising one.
    lua.new_usertype<IRMath::vec4>(
        "vec4",
        sol::constructors<IRMath::vec4(float, float, float, float)>(),
        "x",
        &IRMath::vec4::x,
        "y",
        &IRMath::vec4::y,
        "z",
        &IRMath::vec4::z,
        "w",
        &IRMath::vec4::w
    );
    ASSERT_TRUE(lua.safe_script(
                       "C_WrongType = IRComponent.register('WrongTypeBody', {\n"
                       "    pos = { type = 'vec3', default = { 10, 20, 30 } },\n"
                       "})"
    )
                    .valid());
    const IREntity::ComponentId componentId =
        m_entity_manager.getComponentTypeByName("WrongTypeBody");

    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, componentId);
    auto [data, row] = m_entity_manager.getComponentDataAndRow(e, componentId);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);

    const int posField = typed->findFieldIndex("pos");
    const auto *vec3Col = std::get_if<std::vector<IRMath::vec3>>(&typed->columnAt(posField));
    ASSERT_NE(vec3Col, nullptr);
    ASSERT_EQ((*vec3Col)[row], IRMath::vec3(10.0f, 20.0f, 30.0f));

    typed->writeFieldAt(row, posField, sol::make_object(lua, IRMath::vec4(1, 2, 3, 4)));
    EXPECT_EQ((*vec3Col)[row], IRMath::vec3(10.0f, 20.0f, 30.0f)) << "wrong-typed write landed";

    // The accepted shapes still write, so the guard discriminates rather than
    // rejecting everything.
    typed->writeFieldAt(
        row,
        posField,
        sol::make_object(lua, lua.create_table_with("x", 4.0, "y", 5.0, "z", 6.0))
    );
    EXPECT_EQ((*vec3Col)[row], IRMath::vec3(4.0f, 5.0f, 6.0f));

    typed->writeFieldAt(row, posField, sol::make_object(lua, IRMath::vec3(7.0f, 8.0f, 9.0f)));
    EXPECT_EQ((*vec3Col)[row], IRMath::vec3(7.0f, 8.0f, 9.0f));
}

// The `sol::table` arm of `writeFieldAt` holds the same no-write-on-mismatch
// line as the scalar and vector arms. It needs a registered usertype fixture
// because only a userdata can reach the arm wrongly: a userdata satisfies
// `is<sol::table>()`, so a table-first shape check would accept it and
// overwrite the column with a reference that reads back as userdata. The
// surviving `marker` field is what proves the column was left alone — the
// write neither raises nor changes the column's variant alternative.
TEST_F(LuaComponentTest, TableFieldWriteIgnoresUserdata) {
    auto &lua = m_lua.lua();
    lua.new_usertype<IRMath::vec3>(
        "vec3",
        sol::constructors<IRMath::vec3(float, float, float)>(),
        "x",
        &IRMath::vec3::x,
        "y",
        &IRMath::vec3::y,
        "z",
        &IRMath::vec3::z
    );
    ASSERT_TRUE(lua.safe_script(
                       "C_TableWrite = IRComponent.register('TableWriteBody', {\n"
                       "    payload = { type = 'table', default = {} },\n"
                       "})"
    )
                    .valid());
    const IREntity::ComponentId componentId =
        m_entity_manager.getComponentTypeByName("TableWriteBody");
    ASSERT_NE(componentId, IREntity::kNullComponent);

    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, componentId);
    auto [data, row] = m_entity_manager.getComponentDataAndRow(e, componentId);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);

    const int payloadField = typed->findFieldIndex("payload");
    ASSERT_GE(payloadField, 0);
    const auto *tableCol = std::get_if<std::vector<sol::table>>(&typed->columnAt(payloadField));
    ASSERT_NE(tableCol, nullptr);

    // A real table writes through, so the guard discriminates rather than
    // rejecting every value.
    typed->writeFieldAt(
        row,
        payloadField,
        sol::make_object(lua, lua.create_table_with("marker", 7))
    );
    sol::object stored = typed->readFieldAt(row, payloadField, lua);
    ASSERT_EQ(stored.get_type(), sol::type::table);
    EXPECT_EQ(stored.as<sol::table>().get<sol::optional<int>>("marker"), 7);

    typed->writeFieldAt(row, payloadField, sol::make_object(lua, IRMath::vec3(1, 2, 3)));
    sol::object afterUserdata = typed->readFieldAt(row, payloadField, lua);
    EXPECT_EQ(afterUserdata.get_type(), sol::type::table) << "vec3 userdata write landed";
    EXPECT_EQ(afterUserdata.as<sol::table>().get<sol::optional<int>>("marker"), 7)
        << "stored table was replaced by the userdata write";
}

TEST_F(LuaComponentTest, Vec4FieldsAreNotModifierTargetable) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('QuatModTarget', {\n"
        "    rot = { type = 'quat', default = { 0, 0, 0, 1 } },\n"
        "})\n"
        "return C.fields.rot.bindingId"
    );
    ASSERT_TRUE(result.valid());
    EXPECT_EQ(result.get<lua_Integer>(), static_cast<lua_Integer>(IRComponents::kInvalidFieldId));
}

TEST_F(LuaComponentTest, Vec3FieldsAreNotModifierTargetable) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('VecModTarget', {\n"
        "    pos = { type = 'vec3', default = { 0, 0, 0 } },\n"
        "})\n"
        "return C.fields.pos.bindingId"
    );
    ASSERT_TRUE(result.valid());
    EXPECT_EQ(result.get<lua_Integer>(), static_cast<lua_Integer>(IRComponents::kInvalidFieldId));
}

// ---- Archetype-move correctness -------------------------------------------

struct ArchetypeMoveMarker {};

TEST_F(LuaComponentTest, ArchetypeMovePreservesLuaTypedColumnValues) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(
        lua.safe_script("C_Hp = IRComponent.register('HpMove', { current = 100, max = 100 })")
            .valid()
    );
    const IREntity::ComponentId componentId = m_entity_manager.getComponentTypeByName("HpMove");

    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, componentId);

    {
        auto [data, row] = m_entity_manager.getComponentDataAndRow(e, componentId);
        auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);
        const sol::object writeVal = sol::make_object(lua, 75);
        typed->writeFieldAt(row, typed->findFieldIndex("current"), writeVal);
    }

    // Trigger an archetype move by adding an unrelated component.
    IREntity::setComponent(e, ArchetypeMoveMarker{});

    auto [data, row] = m_entity_manager.getComponentDataAndRow(e, componentId);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);
    const auto &col = typed->columnAt(typed->findFieldIndex("current"));
    const auto *intCol = std::get_if<std::vector<std::int32_t>>(&col);
    ASSERT_NE(intCol, nullptr);
    EXPECT_EQ((*intCol)[row], 75);
}

TEST_F(LuaComponentTest, WholeNodeAttachPreservesLuaTypedColumnValuesInRowOrder) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(
        lua.safe_script("C_Hp = IRComponent.register('HpNodeMove', { current = 100 })").valid()
    );
    const IREntity::ComponentId componentId = m_entity_manager.getComponentTypeByName("HpNodeMove");

    std::vector<IREntity::EntityId> entities;
    for (int i = 0; i < 3; ++i) {
        const IREntity::EntityId e = IREntity::createEntity();
        m_entity_manager.addComponentDynamic(e, componentId);
        auto [data, row] = m_entity_manager.getComponentDataAndRow(e, componentId);
        auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);
        typed->writeFieldAt(row, typed->findFieldIndex("current"), sol::make_object(lua, 10 + i));
        entities.push_back(e);
    }

    IREntity::setComponentForNodeDeferred(
        *m_entity_manager.findRecord(entities[0])->archetypeNode,
        std::vector<ArchetypeMoveMarker>(entities.size())
    );
    IREntity::flushStructuralChanges();

    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(IREntity::getComponentOptional<ArchetypeMoveMarker>(entities[i]).has_value());
        auto [data, row] = m_entity_manager.getComponentDataAndRow(entities[i], componentId);
        ASSERT_NE(data, nullptr);
        EXPECT_EQ(row, i);
        auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);
        const auto &col = typed->columnAt(typed->findFieldIndex("current"));
        const auto *intCol = std::get_if<std::vector<std::int32_t>>(&col);
        ASSERT_NE(intCol, nullptr);
        EXPECT_EQ((*intCol)[row], 10 + i);
    }
}

TEST_F(LuaComponentTest, RemoveLuaComponentDropsFromArchetype) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(
        lua.safe_script("C_Hp = IRComponent.register('HpRm', { current = 100, max = 100 })").valid()
    );
    const IREntity::ComponentId componentId = m_entity_manager.getComponentTypeByName("HpRm");

    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, componentId);
    EXPECT_TRUE(m_entity_manager.hasComponent(e, componentId));

    m_entity_manager.removeComponentDynamic(e, componentId);
    EXPECT_FALSE(m_entity_manager.hasComponent(e, componentId));
}

// ---- Field index + index-style accessors -----------------------------------

TEST_F(LuaComponentTest, FieldHandleExposesIndex) {
    auto &lua = m_lua.lua();
    // field.index must be a non-negative integer, distinct across all fields.
    auto result = lua.safe_script(
        "local C = IRComponent.register('IdxComp', { hp = 100, mp = 50, name = 'hero' })\n"
        "return C.fields.hp.index, C.fields.mp.index, C.fields.name.index"
    );
    ASSERT_TRUE(result.valid());
    auto [hpIdx, mpIdx, nameIdx] = result.get<std::tuple<lua_Integer, lua_Integer, lua_Integer>>();
    EXPECT_GE(hpIdx, 0);
    EXPECT_GE(mpIdx, 0);
    EXPECT_GE(nameIdx, 0);
    EXPECT_NE(hpIdx, mpIdx);
    EXPECT_NE(hpIdx, nameIdx);
    EXPECT_NE(mpIdx, nameIdx);
}

TEST_F(LuaComponentTest, FieldIndexMatchesFindFieldIndex) {
    auto &lua = m_lua.lua();
    // The index in the Lua handle must equal findFieldIndex's result for the same name.
    ASSERT_TRUE(lua.safe_script(
                       "C_Score = IRComponent.register('Score', { value = 0 })\n"
                       "scoreIdx = C_Score.fields.value.index"
    )
                    .valid());
    const IREntity::ComponentId cid = m_entity_manager.getComponentTypeByName("Score");
    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, cid);

    auto [data, row] = m_entity_manager.getComponentDataAndRow(e, cid);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);
    const int cppIdx = typed->findFieldIndex("value");
    ASSERT_GE(cppIdx, 0);

    auto idxResult = lua.safe_script("return scoreIdx");
    ASSERT_TRUE(idxResult.valid());
    EXPECT_EQ(idxResult.get<lua_Integer>(), static_cast<lua_Integer>(cppIdx));
}

TEST_F(LuaComponentTest, IndexStyleSetGetRoundTrip) {
    // Verify readFieldAt / writeFieldAt work correctly at the C++ level using
    // the index exposed via the Lua handle — the same index getLuaField /
    // setLuaField will use at runtime.
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script(
                       "C_Energy = IRComponent.register('Energy', { level = 0 })\n"
                       "energyIdx = C_Energy.fields.level.index"
    )
                    .valid());
    const IREntity::ComponentId cid = m_entity_manager.getComponentTypeByName("Energy");
    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, cid);

    auto [data, row] = m_entity_manager.getComponentDataAndRow(e, cid);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);

    auto idxResult = lua.safe_script("return energyIdx");
    ASSERT_TRUE(idxResult.valid());
    const int fieldIdx = static_cast<int>(idxResult.get<lua_Integer>());

    typed->writeFieldAt(row, fieldIdx, sol::make_object(lua, 42));
    sol::object readBack = typed->readFieldAt(row, fieldIdx, lua);
    ASSERT_TRUE(readBack.is<int>());
    EXPECT_EQ(readBack.as<int>(), 42);
}

TEST_F(LuaComponentTest, IndexStyleLuaSetGet) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(
        lua.safe_script("C_Mana = IRComponent.register('Mana', { current = 100, max = 200 })")
            .valid()
    );
    const IREntity::ComponentId cid = m_entity_manager.getComponentTypeByName("Mana");
    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, cid);

    // Register a C++ helper so Lua can get a typed entity handle.
    lua["_makeHandle"] = [e]() -> IRScript::LuaEntity { return IRScript::LuaEntity{e}; };
    auto result = lua.safe_script(
        "local ent = _makeHandle()\n"
        "local idx = C_Mana.fields.current.index\n"
        "IREntity.setLuaField(ent, C_Mana, idx, 77)\n"
        "return IREntity.getLuaField(ent, C_Mana, idx)"
    );
    ASSERT_TRUE(result.valid());
    EXPECT_EQ(result.get<int>(), 77);
}

TEST_F(LuaComponentTest, IndexStyleTableStyleAccessorsUnchanged) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script("C_Shield = IRComponent.register('Shield', { hp = 50 })").valid());
    const IREntity::ComponentId cid = m_entity_manager.getComponentTypeByName("Shield");
    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, cid);

    lua["_makeHandle"] = [e]() -> IRScript::LuaEntity { return IRScript::LuaEntity{e}; };
    auto result = lua.safe_script("return IREntity.getLuaComponent(_makeHandle(), C_Shield).hp");
    ASSERT_TRUE(result.valid());
    EXPECT_EQ(result.get<int>(), 50);
}

TEST_F(LuaComponentTest, IndexStyleOutOfRangeRaisesLuaError) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script("C_Tag = IRComponent.register('Tag', { label = 'x' })").valid());
    const IREntity::ComponentId cid = m_entity_manager.getComponentTypeByName("Tag");
    IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, cid);

    lua["_makeHandle"] = [e]() -> IRScript::LuaEntity { return IRScript::LuaEntity{e}; };

    auto getResult = lua.safe_script(
        "IREntity.getLuaField(_makeHandle(), C_Tag, 999)",
        sol::script_pass_on_error
    );
    EXPECT_FALSE(getResult.valid());
    sol::error getErr = getResult;
    EXPECT_NE(std::string(getErr.what()).find("999"), std::string::npos);

    auto setResult = lua.safe_script(
        "IREntity.setLuaField(_makeHandle(), C_Tag, 999, 'oops')",
        sol::script_pass_on_error
    );
    EXPECT_FALSE(setResult.valid());
    sol::error setErr = setResult;
    EXPECT_NE(std::string(setErr.what()).find("999"), std::string::npos);
}

// ---- Singleton -----------------------------------------------------

// `LuaEntity` is opaque to Lua under `bindLuaDrivenEcs()` alone (no
// usertype registration). The behavior we care about is "subsequent
// calls land on the same entity", which is observable via field-state
// persistence: write through the first handle, read through a second,
// and a properly cached singleton returns the written value.
TEST_F(LuaComponentTest, SingletonCachesAcrossCalls) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "local C = IRComponent.register('GameRules', { score = 0, level = 1 })\n"
        "local a = IREntity.singleton(C)\n"
        "IREntity.setLuaField(a, C, C.fields.score.index, 42)\n"
        "IREntity.setLuaField(a, C, C.fields.level.index, 7)\n"
        // Re-fetch the singleton; mutations must persist on a second call.
        "local b = IREntity.singleton(C)\n"
        "return IREntity.getLuaField(b, C, C.fields.score.index), "
        "       IREntity.getLuaField(b, C, C.fields.level.index)"
    );
    ASSERT_TRUE(result.valid());
    auto [score, level] = result.get<std::tuple<lua_Integer, lua_Integer>>();
    EXPECT_EQ(score, 42);
    EXPECT_EQ(level, 7);
}

TEST_F(LuaComponentTest, SingletonInteropsWithCppApi) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script(
                       "C_Counter = IRComponent.register('Counter', { value = 0 })\n"
                       "IREntity.setLuaField(IREntity.singleton(C_Counter), C_Counter, "
                       "                     C_Counter.fields.value.index, 17)"
    )
                    .valid());

    // C++ side reaches the same singleton via the typeName lookup.
    const IREntity::ComponentId cid = m_entity_manager.getComponentTypeByName("Counter");
    ASSERT_NE(cid, IREntity::kNullComponent);
    const IREntity::EntityId cppEntity = m_entity_manager.getOrCreateSingletonByComponentId(cid);
    auto [data, row] = m_entity_manager.getComponentDataAndRow(cppEntity, cid);
    ASSERT_NE(data, nullptr);
    auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(data);
    sol::object value = typed->readFieldAt(row, 0, lua);
    EXPECT_EQ(value.as<lua_Integer>(), 17);
}

// ---- Registry enumeration (IRComponent.list / luaTypedComponents) ---------

class LuaComponentRegister : public LuaComponentTest {};

TEST_F(LuaComponentRegister, ListEnumeratesLuaTypedComponents) {
    IRScript::bindLuaType<IRComponents::C_ZoomLevel>(m_lua);
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "IRComponent.register('Alpha', { count = 0, scale = { type = 'float', default = 1 } })\n"
        "IRComponent.register('Beta', { flag = true })\n"
        "local list = IRComponent.list()\n"
        "local alphaTypes = {}\n"
        "for _, f in ipairs(list[1].fields) do alphaTypes[f.name] = f.type end\n"
        "return #list, list[1].name, #list[1].fields, list[2].name, #list[2].fields,\n"
        "       list[2].fields[1].name, alphaTypes.count, alphaTypes.scale",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    auto
        [count, firstName, firstFields, secondName, secondFields, betaField, countType, scaleType] =
            result.get<std::tuple<
                int,
                std::string,
                int,
                std::string,
                int,
                std::string,
                std::string,
                std::string>>();
    EXPECT_EQ(count, 2);
    EXPECT_EQ(firstName, "Alpha");
    EXPECT_EQ(firstFields, 2);
    EXPECT_EQ(secondName, "Beta");
    EXPECT_EQ(secondFields, 1);
    EXPECT_EQ(betaField, "flag");
    EXPECT_EQ(countType, "int32");
    EXPECT_EQ(scaleType, "float");

    const auto &components = m_lua.luaTypedComponents();
    ASSERT_EQ(components.size(), 2u);
    EXPECT_EQ(components[0].name_, "Alpha");
    EXPECT_EQ(components[0].componentId_, m_entity_manager.getComponentTypeByName("Alpha"));
    EXPECT_EQ(components[1].name_, "Beta");
    ASSERT_EQ(components[1].fields_.size(), 1u);
    EXPECT_EQ(components[1].fields_[0].type_, IRScript::LuaFieldType::BOOL);
    for (const auto &component : components) {
        EXPECT_NE(component.name_, "C_ZoomLevel");
    }
}

TEST_F(LuaComponentRegister, DuplicateNameRaises) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script("IRComponent.register('Twice', { x = 0, y = 0 })").valid());
    auto result =
        lua.safe_script("IRComponent.register('Twice', { z = 0 })", sol::script_pass_on_error);
    ASSERT_FALSE(result.valid());
    const sol::error err = result;
    EXPECT_NE(std::string{err.what()}.find("'Twice'"), std::string::npos);

    const auto &components = m_lua.luaTypedComponents();
    ASSERT_EQ(components.size(), 1u);
    EXPECT_EQ(components[0].name_, "Twice");
    EXPECT_EQ(components[0].fields_.size(), 2u);
}

TEST_F(LuaComponentRegister, CoexistenceOffRejectsCppBoundName) {
    IRScript::bindLuaType<IRComponents::C_ZoomLevel>(m_lua);
    auto &lua = m_lua.lua();
    auto adopted = lua.safe_script(
        "return IRComponent.register('C_ZoomLevel', {}) == IRComponent.C_ZoomLevel",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(adopted.valid()) << sol::error{adopted}.what();
    EXPECT_TRUE(adopted.get<bool>());

    m_lua.setCodegenCoexistence(false);
    auto result = lua.safe_script(
        "IRComponent.register('C_ZoomLevel', { weight = 1 })",
        sol::script_pass_on_error
    );
    ASSERT_FALSE(result.valid());
    const sol::error err = result;
    EXPECT_NE(std::string{err.what()}.find("'C_ZoomLevel'"), std::string::npos);
    EXPECT_NE(std::string{err.what()}.find("C++ component"), std::string::npos);
    EXPECT_TRUE(m_lua.luaTypedComponents().empty());
}

// ---- Inline array fields (`count = K`) ------------------------------------

class LuaComponentRegisterArray : public LuaComponentTest {
  protected:
    LuaComponentRegisterArray() {
        m_lua.lua()["newEntity"] = [] { return IRScript::LuaEntity{IREntity::createEntity()}; };
    }

    void run(const std::string &source) {
        auto result = m_lua.lua().safe_script(source, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    }

    std::string registerError(const std::string &field) {
        auto result = m_lua.lua().safe_script(
            "IRComponent.register('BadArray', { hist = " + field + " })",
            sol::script_pass_on_error
        );
        return result.valid() ? std::string{} : std::string{sol::error{result}.what()};
    }

    std::vector<double> elements(IREntity::EntityId entity, const char *component) {
        const IREntity::ComponentId id = m_entity_manager.getComponentTypeByName(component);
        auto [data, row] = m_entity_manager.getComponentDataAndRow(entity, id);
        if (data == nullptr) {
            return {};
        }
        const auto *typed = static_cast<const IRScript::IComponentDataLuaTyped *>(data);
        const int field = typed->findFieldIndex("hist");
        std::vector<double> values;
        for (int element = 0; element < typed->schema()[field].count_; ++element) {
            values.push_back(typed->readElementAt(row, field, element));
        }
        return values;
    }
};

TEST_F(LuaComponentRegisterArray, HandleReportsCountAndNoBinding) {
    auto result = m_lua.lua().safe_script(
        "local C = IRComponent.register('Handle', {\n"
        "    hist = { type = 'float', count = 8, default = 0 },\n"
        "    ids = { type = 'int32', count = 64 },\n"
        "    speed = 0.5,\n"
        "})\n"
        "local listed = {}\n"
        "for _, f in ipairs(IRComponent.list()[1].fields) do listed[f.name] = f.count end\n"
        "return C.fields.hist.count, C.fields.hist.type, C.fields.ids.count,\n"
        "       C.fields.speed.count, C.fields.hist.bindingId, C.fields.speed.bindingId,\n"
        "       listed.hist, listed.speed",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    auto [count, type, ids, speed, arrayBinding, scalarBinding, listedArray, listedScalar] =
        result.get<std::tuple<int, std::string, int, int, lua_Integer, lua_Integer, int, int>>();
    EXPECT_EQ(count, 8);
    EXPECT_EQ(type, "float");
    EXPECT_EQ(ids, 64);
    EXPECT_EQ(speed, 1);
    EXPECT_EQ(arrayBinding, static_cast<lua_Integer>(IRComponents::kInvalidFieldId));
    EXPECT_NE(scalarBinding, static_cast<lua_Integer>(IRComponents::kInvalidFieldId));
    EXPECT_EQ(listedArray, 8);
    EXPECT_EQ(listedScalar, 1);
}

TEST_F(LuaComponentRegisterArray, InvalidDeclarationsRaise) {
    const std::vector<std::pair<std::string, std::string>> cases{
        {"{ type = 'float', count = 0 }", "whole number in 1..64"},
        {"{ type = 'float', count = 65 }", "whole number in 1..64"},
        {"{ type = 'float', count = -1 }", "whole number in 1..64"},
        {"{ type = 'float', count = 2.5 }", "whole number in 1..64"},
        {"{ type = 'float', count = '8' }", "whole number in 1..64"},
        {"{ type = 'vec3', count = 4 }", "only int32 and float"},
        {"{ type = 'bool', count = 4 }", "only int32 and float"},
        {"{ type = 'float', count = 4, default = { 1, 2 } }", "must be one number"},
    };
    for (const auto &[field, expected] : cases) {
        const std::string error = registerError(field);
        EXPECT_NE(error.find("BadArray.hist"), std::string::npos) << field << ": " << error;
        EXPECT_NE(error.find(expected), std::string::npos) << field << ": " << error;
    }
}

TEST_F(LuaComponentRegisterArray, DefaultFillsEveryElementContiguously) {
    run("C = IRComponent.register('Fill', { hist = { type = 'int32', count = 3, default = 7 } })\n"
        "a, b = newEntity(), newEntity()\n"
        "IREntity.addLuaComponent(a, C)\n"
        "IREntity.addLuaComponent(b, C, { hist = { 1, 2, 3 } })");
    const IREntity::ComponentId id = m_entity_manager.getComponentTypeByName("Fill");
    const auto entity = m_lua.lua()["a"].get<IRScript::LuaEntity>().entity;
    auto [data, row] = m_entity_manager.getComponentDataAndRow(entity, id);
    ASSERT_NE(data, nullptr);
    const auto *typed = static_cast<const IRScript::IComponentDataLuaTyped *>(data);
    EXPECT_EQ(typed->size(), 2);
    EXPECT_EQ(
        std::get<std::vector<std::int32_t>>(typed->columnAt(0)),
        (std::vector<std::int32_t>{7, 7, 7, 1, 2, 3})
    );
}

TEST_F(LuaComponentRegisterArray, ShortSequencesTakeTheDefaultForTheRest) {
    run("C = IRComponent.register('Short', { hist = { type = 'float', count = 4, default = 9 } })\n"
        "e = newEntity()\n"
        "IREntity.addLuaComponent(e, C, { hist = { 1, 2, 3, 4 } })");
    const auto entity = m_lua.lua()["e"].get<IRScript::LuaEntity>().entity;
    EXPECT_EQ(elements(entity, "Short"), (std::vector<double>{1, 2, 3, 4}));
    run("IREntity.setLuaField(e, C, C.fields.hist.index, { 5, 6 })");
    EXPECT_EQ(elements(entity, "Short"), (std::vector<double>{5, 6, 9, 9}));
    run("IREntity.setLuaField(e, C, C.fields.hist.index, {})");
    EXPECT_EQ(elements(entity, "Short"), (std::vector<double>{9, 9, 9, 9}));
}

TEST_F(LuaComponentRegisterArray, ValuesThatAreNotANumberSequenceLeaveTheFieldUnchanged) {
    run("C = IRComponent.register('Keep', { hist = { type = 'int32', count = 3, default = 0 } })\n"
        "e = newEntity()\n"
        "IREntity.addLuaComponent(e, C, { hist = { 1, 2, 3 } })");
    const auto entity = m_lua.lua()["e"].get<IRScript::LuaEntity>().entity;
    for (const char *value :
         {"4",
          "{ 4, 5, 6, 7 }",
          "{ 4, 'x' }",
          "{ 4, 5.5 }",
          "{ [0] = 4, 5 }",
          "{ [1] = 4, [3] = 5 }",
          "{ x = 4 }"}) {
        run(std::string{"IREntity.setLuaField(e, C, C.fields.hist.index, "} + value + ")");
        EXPECT_EQ(elements(entity, "Keep"), (std::vector<double>{1, 2, 3})) << value;
    }
}

TEST_F(LuaComponentRegisterArray, RowReadsReturnOneBasedSequences) {
    auto result = m_lua.lua().safe_script(
        "local C = IRComponent.register('Read', { hist = { type = 'float', count = 3, default = 2 "
        "} })\n"
        "local e = newEntity()\n"
        "IREntity.addLuaComponent(e, C, { hist = { 0.5 } })\n"
        "local h = IREntity.getLuaComponent(e, C).hist\n"
        "return #h, h[1], h[2], h[3]",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_EQ(
        (result.get<std::tuple<int, double, double, double>>()),
        (std::tuple<int, double, double, double>{3, 0.5, 2.0, 2.0})
    );
}

TEST_F(LuaComponentRegisterArray, ArchetypeMoveAndSwapRemoveKeepEveryRowsElements) {
    run("C = IRComponent.register('Move', { hist = { type = 'float', count = 3, default = 0 } })\n"
        "Other = IRComponent.register('MoveOther', { n = 1 })\n"
        "e = {}\n"
        "for i = 0, 3 do\n"
        "    e[i] = newEntity()\n"
        "    IREntity.addLuaComponent(e[i], C, { hist = { i * 10 + 1, i * 10 + 2, i * 10 + 3 } })\n"
        "end");
    const sol::table handles = m_lua.lua()["e"];
    const auto entity = [&](int i) { return handles[i].get<IRScript::LuaEntity>().entity; };
    const auto expected = [](int i) {
        return std::vector<double>{i * 10.0 + 1, i * 10.0 + 2, i * 10.0 + 3};
    };

    run("IREntity.addLuaComponent(e[1], Other)");
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(elements(entity(i), "Move"), expected(i)) << "after the move, entity " << i;
    }

    m_entity_manager.destroyEntity(entity(0));
    IREntity::flushStructuralChanges();
    for (int i = 1; i < 4; ++i) {
        EXPECT_EQ(elements(entity(i), "Move"), expected(i)) << "after the remove, entity " << i;
    }
}

TEST_F(LuaComponentRegisterArray, BatchArchetypeMoveKeepsEveryRowsElements) {
    run("C = IRComponent.register('Batch', { hist = { type = 'int32', count = 2, default = 0 } })\n"
        "e = {}\n"
        "for i = 0, 2 do\n"
        "    e[i] = newEntity()\n"
        "    IREntity.addLuaComponent(e[i], C, { hist = { i, i + 100 } })\n"
        "end");
    const sol::table handles = m_lua.lua()["e"];
    const auto entity = [&](int i) { return handles[i].get<IRScript::LuaEntity>().entity; };
    IREntity::setComponentForNodeDeferred(
        *m_entity_manager.findRecord(entity(0))->archetypeNode,
        std::vector<ArchetypeMoveMarker>(3)
    );
    IREntity::flushStructuralChanges();
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(elements(entity(i), "Batch"), (std::vector<double>{i + 0.0, i + 100.0}));
    }
}

} // namespace
