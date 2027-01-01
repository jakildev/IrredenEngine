// The hierarchy verbs written on the owned layer, driven from Lua in a state
// that sol2 also binds. `IRProtoEntity` is the owned binding and `IREntity` the
// production one. This file reaches sol2 before the owned layer; the
// layer-first file reaches the layer alone.

#include <gtest/gtest.h>

#include "common/lua_test_support.hpp"
#include "script/sol2_exit_prototype/hierarchy_bindings.hpp"
#include "script/sol2_exit_prototype/owned_lua.hpp"
#include "script/sol2_exit_prototype/sol2_twin.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/script/lua_script.hpp>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using IREntity::EntityId;
using IRTest::Sol2ExitPrototype::kPrototypeTable;
namespace OwnedLua = IRTest::OwnedLua;

struct ProbeVec {
    double x_ = 0.0;
};

struct ProbeBody {
    ProbeVec pos_{7.0};
};

int bodySetPos(lua_State *state) {
    auto &body = OwnedLua::requireObject<ProbeBody>(state, 1, "ProbeBody.setPos: self");
    body.pos_ = OwnedLua::requireObject<ProbeVec>(state, 2, "ProbeBody.setPos: pos");
    return 0;
}

int bodyX(lua_State *state) {
    lua_pushnumber(
        state,
        OwnedLua::requireObject<ProbeBody>(state, 1, "ProbeBody.x: self").pos_.x_
    );
    return 1;
}

bool registerProbeTypes(lua_State *state) {
    const bool vec = OwnedLua::registerType<ProbeVec>(state, "ProbeVec", {});
    const bool body = OwnedLua::registerType<ProbeBody>(
        state,
        "ProbeBody",
        {OwnedLua::method<&bodySetPos>("setPos"), OwnedLua::method<&bodyX>("x")}
    );
    return vec && body;
}

int bodyDoubledX(lua_State *state) {
    lua_pushnumber(
        state,
        2.0 * OwnedLua::requireObject<ProbeBody>(state, 1, "ProbeBody.doubledX: self").pos_.x_
    );
    return 1;
}

int throwStandardException(lua_State *) {
    throw std::runtime_error{"engine said no"};
}

int raiseLuaError(lua_State *state) {
    return luaL_error(state, "raised with luaL_error");
}

int pushInexactInteger(lua_State *state) {
    OwnedLua::pushInteger(state, (std::uint64_t{1} << 53) + 1);
    return 1;
}

int pushLargestExactInteger(lua_State *state) {
    OwnedLua::pushInteger(state, (std::uint64_t{1} << 53) - 1);
    return 1;
}

int requireANumber(lua_State *state) {
    lua_pushnumber(state, OwnedLua::requireNumber(state, 1, "probe.number: value"));
    return 1;
}

int growStackPastItsLimit(lua_State *state) {
    OwnedLua::requireStack(state, 100'000'000);
    return 0;
}

class Sol2ExitPrototype : public testing::Test {
  protected:
    Sol2ExitPrototype() {
        m_lua.bindLuaDrivenEcs();
        IRTest::Sol2ExitPrototype::bindEntityHierarchy(state());
        EXPECT_TRUE(registerProbeTypes(state()));

        lua_newtable(state());
        OwnedLua::setFunction<&throwStandardException>(state(), -1, "throwStandard");
        OwnedLua::setFunction<&raiseLuaError>(state(), -1, "raiseLuaError");
        OwnedLua::setFunction<&pushInexactInteger>(state(), -1, "inexact");
        OwnedLua::setFunction<&pushLargestExactInteger>(state(), -1, "largestExact");
        OwnedLua::setFunction<&requireANumber>(state(), -1, "number");
        OwnedLua::setFunction<&growStackPastItsLimit>(state(), -1, "growStack");
        lua_setglobal(state(), "probe");

        OwnedLua::pushObject<ProbeBody>(state());
        lua_setglobal(state(), "body");
        OwnedLua::pushObject<ProbeVec>(state()).x_ = 42.0;
        lua_setglobal(state(), "vec");
    }

    lua_State *state() {
        return m_lua.lua().lua_state();
    }

