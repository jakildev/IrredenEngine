#include <gtest/gtest.h>

#include "common/lua_test_support.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/script/lua_component_data.hpp>
#include <irreden/script/lua_script.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

// EVAL-mode coverage for IREntity.deferredCreate / deferredDestroy /
// deferredCall / deferredSetComponent / deferredRemoveComponent — the Lua
// bindings for structural entity changes queued from inside a system tick. All
// but the destroy drain at flushStructuralChanges (a group boundary, exercised here
// via executePipeline); the destroy drains at destroyMarkedEntities (pipeline
// end, called manually since these tests do not spin a full World). See
// docs/design/lua-driven-ecs.md §G4.

namespace {

class LuaDeferredEntityTest : public testing::Test {
  protected:
    LuaDeferredEntityTest()
        : m_lua{}
        , m_entity_manager{}
        , m_system_manager{} {
        m_lua.bindLuaDrivenEcs();
    }

    // Count live entities carrying `componentId` across all archetype nodes.
    int countWith(IREntity::ComponentId componentId) {
        int total = 0;
        for (auto *node : IREntity::queryArchetypeNodesSimple({componentId})) {
            total += node->length_;
        }
        return total;
    }

    // Read an int32 field of the single row of the sole entity carrying
    // `componentId` (helper for the single-spawn assertions).
    std::vector<std::int32_t>
    readInt32Column(IREntity::ComponentId componentId, const std::string &fieldName) {
        std::vector<std::int32_t> values;
        for (auto *node : IREntity::queryArchetypeNodesSimple({componentId})) {
            auto *typed = static_cast<IRScript::IComponentDataLuaTyped *>(
                node->components_.at(componentId).get()
            );
            const int idx = typed->findFieldIndex(fieldName);
            const auto *col = std::get_if<std::vector<std::int32_t>>(&typed->columnAt(idx));
            if (col) {
                values.insert(values.end(), col->begin(), col->end());
            }
        }
        return values;
    }

    // m_lua first so its sol::state outlives sol::function-bearing columns
    // held by the EntityManager (matches lua_system_register_test.cpp).
    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

// A deferredCreate reserves the id immediately but does not materialize the
// entity until flushStructuralChanges — matching the C++ deferred-create
// contract (no mid-tick archetype mutation).
TEST_F(LuaDeferredEntityTest, DeferredCreateMaterializesOnFlush) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script("Widget = IRComponent.register('Widget', { hp = 5 })").valid());
    const IREntity::ComponentId widgetId = m_entity_manager.getComponentTypeByName("Widget");
    ASSERT_GT(widgetId, 0u);

    auto result = lua.safe_script(
        "return IREntity.deferredCreate({ { Widget, { hp = 42 } } })",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    const auto eid = result.get<IREntity::EntityId>();

    // Reserved but not yet inserted — the archetype insert is queued.
    EXPECT_FALSE(m_entity_manager.entityExists(eid));
    EXPECT_EQ(countWith(widgetId), 0);

    m_entity_manager.flushStructuralChanges();

    EXPECT_TRUE(m_entity_manager.entityExists(eid));
    ASSERT_EQ(countWith(widgetId), 1);
    const auto hps = readInt32Column(widgetId, "hp");
    ASSERT_EQ(hps.size(), 1u);
    EXPECT_EQ(hps[0], 42);
}

// deferredCreate with no component list yields a bare (empty-archetype)
// entity — still reserved-then-flushed.
TEST_F(LuaDeferredEntityTest, DeferredCreateWithoutComponentsIsBareEntity) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script("return IREntity.deferredCreate()", sol::script_pass_on_error);
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    const auto eid = result.get<IREntity::EntityId>();

    EXPECT_FALSE(m_entity_manager.entityExists(eid));
    m_entity_manager.flushStructuralChanges();
    EXPECT_TRUE(m_entity_manager.entityExists(eid));
}

// deferredDestroy queues a deletion drained by destroyMarkedEntities, not by
// flushStructuralChanges — so the entity survives a flush and dies on drain.
TEST_F(LuaDeferredEntityTest, DeferredDestroyRemovesOnDrain) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script("Widget = IRComponent.register('Widget', { hp = 5 })").valid());
    const IREntity::ComponentId widgetId = m_entity_manager.getComponentTypeByName("Widget");

    const IREntity::EntityId e = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(e, widgetId);
    lua["target"] = static_cast<lua_Integer>(e);

    ASSERT_TRUE(lua.safe_script("IREntity.deferredDestroy(target)").valid());

    // Still present after a structural-change flush (destroy is a separate
    // drain step).
    m_entity_manager.flushStructuralChanges();
    EXPECT_TRUE(m_entity_manager.entityExists(e));
    EXPECT_EQ(countWith(widgetId), 1);

    m_entity_manager.destroyMarkedEntities();
    EXPECT_FALSE(m_entity_manager.entityExists(e));
    EXPECT_EQ(countWith(widgetId), 0);
}

