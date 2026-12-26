#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/script/lua_archetype_view.hpp>
#include <irreden/script/lua_binding_traits.hpp>
#include <irreden/script/lua_component_data.hpp>
#include <irreden/script/lua_script.hpp>

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

// Test-only components with sol2 bindings using member pointers, so the
// Lua side can both read and write fields directly. Most of the engine's
// existing `*_lua.hpp` bindings expose getters as lambdas (read-only); a
// production migration to sol::property pairs is out of scope for T-101.
// Using member-pointer bindings here is the cleanest way to verify the
// shared-ComponentId-space round-trip claim from the plan.

struct TestPos {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct TestVel {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// Tag — used to demonstrate that a Lua-defined component participates
// in archetype filtering through the same ComponentId space as the C++
// types above.
struct LuaSysTestMarker {};

} // namespace

namespace IRScript {
template <> inline constexpr bool kHasLuaBinding<TestPos> = true;
template <> inline constexpr bool kHasLuaBinding<TestVel> = true;

template <> inline void bindLuaType<TestPos>(LuaScript &script) {
    script.registerType<TestPos, TestPos(), TestPos(float, float, float)>(
        "TestPos",
        "x",
        &TestPos::x,
        "y",
        &TestPos::y,
        "z",
        &TestPos::z
    );
}

template <> inline void bindLuaType<TestVel>(LuaScript &script) {
    script.registerType<TestVel, TestVel(), TestVel(float, float, float)>(
        "TestVel",
        "x",
        &TestVel::x,
        "y",
        &TestVel::y,
        "z",
        &TestVel::z
    );
}
} // namespace IRScript

namespace {

class LuaSystemRegisterTest : public testing::Test {
  protected:
    LuaSystemRegisterTest()
        : m_lua{}
        , m_entity_manager{}
        , m_system_manager{} {
        m_lua.bindLuaDrivenEcs();
        m_lua.registerTypeFromTraits<TestPos>();
        m_lua.registerTypeFromTraits<TestVel>();
    }

    // m_lua first so its sol::state outlives sol::function-bearing columns
    // held by the EntityManager. See test/CLAUDE.md §"Lua seam tests".
    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

// ---- Acceptance criterion 1 -------------------------------------------------
//
// Lua system iterates a mix of C++-defined components alongside a
// Lua-defined tag, and writes back to a C++ component. C++ side reads
// the change.

TEST_F(LuaSystemRegisterTest, MixedCppAndLuaDefinedComponentsRoundTrip) {
    auto &lua = m_lua.lua();

    // Tag the entity with a Lua-defined "Marker" so the system's
    // archetype filter has to resolve a name from the runtime
    // ComponentId space.
    ASSERT_TRUE(lua.safe_script("Marker = IRComponent.register('Marker', { dummy = 0 })").valid());

    auto entityIncluded =
        IREntity::createEntity(TestPos{1.0f, 2.0f, 3.0f}, TestVel{10.0f, 20.0f, 30.0f});
    auto entityExcluded =
        IREntity::createEntity(TestPos{0.0f, 0.0f, 0.0f}, TestVel{0.0f, 0.0f, 0.0f});

    lua["entityIncluded"] = static_cast<lua_Integer>(entityIncluded);

    auto registerResult = lua.safe_script(
        R"(
        IREntity.addLuaComponent(LuaEntity.new(entityIncluded), Marker)
        sysId = IRSystem.registerSystem({
            name = 'MoveByVelocity',
            components = { 'TestPos', 'TestVel', 'Marker' },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    local pos = arch.TestPos:at(i)
                    local vel = arch.TestVel:at(i)
                    arch.TestPos:setAt(i, TestPos.new(pos.x + vel.x, pos.y + vel.y, pos.z + vel.z))
                end
            end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(registerResult.valid()) << sol::error{registerResult}.what();
    IRSystem::SystemId sysId = registerResult.get<lua_Integer>();
    EXPECT_LT(sysId, m_system_manager.getSystemCount());

    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysId});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    // Included entity moved by velocity — Lua wrote, C++ reads.
    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entityIncluded).x, 11.0f);
    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entityIncluded).y, 22.0f);
    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entityIncluded).z, 33.0f);

    // Untagged entity untouched — Marker filter held.
    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entityExcluded).x, 0.0f);
    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entityExcluded).y, 0.0f);
    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entityExcluded).z, 0.0f);
}