    void run(const std::string &src) {
        auto result = m_lua.lua().safe_script(src, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    }

    // The value @p src raises, read inside Lua so that no traceback is
    // appended; empty when it raises nothing.
    std::string error(const std::string &src) {
        auto result = m_lua.lua().safe_script(
            "local ok, message = pcall(function() " + src +
                " end)\nreturn ok and '' or tostring(message)",
            sol::script_pass_on_error
        );
        EXPECT_TRUE(result.valid()) << src;
        return result.valid() ? result.get<std::string>() : std::string{};
    }

    void bind(const char *name, EntityId entity) {
        m_lua.lua()[name] = static_cast<lua_Integer>(entity);
    }

    EntityId rootWithChildren(int count) {
        const EntityId root = IREntity::createEntity();
        for (int i = 0; i < count; ++i) {
            IREntity::setParent(IREntity::createEntity(), root);
        }
        bind("root", root);
        return root;
    }

    // m_lua first so the Lua state outlives the EntityManager's staged
    // callbacks.
    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

using Sol2ExitPrototypeVerbs = Sol2ExitPrototype;
using Sol2ExitPrototypeSafety = Sol2ExitPrototype;
using Sol2ExitPrototypeDefects = Sol2ExitPrototype;
using Sol2ExitPrototypeCoexistence = Sol2ExitPrototype;

// --- The seven verbs ---------------------------------------------------------

TEST_F(Sol2ExitPrototypeVerbs, SetGetClearParent) {
    const EntityId first = IREntity::createEntity();
    const EntityId second = IREntity::createEntity();
    const EntityId child = IREntity::createEntity();
    bind("first", first);
    bind("second", second);
    bind("child", child);

    run(R"lua(
        assert(select('#', IRProtoEntity.getParent(child)) == 1, "one result, as the sol2 verb")
        assert(IRProtoEntity.getParent(child) == nil, "fresh entity is a root")
        IRProtoEntity.setParent(child, first)
        assert(IRProtoEntity.getParent(child) == first, "parented")
        IRProtoEntity.setParent(child, second)
        assert(IRProtoEntity.getParent(child) == second, "re-parented")
        assert(IREntity.getParent(child) == second, "the sol2 verb reads the same relation")
    )lua");
    EXPECT_TRUE(m_entity_manager.getChildren(first).empty());
    EXPECT_EQ(m_entity_manager.getChildren(second), std::vector<EntityId>{child});

    run(R"lua(
        IRProtoEntity.clearParent(child)
        assert(IRProtoEntity.getParent(child) == nil, "unparented")
        IRProtoEntity.clearParent(child)
    )lua");
    EXPECT_EQ(m_entity_manager.getParent(child), IREntity::kNullEntity);
}

TEST_F(Sol2ExitPrototypeVerbs, SetParentRejectsCycles) {
    const EntityId root = IREntity::createEntity();
    const EntityId leaf = IREntity::createEntity();
    IREntity::setParent(leaf, root);
    bind("root", root);
    bind("leaf", leaf);

    EXPECT_EQ(
        error("IRProtoEntity.setParent(root, leaf)"),
        "IRProtoEntity.setParent: parent is the child or one of its descendants (cycle)"
    );
    EXPECT_NE(error("IRProtoEntity.setParent(root, root)").find("cycle"), std::string::npos);
    EXPECT_EQ(m_entity_manager.getParent(root), IREntity::kNullEntity);
    EXPECT_EQ(m_entity_manager.getParent(leaf), root);
}

TEST_F(Sol2ExitPrototypeVerbs, RejectsDeadAndUnplacedEntities) {
    const EntityId dead = IREntity::createEntity();
    m_entity_manager.destroyEntity(dead);
    bind("dead", dead);

    EXPECT_EQ(
        error("IRProtoEntity.getParent(dead)"),
        "IRProtoEntity.getParent: entity is not a live, placed entity"
    );
    // A deferred create is not placed until the flush; the id comes from a
    // sol2 verb.
    EXPECT_NE(
        error("IRProtoEntity.getParent(IREntity.deferredCreate())").find("not a live"),
        std::string::npos
    );
}

TEST_F(Sol2ExitPrototypeVerbs, ForEachChildSeesEveryChildAndNoGrandchild) {
    const EntityId root = rootWithChildren(4);
    std::vector<EntityId> children = m_entity_manager.getChildren(root);
    IREntity::setParent(IREntity::createEntity(), children.front());

    run(R"lua(
        seen = {}
        IRProtoEntity.forEachChild(root, function(id) seen[#seen + 1] = id end)
    )lua");
    sol::table seen = m_lua.lua()["seen"];
    std::vector<EntityId> visited;
    for (std::size_t i = 1; i <= seen.size(); ++i) {
        visited.push_back(seen.get<EntityId>(i));
    }
    std::sort(visited.begin(), visited.end());
    std::sort(children.begin(), children.end());
    EXPECT_EQ(visited, children);
}

TEST_F(Sol2ExitPrototypeVerbs, DestroyTreeCascadesAndDetachChildrenOptsOut) {
    const EntityId root = rootWithChildren(3);
    const std::vector<EntityId> tree = m_entity_manager.getChildren(root);
    const EntityId kept = rootWithChildren(2);
    const std::vector<EntityId> keptChildren = m_entity_manager.getChildren(kept);
    bind("tree", root);
    bind("kept", kept);

    run(R"lua(
        IRProtoEntity.destroyTree(tree)
        IRProtoEntity.detachChildren(kept)
        IRProtoEntity.destroyTree(kept)
    )lua");

    EXPECT_FALSE(IREntity::entityExists(root));
    for (EntityId entity : tree) {
        EXPECT_FALSE(IREntity::entityExists(entity)) << entity;
    }
    EXPECT_FALSE(IREntity::entityExists(kept));
    for (EntityId entity : keptChildren) {
        ASSERT_TRUE(IREntity::entityExists(entity)) << entity;
        EXPECT_EQ(m_entity_manager.getParent(entity), IREntity::kNullEntity);
    }
}

TEST_F(Sol2ExitPrototypeVerbs, DeferredDestroyTreeCascadesOnDrain) {
    const EntityId root = rootWithChildren(2);
    const std::vector<EntityId> children = m_entity_manager.getChildren(root);

    run("IRProtoEntity.deferredDestroyTree(root)");
    m_entity_manager.flushStructuralChanges();
    EXPECT_TRUE(IREntity::entityExists(children.front()));

    m_entity_manager.destroyMarkedEntities();
    EXPECT_FALSE(IREntity::entityExists(root));
    for (EntityId entity : children) {
        EXPECT_FALSE(IREntity::entityExists(entity)) << entity;
    }
}

TEST_F(Sol2ExitPrototypeVerbs, BindsTheSameNamesAsTheProductionBinding) {
    IRTest::Sol2ExitPrototype::bindSol2Twin(m_lua);
    sol::table owned = m_lua.lua()[kPrototypeTable];
    sol::table production = m_lua.lua()["IREntity"];

    std::vector<std::string> names;
    for (const auto &[key, value] : owned) {
        EXPECT_EQ(value.get_type(), sol::type::function);
        names.push_back(key.as<std::string>());
        EXPECT_EQ(production[names.back()].get_type(), sol::type::function) << names.back();
    }
    std::sort(names.begin(), names.end());
    EXPECT_EQ(
        names,
        (std::vector<std::string>{
            "clearParent",
            "deferredDestroyTree",
            "destroyTree",
            "detachChildren",
            "forEachChild",
            "getParent",
            "setParent",
        })
    );
}

// --- One case per row of the safety table -----------------------------------

TEST_F(Sol2ExitPrototypeSafety, UsertypeCheckRejectsUserdataOfAnotherType) {
    EXPECT_EQ(
        error("body:setPos(body)"),
        "ProbeBody.setPos: pos must be ProbeVec userdata, received userdata of another type"
    );
    m_lua.lua()["handle"] = IRScript::LuaEntity{1};
    EXPECT_EQ(
        error("body:setPos(handle)"),
        "ProbeBody.setPos: pos must be ProbeVec userdata, received userdata of another type"
    );
    EXPECT_EQ(
        error("body.setPos(vec, vec)"),
        "ProbeBody.setPos: self must be ProbeBody userdata, received userdata of another type"
    );
    run("assert(body:x() == 7)");
}

TEST_F(Sol2ExitPrototypeSafety, ReferenceCheckRejectsAValueThatIsNotCallable) {
    rootWithChildren(1);
    for (const char *value : {"42", "'fn'", "{}", "vec"}) {
        SCOPED_TRACE(value);
        const std::string message =
            error(std::string{"IRProtoEntity.forEachChild(root, "} + value + ")");
        EXPECT_EQ(message.find("IRProtoEntity.forEachChild: fn must be a function, received "), 0u)
            << message;
    }
    run(R"lua(
        local calls = 0
        local callable = setmetatable({}, { __call = function() calls = calls + 1 end })
        IRProtoEntity.forEachChild(root, callable)
        assert(calls == 1, "a value with __call is callable, as it is for sol2")
    )lua");
}

// The check belongs to the argument, not to the call, so it holds where the
// walk makes no call. Lua itself refuses to call either value.
TEST_F(Sol2ExitPrototypeSafety, ReferenceCheckHoldsWithNoChildToVisit) {
    rootWithChildren(0);
    for (const char *metamethod : {"false", "setmetatable({}, { __call = function() end })"}) {
        SCOPED_TRACE(metamethod);
        const std::string value = std::string{"setmetatable({}, { __call = "} + metamethod + " })";
        run("assert(not pcall(" + value + "), 'Lua does not call this value')");
        EXPECT_EQ(
            error("IRProtoEntity.forEachChild(root, " + value + ")"),
            "IRProtoEntity.forEachChild: fn must be a function, received table"
        );
    }
    run("IRProtoEntity.forEachChild(root, function() error('not reached') end)");
}

TEST_F(Sol2ExitPrototypeSafety, FunctionObjectCallIsProtected) {
    const EntityId root = rootWithChildren(2);

    run(R"lua(
        local calls = 0
        local ok, message =
            pcall(IRProtoEntity.forEachChild, root, function() calls = calls + 1; error('x', 0) end)
        assert(not ok and calls == 1, "the first failing call ends the walk")
        assert(message == "IRProtoEntity.forEachChild: callback error: x", message)
        IRProtoEntity.forEachChild(root, function() calls = calls + 1 end)
        assert(calls == 3, "the verb still works after a failed callback")
    )lua");
    EXPECT_EQ(m_entity_manager.getChildren(root).size(), 2u);
    EXPECT_EQ(lua_gettop(state()), 0);
}

TEST_F(Sol2ExitPrototypeSafety, NumericCheckRejectsAnIntegerWithNoExactLuaNumber) {
    EXPECT_EQ(error("return probe.inexact()"), "integer 9007199254740993 has no exact Lua number");
    run("assert(probe.largestExact() == 2^53 - 1)");
}

TEST_F(Sol2ExitPrototypeSafety, GetterCheckRejectsAValueOfTheWrongLuaType) {
    EXPECT_EQ(error("probe.number('7')"), "probe.number: value must be a number, received string");
    EXPECT_EQ(error("probe.number({})"), "probe.number: value must be a number, received table");
    EXPECT_EQ(
        error("body:setPos(3)"),
        "ProbeBody.setPos: pos must be ProbeVec userdata, received number"
    );
    EXPECT_EQ(
        error("IRProtoEntity.getParent('7')"),
        "IRProtoEntity.getParent: entity must be an entity id or LuaEntity"
    );
    run("assert(probe.number(7) == 7)");
}

TEST_F(Sol2ExitPrototypeSafety, FunctionCallCheckRejectsAMissingArgument) {
    rootWithChildren(1);
    EXPECT_EQ(
        error("IRProtoEntity.getParent()"),
        "IRProtoEntity.getParent: entity must be an entity id or LuaEntity"
    );
    EXPECT_EQ(
        error("IRProtoEntity.forEachChild(root)"),
        "IRProtoEntity.forEachChild: fn must be a function, received no value"
    );
    EXPECT_EQ(error("probe.number()"), "probe.number: value must be a number, received no value");
    EXPECT_EQ(error("body.x()"), "ProbeBody.x: self must be ProbeBody userdata, received no value");
    EXPECT_EQ(
        error("body:setPos()"),
        "ProbeBody.setPos: pos must be ProbeVec userdata, received no value"
    );
}

TEST_F(Sol2ExitPrototypeSafety, CppExceptionReachesLuaWithItsWhatText) {
    EXPECT_EQ(error("probe.throwStandard()"), "engine said no");
    run(R"lua(
        local ok, message = pcall(probe.throwStandard)
        assert(not ok and message == "engine said no", tostring(message))
    )lua");
}

TEST_F(Sol2ExitPrototypeSafety, NilForARequiredArgumentRaises) {
    rootWithChildren(1);
    EXPECT_EQ(
        error("IRProtoEntity.getParent(nil)"),
        "IRProtoEntity.getParent: entity must be an entity id or LuaEntity"
    );
    EXPECT_EQ(
        error("IRProtoEntity.forEachChild(root, nil)"),
        "IRProtoEntity.forEachChild: fn must be a function, received nil"
    );
    EXPECT_EQ(error("probe.number(nil)"), "probe.number: value must be a number, received nil");
    EXPECT_EQ(
        error("body:setPos(nil)"),
        "ProbeBody.setPos: pos must be ProbeVec userdata, received nil"
    );
}

TEST_F(Sol2ExitPrototypeSafety, UserdataWhereATableOrLuaEntityIsExpectedRaises) {
    for (const char *value : {"vec", "body"}) {
        SCOPED_TRACE(value);
        EXPECT_EQ(
            error(std::string{"IRProtoEntity.getParent("} + value + ")"),
            "IRProtoEntity.getParent: entity must be an entity id or LuaEntity"
        );
    }

    m_lua.lua()[kPrototypeTable] = IRScript::LuaEntity{1};
    try {
        IRTest::Sol2ExitPrototype::bindEntityHierarchy(state());
        FAIL() << "binding onto userdata did not raise";
    } catch (const OwnedLua::Error &raised) {
        EXPECT_STREQ(raised.what(), "global IRProtoEntity must be a table, received userdata");
    }
    EXPECT_EQ(lua_gettop(state()), 0);
}

TEST_F(Sol2ExitPrototypeSafety, NonIntegerNumberForAnEntityIdRaises) {
    for (const char *value : {"1.5", "-1", "2^53", "math.huge", "0/0"}) {
        SCOPED_TRACE(value);
        EXPECT_EQ(
            error(std::string{"IRProtoEntity.getParent("} + value + ")"),
            "IRProtoEntity.getParent: entity must be an integer entity id"
        );
    }
}

TEST_F(Sol2ExitPrototypeSafety, ErrorInsideALuaCallbackComesBackWithItsMessage) {
    rootWithChildren(2);

    const std::string message =
        error("IRProtoEntity.forEachChild(root, function(id) error('boom') end)");
    EXPECT_EQ(message.find("IRProtoEntity.forEachChild: callback error: "), 0u) << message;
    EXPECT_TRUE(message.ends_with(": boom")) << message;

    EXPECT_EQ(
        error("IRProtoEntity.forEachChild(root, function(id) error({ code = 3 }) end)"),
        "IRProtoEntity.forEachChild: callback error: (error value is a table)"
    );
}

TEST_F(Sol2ExitPrototypeSafety, StackCheckRaisesWhenTheStackCannotGrow) {
    EXPECT_EQ(error("probe.growStack()"), "Lua stack cannot grow by 100000000 slots");
    const EntityId root = rootWithChildren(300);
    run(R"lua(
        local count = 0
        IRProtoEntity.forEachChild(root, function() count = count + 1 end)
        assert(count == 300)
    )lua");
    EXPECT_EQ(m_entity_manager.getChildren(root).size(), 300u);
    EXPECT_EQ(lua_gettop(state()), 0);
}

TEST_F(Sol2ExitPrototypeSafety, LuaErrorRaisedInABoundFunctionKeepsItsMessage) {
    // `luaL_error` puts the position of the calling chunk before the text.
    const std::string message = error("probe.raiseLuaError()");
    EXPECT_TRUE(message.ends_with(": raised with luaL_error")) << message;
}

// --- One case per defect traced to sol2 behaviour ---------------------------

// sol2 compiles its type checks only where `SOL_ALL_SAFETIES_ON` is defined
// before its first include; without them nil written to an object member is
// read through a null pointer. The owned layer has no such switch.
TEST_F(Sol2ExitPrototypeDefects, ChecksHoldWhereSol2IsIncludedFirst) {
    for (const char *value : {"nil", "3", "'x'", "{}"}) {
        SCOPED_TRACE(value);
        const std::string message = error(std::string{"body:setPos("} + value + ")");
        EXPECT_EQ(message.find("ProbeBody.setPos: pos must be ProbeVec userdata"), 0u) << message;
        run("assert(body:x() == 7, 'a refused write leaves the member unchanged')");
    }
    run("body:setPos(vec); assert(body:x() == 42)");
}

// `sol::object::is<sol::table>()` is true for userdata that has `__index`.
TEST_F(Sol2ExitPrototypeDefects, TableCheckIsFalseForUserdata) {
    m_lua.lua()["handle"] = IRScript::LuaEntity{1};
    const sol::object handle = m_lua.lua()["handle"];
    EXPECT_TRUE(handle.is<sol::table>()) << "sol2 at the pinned commit";

    for (const char *name : {"handle", "body"}) {
        SCOPED_TRACE(name);
        lua_getglobal(state(), name);
        EXPECT_FALSE(OwnedLua::isTable(state(), -1));
        EXPECT_THROW(OwnedLua::requireTable(state(), -1, name), OwnedLua::Error);
        lua_pop(state(), 1);
    }
    lua_getglobal(state(), kPrototypeTable);
    EXPECT_TRUE(OwnedLua::isTable(state(), -1));
    lua_pop(state(), 1);
}

// A second `new_usertype<T>` strips the type's `__index` at the next
// collection.
TEST_F(Sol2ExitPrototypeDefects, SecondRegistrationIsRefusedAndMethodsSurviveCollection) {
    EXPECT_FALSE(OwnedLua::registerType<ProbeBody>(state(), "ProbeBody", {}));
    EXPECT_FALSE(OwnedLua::registerType<ProbeBody>(state(), "ProbeBodyAgain", {}));

    run(R"lua(
        collectgarbage()
        collectgarbage()
        assert(body:x() == 7, "the methods of the first registration still resolve")
    )lua");
    EXPECT_EQ(OwnedLua::memberNames<ProbeBody>(state()), (std::vector<std::string>{"setPos", "x"}));
}

// A script that reaches a type's `__gc` can clear it, or run it on an object it
// still holds. What the owned layer does then is in the layer-first file.
TEST_F(Sol2ExitPrototypeDefects, TypeCollectorIsOutOfReach) {
    m_lua.lua()["handle"] = IRScript::LuaEntity{1};
    run("assert(type(getmetatable(handle).__gc) == 'function', 'sol2 at the pinned commit')");
    run("assert(getmetatable(body) == false)");
}

// The API dump reads member names out of sol2's private storage; the owned
// layer answers from its own record.
TEST_F(Sol2ExitPrototypeDefects, MemberNamesComeFromTheLayersOwnRecord) {
    EXPECT_EQ(OwnedLua::memberNames<ProbeBody>(state()), (std::vector<std::string>{"setPos", "x"}));
    EXPECT_EQ(OwnedLua::memberNames<ProbeVec>(state()), std::vector<std::string>{})
        << "registered, no members";
    EXPECT_EQ(OwnedLua::memberNames<IRScript::LuaEntity>(state()), std::nullopt)
        << "registered with sol2, not with the layer";
    EXPECT_EQ(lua_gettop(state()), 0);
}

// A member added after registration is listed, and the objects that already
// exist have it.
TEST_F(Sol2ExitPrototypeDefects, MemberAddedAfterRegistrationIsListedAndCallable) {
    EXPECT_NE(error("body:doubledX()"), "");

    OwnedLua::addMethod<ProbeBody>(state(), OwnedLua::method<&bodyDoubledX>("doubledX"));
    OwnedLua::addMethod<ProbeVec>(state(), OwnedLua::method<&requireANumber>("number"));

    EXPECT_EQ(
        OwnedLua::memberNames<ProbeBody>(state()),
        (std::vector<std::string>{"doubledX", "setPos", "x"})
    );
    EXPECT_EQ(OwnedLua::memberNames<ProbeVec>(state()), std::vector<std::string>{"number"});
    run("assert(body:doubledX() == 14 and body:x() == 7)");
    EXPECT_EQ(
        error("body.doubledX(vec)"),
        "ProbeBody.doubledX: self must be ProbeBody userdata, received userdata of another type"
    );
    EXPECT_EQ(lua_gettop(state()), 0);
}

// Asking whether a type is registered must not register it.
TEST_F(Sol2ExitPrototypeDefects, RegistrationQueryChangesNothing) {
    struct Late {};
    const OwnedLua::Method number = OwnedLua::method<&requireANumber>("number");

    EXPECT_TRUE(OwnedLua::isRegistered<ProbeBody>(state()));
    EXPECT_FALSE(OwnedLua::isRegistered<Late>(state()));
    EXPECT_FALSE(OwnedLua::isRegistered<Late>(state()));
    try {
        OwnedLua::addMethod<Late>(state(), number);
        FAIL() << "adding a member to an unregistered type did not raise";
    } catch (const OwnedLua::Error &raised) {
        EXPECT_STREQ(raised.what(), "object of a type that is not registered in this Lua state");
    }
    EXPECT_EQ(OwnedLua::memberNames<Late>(state()), std::nullopt);

    EXPECT_TRUE(OwnedLua::registerType<Late>(state(), "Late", {number}));
    EXPECT_TRUE(OwnedLua::isRegistered<Late>(state()));
    EXPECT_EQ(OwnedLua::memberNames<Late>(state()), std::vector<std::string>{"number"});
    EXPECT_EQ(lua_gettop(state()), 0);
}

// --- One Lua state, two binding layers ---------------------------------------

TEST_F(Sol2ExitPrototypeCoexistence, OwnedVerbReadsASol2LuaEntity) {
    const EntityId parent = IREntity::createEntity();
    const EntityId child = IREntity::createEntity();
    bind("parent", parent);
    m_lua.lua()["childHandle"] = IRScript::LuaEntity{child};

    run(R"lua(
        IRProtoEntity.setParent(childHandle, parent)
        assert(IRProtoEntity.getParent(childHandle) == parent)
        assert(IRProtoEntity.getParent(LuaEntity.new(parent)) == nil)
    )lua");
    EXPECT_EQ(m_entity_manager.getParent(child), parent);
}

TEST_F(Sol2ExitPrototypeCoexistence, Sol2CallsAnOwnedFunctionAndReadsItsError) {
    const EntityId parent = IREntity::createEntity();
    const EntityId child = IREntity::createEntity();
    IREntity::setParent(child, parent);
    sol::protected_function getParent = m_lua.lua()[kPrototypeTable]["getParent"];

    sol::protected_function_result found = getParent(static_cast<lua_Integer>(child));
    ASSERT_TRUE(found.valid());
    EXPECT_EQ(found.get<EntityId>(), parent);

    sol::protected_function_result refused = getParent("child");
    ASSERT_FALSE(refused.valid());
    // sol2's default handler appends a traceback to the message.
    EXPECT_EQ(
        std::string{sol::error{refused}.what()}.find(
            "IRProtoEntity.getParent: entity must be an entity id or LuaEntity"
        ),
        0u
    );
}

TEST_F(Sol2ExitPrototypeCoexistence, OwnedVerbCallsASol2FunctionAndReadsItsError) {
    const EntityId root = rootWithChildren(3);

    const std::string message =
        error("IRProtoEntity.forEachChild(root, function(id) IREntity.getParent('x') end)");
    EXPECT_EQ(message.find("IRProtoEntity.forEachChild: callback error: "), 0u) << message;
    EXPECT_NE(
        message.find("IREntity.getParent: entity must be an entity id or LuaEntity"),
        std::string::npos
    ) << message;

    run("IRProtoEntity.forEachChild(root, IREntity.clearParent)");
    EXPECT_TRUE(m_entity_manager.getChildren(root).empty());
}

TEST_F(Sol2ExitPrototypeCoexistence, Sol2RejectsAnOwnedObject) {
    EXPECT_NE(
        error("IREntity.getParent(body)").find("entity must be an entity id or LuaEntity"),
        std::string::npos
    );
    const sol::object body = m_lua.lua()["body"];
    EXPECT_FALSE(body.is<IRScript::LuaEntity>());
}

} // namespace