// The core acceptance: a Lua system tick that spawns a child per iterated
// entity AND destroys the iterated entity does not corrupt the archetype
// iteration in progress — because both ops are deferred. After the pipeline
// flush + deletion drain, the drivers are gone and the spawns exist with the
// per-entity payload the tick queued.
TEST_F(LuaDeferredEntityTest, CreateAndDestroyMidTickDoNotCorruptIteration) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script("Cell = IRComponent.register('Cell', { n = 0 })").valid());
    ASSERT_TRUE(
        lua.safe_script("Spawned = IRComponent.register('Spawned', { origin = 0 })").valid()
    );
    const IREntity::ComponentId cellId = m_entity_manager.getComponentTypeByName("Cell");
    const IREntity::ComponentId spawnedId = m_entity_manager.getComponentTypeByName("Spawned");
    ASSERT_GT(cellId, 0u);
    ASSERT_GT(spawnedId, 0u);

    // Three driver entities, each Cell.n set to a distinct value the tick
    // copies into the spawned child so we can verify payloads survive.
    const std::vector<std::int32_t> origins{100, 200, 300};
    for (std::int32_t n : origins) {
        const IREntity::EntityId e = IREntity::createEntity();
        lua["_e"] = static_cast<lua_Integer>(e);
        lua["_n"] = static_cast<lua_Integer>(n);
        ASSERT_TRUE(
            lua.safe_script("IREntity.addLuaComponent(LuaEntity.new(_e), Cell, { n = _n })").valid()
        );
    }

    lua["visited"] = 0;
    auto reg = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'SpawnAndReap',
            components = { 'Cell' },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    visited = visited + 1
                    IREntity.deferredCreate({
                        { Spawned, { origin = arch.Cell:getField(i, 'n') } }
                    })
                    IREntity.deferredDestroy(arch.entityAt(i))
                end
            end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(reg.valid()) << sol::error{reg}.what();
    const IRSystem::SystemId sysId = reg.get<lua_Integer>();

    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysId});
    m_system_manager.executePipeline(IRTime::Events::UPDATE); // flushes the spawns
    m_entity_manager.destroyMarkedEntities();                 // drains the reaps

    // The tick saw exactly the three drivers — iteration was not corrupted by
    // the queued structural changes.
    EXPECT_EQ(lua["visited"].get<int>(), 3);

    // Drivers reaped, spawns materialized with their copied payloads.
    EXPECT_EQ(countWith(cellId), 0);
    ASSERT_EQ(countWith(spawnedId), 3);
    auto spawnedOrigins = readInt32Column(spawnedId, "origin");
    std::sort(spawnedOrigins.begin(), spawnedOrigins.end());
    EXPECT_EQ(spawnedOrigins, origins);
}

// deferredCall fixture: `spawnNow()` stands in for a creation's immediate C++
// batch builder (createEntity + attach, no deferral), the call shape
// deferredCreate cannot express and deferredCall exists to move to a
// boundary; `spawnedCount()` lets Lua observe when it landed.
class LuaDeferredCallTest : public LuaDeferredEntityTest {
  protected:
    void SetUp() override {
        auto &lua = m_lua.lua();
        ASSERT_TRUE(lua.safe_script("Cell = IRComponent.register('Cell', { n = 0 })").valid());
        ASSERT_TRUE(
            lua.safe_script("Spawned = IRComponent.register('Spawned', { origin = 0 })").valid()
        );
        m_cellId = m_entity_manager.getComponentTypeByName("Cell");
        m_spawnedId = m_entity_manager.getComponentTypeByName("Spawned");
        ASSERT_GT(m_cellId, 0u);
        ASSERT_GT(m_spawnedId, 0u);
        lua["spawnNow"] = [this]() {
            const IREntity::EntityId e = IREntity::createEntity();
            m_entity_manager.addComponentDynamic(e, m_spawnedId);
        };
        lua["spawnedCount"] = [this]() { return countWith(m_spawnedId); };
    }

    IREntity::ComponentId m_cellId = 0;
    IREntity::ComponentId m_spawnedId = 0;
};

// The callback is staged, not run: nothing lands until the next flush.
TEST_F(LuaDeferredCallTest, CallbackRunsOnFlushNotBefore) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script("IREntity.deferredCall(function() spawnNow() end)").valid());
    EXPECT_EQ(countWith(m_spawnedId), 0);

    m_entity_manager.flushStructuralChanges();
    EXPECT_EQ(countWith(m_spawnedId), 1);
}