// ---- Acceptance criterion 2 -------------------------------------------------
//
// Body fires once per matching archetype per tick — not once per entity.

TEST_F(LuaSystemRegisterTest, BodyFiresOncePerArchetypeNotPerEntity) {
    auto &lua = m_lua.lua();

    // Three entities in a single archetype (TestPos + TestVel).
    for (int i = 0; i < 3; ++i) {
        IREntity::createEntity(TestPos{}, TestVel{});
    }

    lua["bodyCallCount"] = 0;
    auto registerResult = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'Counter',
            components = { 'TestPos', 'TestVel' },
            tick = function(arch)
                bodyCallCount = bodyCallCount + 1
            end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(registerResult.valid()) << sol::error{registerResult}.what();
    IRSystem::SystemId sysId = registerResult.get<lua_Integer>();

    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysId});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    // One archetype matched, one body invocation — even though three
    // entities share that archetype.
    EXPECT_EQ(lua["bodyCallCount"].get<int>(), 1);
}

TEST_F(LuaSystemRegisterTest, EmptyComponentsUsesHandleReadsAsMatchedSet) {
    auto &lua = m_lua.lua();
    IREntity::createEntity(TestPos{1.0f, 2.0f, 3.0f});
    lua["rowsObserved"] = 0;
    auto registerResult = lua.safe_script(
        R"(
        return IRSystem.registerSystem({
            name = 'ReadsOnly',
            components = {},
            reads = { IRComponent.TestPos },
            tick = function(arch)
                rowsObserved = rowsObserved + arch.length
            end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(registerResult.valid()) << sol::error{registerResult}.what();
    m_system_manager.executeSystem(registerResult.get<lua_Integer>());
    EXPECT_EQ(lua["rowsObserved"].get<int>(), 1);
}

TEST_F(LuaSystemRegisterTest, CodegenModeStillValidatesCompleteSpec) {
    m_lua.setEcsDefaultMode(IRScript::EcsMode::CODEGEN);
    auto result = m_lua.lua().safe_script(
        "IRSystem.registerSystem({ name = 'Incomplete', components = {} })",
        sol::script_pass_on_error
    );
    ASSERT_FALSE(result.valid());
    EXPECT_NE(std::string{sol::error{result}.what()}.find("tick"), std::string::npos);
}

TEST_F(LuaSystemRegisterTest, CodegenModeReturnsZeroWithoutRegisteredName) {
    m_lua.setEcsDefaultMode(IRScript::EcsMode::CODEGEN);
    auto result = m_lua.lua().safe_script(
        R"(
        return IRSystem.registerSystem({
            name = 'NotCodegenRegistered',
            components = { IRComponent.TestPos },
            tick = function() end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_EQ(result.get<lua_Integer>(), 0);
}

TEST_F(LuaSystemRegisterTest, CodegenModeReturnsZeroForEvalSystemWithSameName) {
    (void)IRSystem::createFrameSystem("Throwaway", []() {});
    auto evalResult = m_lua.lua().safe_script(
        R"(
        return IRSystem.registerSystem({
            name = 'Same',
            mode = 'eval',
            components = { IRComponent.TestPos },
            tick = function() end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(evalResult.valid()) << sol::error{evalResult}.what();
    ASSERT_NE(evalResult.get<lua_Integer>(), 0);

    m_lua.setEcsDefaultMode(IRScript::EcsMode::CODEGEN);
    auto codegenResult = m_lua.lua().safe_script(
        R"(
        return IRSystem.registerSystem({
            name = 'Same',
            components = { IRComponent.TestPos },
            tick = function() end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(codegenResult.valid()) << sol::error{codegenResult}.what();
    EXPECT_EQ(codegenResult.get<lua_Integer>(), 0);
}

// ---- Acceptance criterion 3 -------------------------------------------------
//
// Unbound C++ component name fails fast at registerSystem, with an
// error pointing at the lua_component_pack.

TEST_F(LuaSystemRegisterTest, UnboundComponentNameFailsAtRegisterTime) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        R"(
        IRSystem.registerSystem({
            name = 'BogusSys',
            components = { 'C_NotBoundAnywhere' },
            tick = function(arch) end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_FALSE(result.valid());
    sol::error err = result;
    const std::string msg = err.what();
    EXPECT_NE(msg.find("C_NotBoundAnywhere"), std::string::npos);
    EXPECT_NE(msg.find("lua_component_pack"), std::string::npos);
}

// `entry.is<sol::table>()` reads TRUE for userdata, so
// `resolveComponentEntry` must reject userdata before handling a table.
// Otherwise, indexing `componentId` on TestPos produces the resolver's
// "missing componentId" message instead of the generic wrong-shape message.
TEST_F(LuaSystemRegisterTest, UserdataComponentEntryFailsWithGenericMessage) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        R"(
        IRSystem.registerSystem({
            name = 'BogusUserdataSys',
            components = { TestPos.new(1, 2, 3) },
            tick = function(arch) end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_FALSE(result.valid());
    sol::error err = result;
    const std::string msg = err.what();
    EXPECT_NE(
        msg.find("must be a string name or an IRComponent.register handle"),
        std::string::npos
    ) << msg;
}

// ---- Acceptance criterion 4 -------------------------------------------------
//
// registerSystem returns a SystemId that Lua can hold; SystemManager
// can run it through the pipeline machinery just like a templated system.

TEST_F(LuaSystemRegisterTest, ReturnsSystemIdUsableInPipeline) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "return IRSystem.registerSystem({ name = 'Ret', components = { 'TestPos' }, "
        "tick = function() end })"
    );
    ASSERT_TRUE(result.valid());
    const lua_Integer sysId = result.get<lua_Integer>();
    // SystemIds start at 0 in a fresh SystemManager, so the meaningful
    // round-trip check is "the returned id is in range and the
    // pipeline accepts it" rather than "id > 0".
    EXPECT_GE(sysId, 0);
    EXPECT_LT(sysId, m_system_manager.getSystemCount());

    m_system_manager.registerPipeline(
        IRTime::Events::UPDATE,
        {static_cast<IRSystem::SystemId>(sysId)}
    );
    m_system_manager.executePipeline(IRTime::Events::UPDATE);
    EXPECT_STREQ(m_system_manager.getSystemName(sysId).c_str(), "Ret");
}

// ---- Lua-only iteration -----------------------------------------------------
//
// Lua-defined component columns can be iterated, mutated, and read back
// through `LuaTypedColumnView` without crossing back to C++ between
// per-row operations.

TEST_F(LuaSystemRegisterTest, LuaOnlyComponentColumnsRoundTrip) {
    auto &lua = m_lua.lua();
    auto setup = lua.safe_script(R"(
        Hp = IRComponent.register('Hp', { current = 100, max = 100 })
        Tag = IRComponent.register('Tag', { kind = 0 })
    )");
    ASSERT_TRUE(setup.valid());

    const IREntity::ComponentId hpId = m_entity_manager.getComponentTypeByName("Hp");
    const IREntity::ComponentId tagId = m_entity_manager.getComponentTypeByName("Tag");
    ASSERT_GT(hpId, 0u);
    ASSERT_GT(tagId, 0u);

    for (int i = 0; i < 4; ++i) {
        auto e = IREntity::createEntity();
        m_entity_manager.addComponentDynamic(e, hpId);
        m_entity_manager.addComponentDynamic(e, tagId);
    }

    auto regResult = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'Damage',
            components = { 'Hp', 'Tag' },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    local cur = arch.Hp:getField(i, 'current')
                    arch.Hp:setField(i, 'current', cur - 10)
                end
            end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(regResult.valid()) << sol::error{regResult}.what();
    const IRSystem::SystemId sysId = regResult.get<lua_Integer>();

    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysId});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    // Each entity dropped from 100 to 90 in one tick.
    auto nodes = IREntity::queryArchetypeNodesSimple({hpId, tagId});
    int totalRows = 0;
    for (auto *node : nodes) {
        auto *typed =
            static_cast<IRScript::IComponentDataLuaTyped *>(node->components_.at(hpId).get());
        const int currentIdx = typed->findFieldIndex("current");
        const auto *col = std::get_if<std::vector<std::int32_t>>(&typed->columnAt(currentIdx));
        ASSERT_NE(col, nullptr);
        for (auto v : *col) {
            EXPECT_EQ(v, 90);
            ++totalRows;
        }
    }
    EXPECT_EQ(totalRows, 4);
}

// ---- entityAt provides id access without copying the column --------------

TEST_F(LuaSystemRegisterTest, EntityAtSurfacesEntityIdsToLua) {
    auto &lua = m_lua.lua();
    auto e0 = IREntity::createEntity(TestPos{}, TestVel{});
    auto e1 = IREntity::createEntity(TestPos{}, TestVel{});

    lua["seenIds"] = lua.create_table();
    auto regResult = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'CollectIds',
            components = { 'TestPos', 'TestVel' },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    table.insert(seenIds, arch.entityAt(i))
                end
            end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(regResult.valid()) << sol::error{regResult}.what();
    const IRSystem::SystemId sysId = regResult.get<lua_Integer>();

    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysId});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    sol::table seen = lua["seenIds"];
    EXPECT_EQ(seen.size(), 2u);
    // archetype iteration order is not guaranteed; assert membership.
    std::set<IREntity::EntityId> ids;
    for (std::size_t i = 1; i <= seen.size(); ++i) {
        ids.insert(seen.get<IREntity::EntityId>(i));
    }
    EXPECT_TRUE(ids.count(e0));
    EXPECT_TRUE(ids.count(e1));
}

// ---- T-103: replaceSystemBody hot-reload -----------------------------------
//
// `IRSystem.replaceSystemBody(systemId, newFn)` reseats the tick body
// of an already-registered Lua system in place. The system's id,
// archetype filter, and pipeline membership are unchanged; the next
// tick on `systemId` invokes `newFn`.

TEST_F(LuaSystemRegisterTest, ReplaceSystemBodyChangesNextTickBehavior) {
    auto &lua = m_lua.lua();
    auto entity = IREntity::createEntity(TestPos{0.0f, 0.0f, 0.0f}, TestVel{1.0f, 0.0f, 0.0f});
    lua["entity"] = static_cast<lua_Integer>(entity);

    // Register: original body adds vel.x. After one UPDATE, x == 1.0.
    auto regResult = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'Move',
            components = { 'TestPos', 'TestVel' },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    local pos = arch.TestPos:at(i)
                    local vel = arch.TestVel:at(i)
                    arch.TestPos:setAt(i, TestPos.new(pos.x + vel.x, pos.y, pos.z))
                end
            end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(regResult.valid()) << sol::error{regResult}.what();
    const IRSystem::SystemId sysId = regResult.get<lua_Integer>();
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysId});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);
    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entity).x, 1.0f);

    // Hot-swap: new body adds 100 * vel.x. After next UPDATE, x == 1 + 100.
    auto swapResult = lua.safe_script(
        R"(
        IRSystem.replaceSystemBody(sysId, function(arch)
            for i = 0, arch.length - 1 do
                local pos = arch.TestPos:at(i)
                local vel = arch.TestVel:at(i)
                arch.TestPos:setAt(i, TestPos.new(pos.x + 100.0 * vel.x, pos.y, pos.z))
            end
        end)
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(swapResult.valid()) << sol::error{swapResult}.what();

    m_system_manager.executePipeline(IRTime::Events::UPDATE);
    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entity).x, 101.0f);
}

TEST_F(LuaSystemRegisterTest, ReplaceSystemBodyKeepsSystemIdAndPipelineIntact) {
    auto &lua = m_lua.lua();
    IREntity::createEntity(TestPos{}, TestVel{});

    auto regResult = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'Stable',
            components = { 'TestPos', 'TestVel' },
            tick = function(arch) end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(regResult.valid()) << sol::error{regResult}.what();
    const IRSystem::SystemId sysIdBefore = regResult.get<lua_Integer>();
    const IRSystem::SystemId countBefore = m_system_manager.getSystemCount();

    auto swapResult = lua.safe_script(
        "IRSystem.replaceSystemBody(sysId, function(arch) bodyCalled = true end)",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(swapResult.valid()) << sol::error{swapResult}.what();

    // No new system entity created — the swap reuses the existing slot.
    EXPECT_EQ(m_system_manager.getSystemCount(), countBefore);

    // The original SystemId still works through the pipeline.
    lua["bodyCalled"] = false;
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysIdBefore});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);
    EXPECT_TRUE(lua["bodyCalled"].get<bool>());
    EXPECT_STREQ(m_system_manager.getSystemName(sysIdBefore).c_str(), "Stable");
}