// The core acceptance: a Lua tick that hands an immediate create to
// deferredCall sees no spawn during its own iteration; the callback runs at
// the group boundary after the tick, once, and its create is live by the time
// executePipeline returns.
TEST_F(LuaDeferredCallTest, CallbackFromTickRunsAfterTheGroupBoundary) {
    auto &lua = m_lua.lua();
    const IREntity::EntityId driver = IREntity::createEntity();
    m_entity_manager.addComponentDynamic(driver, m_cellId);

    lua["trace"] = "";
    auto reg = lua.safe_script(
        R"(
        sysId = IRSystem.registerSystem({
            name = 'RebuildAtBoundary',
            components = { 'Cell' },
            tick = function(arch)
                IREntity.deferredCall(function()
                    spawnNow()
                    trace = trace .. 'call(' .. spawnedCount() .. ');'
                end)
                trace = trace .. 'tick(' .. spawnedCount() .. ');'
            end,
        })
        return sysId
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(reg.valid()) << sol::error{reg}.what();
    const IRSystem::SystemId sysId = reg.get<lua_Integer>();

    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysId});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    EXPECT_EQ(lua["trace"].get<std::string>(), "tick(0);call(1);");
    EXPECT_EQ(countWith(m_spawnedId), 1);
}

// A callback that raises is logged and dropped; the ops staged behind it
// still drain in the same flush, and the flush itself does not throw.
TEST_F(LuaDeferredCallTest, CallbackErrorDoesNotStrandLaterOps) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script(R"(
        IREntity.deferredCall(function() error('boom') end)
        IREntity.deferredCall(function() spawnNow() end)
    )")
                    .valid());

    EXPECT_NO_THROW(m_entity_manager.flushStructuralChanges());
    EXPECT_EQ(countWith(m_spawnedId), 1);
}

// A deferredCall staged from inside a callback drains in the same flush —
// the flush loops until every staging buffer is empty.
TEST_F(LuaDeferredCallTest, NestedCallbackDrainsInTheSameFlush) {
    auto &lua = m_lua.lua();
    ASSERT_TRUE(lua.safe_script(R"(
        IREntity.deferredCall(function()
            IREntity.deferredCall(function() spawnNow() end)
        end)
    )")
                    .valid());

    m_entity_manager.flushStructuralChanges();
    EXPECT_EQ(countWith(m_spawnedId), 1);
}

// Set / remove fixture: `subject` carries Host, the component each ticked
// system iterates; Badge is the Lua-typed component set on and removed from it.
class LuaDeferredComponentTest : public LuaDeferredEntityTest {
  protected:
    void SetUp() override {
        auto &lua = m_lua.lua();
        ASSERT_TRUE(lua.safe_script(R"(
            Host = IRComponent.register('Host', { n = 0 })
            Badge = IRComponent.register('Badge', { rank = 1, label = 'none' })
        )")
                        .valid());
        m_badgeId = m_entity_manager.getComponentTypeByName("Badge");
        ASSERT_GT(m_badgeId, 0u);

        m_subject = IREntity::createEntity();
        lua["subject"] = IRScript::LuaEntity{m_subject};
        ASSERT_TRUE(lua.safe_script("IREntity.addLuaComponent(subject, Host)").valid());
    }

    void run(const std::string &script) {
        auto result = m_lua.lua().safe_script(script, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    }

    // Runs `body` as the tick body of a system over Host, with `e` bound to
    // each row's id. `sawBadge` records whether the subject carried Badge
    // after `body` ran, still inside the tick.
    void runTick(const std::string &body) {
        auto reg = m_lua.lua().safe_script(
            "sawBadge = nil\n"
            "return IRSystem.registerSystem({ name = 'DeferredComponentTick',\n"
            "    components = { 'Host' },\n"
            "    tick = function(arch)\n"
            "        for i = 0, arch.length - 1 do\n"
            "            local e = arch.entityAt(i)\n" +
                body +
                "\n            sawBadge = IREntity.hasLuaComponent(subject, Badge)\n"
                "        end\n"
                "    end })",
            sol::script_pass_on_error
        );
        ASSERT_TRUE(reg.valid()) << sol::error{reg}.what();
        const IRSystem::SystemId sysId = reg.get<lua_Integer>();
        m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysId});
        m_system_manager.executePipeline(IRTime::Events::UPDATE);
        ASSERT_TRUE(m_lua.lua()["sawBadge"].get<sol::optional<bool>>().has_value())
            << "the tick did not run to completion";
    }

    bool sawBadgeInTick() {
        return m_lua.lua()["sawBadge"].get<bool>();
    }

    bool hasBadge() {
        return m_entity_manager.hasComponent(m_subject, m_badgeId);
    }

    int badgeRank() {
        return m_lua.lua()
            .safe_script("return IREntity.getLuaComponent(subject, Badge).rank")
            .get<int>();
    }

    std::string badgeLabel() {
        return m_lua.lua()
            .safe_script("return IREntity.getLuaComponent(subject, Badge).label")
            .get<std::string>();
    }

    IREntity::EntityId m_subject = IREntity::kNullEntity;
    IREntity::ComponentId m_badgeId = 0;
};