TEST_F(LuaSystemRegisterTest, ReplaceSystemBodyOnUnknownIdRaisesLuaError) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        "IRSystem.replaceSystemBody(99999, function(arch) end)",
        sol::script_pass_on_error
    );
    ASSERT_FALSE(result.valid());
    sol::error err = result;
    const std::string msg = err.what();
    EXPECT_NE(msg.find("99999"), std::string::npos);
    EXPECT_NE(msg.find("registerSystem"), std::string::npos);
}

// ---- excludes filter --------------------------------------------------------

void expectExcludesSkipsTagged(
    IRScript::LuaScript &script,
    IRSystem::SystemManager &systemManager,
    const std::string &excludesEntry
) {
    auto &lua = script.lua();
    ASSERT_TRUE(lua.safe_script("Skip = IRComponent.register('Skip', { dummy = 0 })").valid());

    auto entityKeep = IREntity::createEntity(TestPos{1.0f, 0.0f, 0.0f}, TestVel{1.0f, 0.0f, 0.0f});
    auto entitySkip = IREntity::createEntity(TestPos{1.0f, 0.0f, 0.0f}, TestVel{1.0f, 0.0f, 0.0f});

    lua["entitySkip"] = static_cast<lua_Integer>(entitySkip);
    auto setup = lua.safe_script("IREntity.addLuaComponent(LuaEntity.new(entitySkip), Skip)");
    ASSERT_TRUE(setup.valid());

    auto regResult = lua.safe_script(
        "local excluded = " + excludesEntry + R"(
        sysId = IRSystem.registerSystem({
            name = 'KeepOnly',
            components = { 'TestPos', 'TestVel' },
            excludes = { excluded },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    local pos = arch.TestPos:at(i)
                    arch.TestPos:setAt(i, TestPos.new(pos.x + 100.0, pos.y, pos.z))
                end
            end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(regResult.valid()) << sol::error{regResult}.what();
    const IRSystem::SystemId sysId = regResult.get<lua_Integer>();

    systemManager.registerPipeline(IRTime::Events::UPDATE, {sysId});
    systemManager.executePipeline(IRTime::Events::UPDATE);

    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entityKeep).x, 101.0f);
    EXPECT_FLOAT_EQ(IREntity::getComponent<TestPos>(entitySkip).x, 1.0f);
}

TEST_F(LuaSystemRegisterTest, ExcludesFilterDropsTaggedArchetype) {
    expectExcludesSkipsTagged(m_lua, m_system_manager, "'Skip'");
}

TEST_F(LuaSystemRegisterTest, ExcludeNamedByComponentKeyDropsTaggedArchetype) {
    expectExcludesSkipsTagged(m_lua, m_system_manager, "IRComponent.Skip");
}

// ---- T-223: Concurrency field ----------------------------------------------

TEST_F(LuaSystemRegisterTest, ConcurrencyExposedAsIntegerTable) {
    auto &lua = m_lua.lua();
    EXPECT_TRUE(lua["IRSystem"]["Concurrency"].valid());
    EXPECT_EQ(
        lua["IRSystem"]["Concurrency"]["SERIAL"].get<lua_Integer>(),
        static_cast<lua_Integer>(IRSystem::Concurrency::SERIAL)
    );
    EXPECT_EQ(
        lua["IRSystem"]["Concurrency"]["PARALLEL_FOR"].get<lua_Integer>(),
        static_cast<lua_Integer>(IRSystem::Concurrency::PARALLEL_FOR)
    );
    EXPECT_EQ(
        lua["IRSystem"]["Concurrency"]["MAIN_THREAD"].get<lua_Integer>(),
        static_cast<lua_Integer>(IRSystem::Concurrency::MAIN_THREAD)
    );
}

TEST_F(LuaSystemRegisterTest, MainThreadConcurrencyStored) {
    auto &lua = m_lua.lua();
    auto regResult = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'MainThreadSys',
            components = { 'TestPos' },
            concurrency = IRSystem.Concurrency.MAIN_THREAD,
            tick = function(arch) end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(regResult.valid()) << sol::error{regResult}.what();
    const IRSystem::SystemId sysId = regResult.get<lua_Integer>();
    EXPECT_EQ(m_system_manager.getConcurrency(sysId), IRSystem::Concurrency::MAIN_THREAD);
}

TEST_F(LuaSystemRegisterTest, ParallelForUnderEvalForcedToMainThread) {
    auto &lua = m_lua.lua();
    auto regResult = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'WouldBeParallelSys',
            components = { 'TestPos' },
            concurrency = IRSystem.Concurrency.PARALLEL_FOR,
            tick = function(arch) end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(regResult.valid()) << sol::error{regResult}.what();
    const IRSystem::SystemId sysId = regResult.get<lua_Integer>();
    // EVAL bodies are sol2 calls — both sol2 and LuaJIT GC are
    // single-threaded, so PARALLEL_FOR is downgraded to MAIN_THREAD
    // rather than dispatched to workers.
    EXPECT_EQ(m_system_manager.getConcurrency(sysId), IRSystem::Concurrency::MAIN_THREAD);
}

TEST_F(LuaSystemRegisterTest, ConcurrencyStringRejected) {
    auto &lua = m_lua.lua();
    auto regResult = lua.safe_script(
        R"(
        IRSystem.registerSystem({
            name = 'StringConcurrencyBad',
            components = { 'TestPos' },
            concurrency = 'parallel_for',
            tick = function(arch) end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_FALSE(regResult.valid());
    const std::string err = sol::error{regResult}.what();
    EXPECT_NE(err.find("IRSystem.Concurrency"), std::string::npos) << err;
}

TEST_F(LuaSystemRegisterTest, FractionalConcurrencyRejected) {
    auto &lua = m_lua.lua();
    auto regResult = lua.safe_script(
        R"(
        IRSystem.registerSystem({
            name = 'FractionalConcurrencyBad',
            components = { 'TestPos' },
            concurrency = 1.5,
            tick = function(arch) end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_FALSE(regResult.valid());
    const std::string err = sol::error{regResult}.what();
    EXPECT_NE(err.find("integer-typed IRSystem.Concurrency"), std::string::npos) << err;
}

TEST_F(LuaSystemRegisterTest, ConcurrencyOutOfRangeRejected) {
    auto &lua = m_lua.lua();
    auto regResult = lua.safe_script(
        R"(
        IRSystem.registerSystem({
            name = 'OutOfRangeBad',
            components = { 'TestPos' },
            concurrency = 99,
            tick = function(arch) end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_FALSE(regResult.valid());
    const std::string err = sol::error{regResult}.what();
    EXPECT_NE(err.find("out of range"), std::string::npos) << err;
}

TEST_F(LuaSystemRegisterTest, ConcurrencyDefaultsToSerialWhenFieldOmitted) {
    auto &lua = m_lua.lua();
    auto regResult = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'NoConcurrencyField',
            components = { 'TestPos' },
            tick = function(arch) end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(regResult.valid()) << sol::error{regResult}.what();
    const IRSystem::SystemId sysId = regResult.get<lua_Integer>();
    EXPECT_EQ(m_system_manager.getConcurrency(sysId), IRSystem::Concurrency::SERIAL);
}

// ---- Inline array fields ---------------------------------------------------

class LuaSystemRegisterArrayTest : public LuaSystemRegisterTest {
  protected:
    void run(const std::string &source) {
        auto result = m_lua.lua().safe_script(source, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    }

    void tick(const char *systemGlobal) {
        const IRSystem::SystemId id = m_lua.lua()[systemGlobal].get<lua_Integer>();
        m_system_manager.registerPipeline(IRTime::Events::UPDATE, {id});
        m_system_manager.executePipeline(IRTime::Events::UPDATE);
    }

    // Runs @p body once as the tick of a system over `Trail` and returns the
    // message it raised, empty when it raised nothing.
    std::string tickError(const std::string &body) {
        run("caught = nil\n"
            "probe = IRSystem.registerSystem({ name = 'Probe" +
            std::to_string(m_probes++) +
            "', components = { 'Trail', 'TestPos' }, tick = function(arch)\n"
            "    local ok, message = pcall(function() " +
            body +
            " end)\n"
            "    caught = ok and '' or tostring(message)\n"
            "end })");
        tick("probe");
        return m_lua.lua()["caught"].get<sol::optional<std::string>>().value_or("no tick ran");
    }

    void makeTrail() {
        run("Trail = IRComponent.register('Trail', {\n"
            "    hist = { type = 'float', count = 8, default = 0 },\n"
            "    ids = { type = 'int32', count = 2, default = 5 },\n"
            "    speed = 0.5,\n"
            "    label = 'x',\n"
            "})");
        const IREntity::EntityId entity = IREntity::createEntity(TestPos{});
        m_entity_manager.addComponentDynamic(
            entity,
            m_entity_manager.getComponentTypeByName("Trail")
        );
    }

    int m_probes = 0;
};

TEST_F(LuaSystemRegisterArrayTest, ElementWrittenInOneTickReadsBackInALaterOne) {
    makeTrail();
    run(R"(
        writer = IRSystem.registerSystem({
            name = 'TrailWrite', components = { 'Trail' },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    arch.Trail:setElem(i, 'hist', 3, 2.5)
                    arch.Trail:setElem(i, 'ids', 1, 41)
                end
            end,
        })
        reader = IRSystem.registerSystem({
            name = 'TrailRead', components = { 'Trail' },
            tick = function(arch)
                seen = {}
                for k = 0, 7 do seen[k + 1] = arch.Trail:getElem(0, 'hist', k) end
                seenIds = { arch.Trail:getElem(0, 'ids', 0), arch.Trail:getElem(0, 'ids', 1) }
                seenSpeed = arch.Trail:getElem(0, 'speed', 0)
            end,
        })
    )");
    tick("writer");
    tick("reader");
    EXPECT_EQ(
        m_lua.lua()["seen"].get<std::vector<double>>(),
        (std::vector<double>{0, 0, 0, 2.5, 0, 0, 0, 0})
    );
    EXPECT_EQ(m_lua.lua()["seenIds"].get<std::vector<int>>(), (std::vector<int>{5, 41}));
    EXPECT_DOUBLE_EQ(m_lua.lua()["seenSpeed"].get<double>(), 0.5);
}

TEST_F(LuaSystemRegisterArrayTest, SetRowWithAShortSequenceLeavesNoStaleElements) {
    makeTrail();
    EXPECT_EQ(
        tickError(
            "arch.Trail:setRow(0, { ids = { 1, 2 } })\n"
            "arch.Trail:setRow(0, { ids = { 3 } })\n"
            "row = arch.Trail:getRow(0)"
        ),
        ""
    );
    EXPECT_EQ(m_lua.lua()["row"]["ids"].get<std::vector<int>>(), (std::vector<int>{3, 5}));
    EXPECT_EQ(m_lua.lua()["row"]["hist"].get<std::vector<double>>().size(), 8u);
}

TEST_F(LuaSystemRegisterArrayTest, AnUnstorableElementValueLeavesTheElementUnchanged) {
    makeTrail();
    EXPECT_EQ(
        tickError(
            "arch.Trail:setElem(0, 'ids', 0, 1.5)\n"
            "arch.Trail:setElem(0, 'ids', 1, 'x')\n"
            "row = arch.Trail:getRow(0)"
        ),
        ""
    );
    EXPECT_EQ(m_lua.lua()["row"]["ids"].get<std::vector<int>>(), (std::vector<int>{5, 5}));
}

TEST_F(LuaSystemRegisterArrayTest, BadElementAccessRaises) {
    makeTrail();
    const std::vector<std::pair<std::string, std::string>> cases{
        {"arch.Trail:getElem(0, 'hist', 8)", "element 8 is outside 0..7"},
        {"arch.Trail:setElem(0, 'hist', 8, 1)", "element 8 is outside 0..7"},
        {"arch.Trail:getElem(0, 'hist', -1)", "element -1 is outside 0..7"},
        {"arch.Trail:getElem(1, 'hist', 0)", "row 1 is outside 0..0"},
        {"arch.Trail:getElem(0, 'label', 0)", "not an array"},
        {"arch.Trail:getElem(0, 'missing', 0)", "does not exist"},
        {"arch.TestPos:getElem(0, 'x', 0)", "mode = \"codegen\""},
        {"arch.TestPos:setElem(0, 'x', 0, 1)", "mode = \"codegen\""},
    };
    for (const auto &[body, expected] : cases) {
        const std::string error = tickError(body);
        EXPECT_NE(error.find(expected), std::string::npos) << body << ": " << error;
    }
}

TEST_F(LuaSystemRegisterArrayTest, ReadOnlyColumnRejectsElementWrites) {
    makeTrail();
    run(R"(
        readOnly = IRSystem.registerSystem({
            name = 'TrailReadOnly', components = { 'TestPos' }, reads = { Trail },
            tick = function(arch)
                local ok, message = pcall(function() arch.Trail:setElem(0, 'hist', 0, 1) end)
                caught = ok and '' or tostring(message)
                value = arch.Trail:getElem(0, 'hist', 0)
            end,
        })
    )");
    tick("readOnly");
    const std::string error = m_lua.lua()["caught"].get<std::string>();
    EXPECT_NE(error.find("'reads'"), std::string::npos) << error;
    EXPECT_DOUBLE_EQ(m_lua.lua()["value"].get<double>(), 0.0);
}

} // namespace