TEST_F(LuaDeferredComponentTest, SetInTickAttachesAtTheFlushWithOverrides) {
    runTick("IREntity.deferredSetComponent(e, Badge, { rank = 7 })");

    EXPECT_FALSE(sawBadgeInTick());
    ASSERT_TRUE(hasBadge());
    EXPECT_EQ(badgeRank(), 7);
    EXPECT_EQ(badgeLabel(), "none");
}

TEST_F(LuaDeferredComponentTest, SetWithoutOverridesAttachesSchemaDefaults) {
    run("IREntity.deferredSetComponent(subject, Badge)");
    EXPECT_FALSE(hasBadge());

    m_entity_manager.flushStructuralChanges();
    ASSERT_TRUE(hasBadge());
    EXPECT_EQ(badgeRank(), 1);
}

// The neighbour shares the archetype node, so a reset that touched any row but
// the subject's would show up in its values.
TEST_F(LuaDeferredComponentTest, SetOnAPresentComponentResetsUnnamedFields) {
    m_lua.lua()["neighbour"] = IRScript::LuaEntity{IREntity::createEntity()};
    run(R"(
        IREntity.addLuaComponent(neighbour, Host)
        IREntity.addLuaComponent(subject, Badge, { rank = 7, label = 'old' })
        IREntity.addLuaComponent(neighbour, Badge, { rank = 8, label = 'kept' })
        IREntity.deferredSetComponent(subject, Badge, { rank = 9 })
    )");
    EXPECT_EQ(badgeRank(), 7);

    m_entity_manager.flushStructuralChanges();
    EXPECT_EQ(badgeRank(), 9);
    EXPECT_EQ(badgeLabel(), "none");
    run(R"(
        local badge = IREntity.getLuaComponent(neighbour, Badge)
        assert(badge.rank == 8 and badge.label == 'kept')
    )");
}

TEST_F(LuaDeferredComponentTest, RemoveInTickDetachesAtTheFlush) {
    run("IREntity.addLuaComponent(subject, Badge)");
    runTick("IREntity.deferredRemoveComponent(e, Badge)");

    EXPECT_TRUE(sawBadgeInTick());
    EXPECT_FALSE(hasBadge());
    EXPECT_TRUE(m_entity_manager.entityExists(m_subject));
}

TEST_F(LuaDeferredComponentTest, RemoveAndSetInOneTickEndPresentInEitherOrder) {
    run("IREntity.addLuaComponent(subject, Badge, { rank = 7, label = 'old' })");
    runTick(R"(
        IREntity.deferredRemoveComponent(e, Badge)
        IREntity.deferredSetComponent(e, Badge, { rank = 9 })
    )");
    ASSERT_TRUE(hasBadge());
    EXPECT_EQ(badgeRank(), 9);
    EXPECT_EQ(badgeLabel(), "none");

    run(R"(
        IREntity.deferredSetComponent(subject, Badge, { rank = 11 })
        IREntity.deferredRemoveComponent(subject, Badge)
    )");
    m_entity_manager.flushStructuralChanges();
    ASSERT_TRUE(hasBadge());
    EXPECT_EQ(badgeRank(), 11);
}

TEST_F(LuaDeferredComponentTest, OpsOnAnEntityDestroyedBeforeTheFlushDoNothing) {
    run("IREntity.addLuaComponent(subject, Badge)");
    run(R"(
        IREntity.deferredRemoveComponent(subject, Badge)
        IREntity.deferredSetComponent(subject, Badge, { rank = 7 })
    )");
    m_entity_manager.destroyEntity(m_subject);

    EXPECT_NO_THROW(m_entity_manager.flushStructuralChanges());
    EXPECT_EQ(m_entity_manager.findRecord(m_subject), nullptr);
    EXPECT_EQ(countWith(m_badgeId), 0);
}

TEST_F(LuaDeferredComponentTest, SetReachesAnEntityCreatedInTheSameTick) {
    run("IREntity.deferredSetComponent(IREntity.deferredCreate(), Badge, { rank = 7 })");
    EXPECT_EQ(countWith(m_badgeId), 0);

    m_entity_manager.flushStructuralChanges();
    EXPECT_EQ(readInt32Column(m_badgeId, "rank"), std::vector<std::int32_t>{7});
}

TEST_F(LuaDeferredComponentTest, NonEntityArgumentRaisesAtTheCall) {
    for (const char *call :
         {"IREntity.deferredSetComponent('subject', Badge)",
          "IREntity.deferredRemoveComponent('subject', Badge)"}) {
        EXPECT_NE(
            IRTest::scriptError(m_lua.lua(), call).find("entity must be an entity id"),
            std::string::npos
        ) << call;
    }
}

} // namespace
