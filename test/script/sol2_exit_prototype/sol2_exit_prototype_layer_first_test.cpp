// The owned layer included before anything else and used with no sol2 header
// in the file, on a Lua state sol2 never touched. The sol2-first cases are in
// sol2_exit_prototype_test.cpp.

#include "script/sol2_exit_prototype/owned_lua.hpp"

#include <gtest/gtest.h>

#include <array>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

namespace OwnedLua = IRTest::OwnedLua;

struct LayerFirstVec {
    double x_ = 0.0;
};

struct LayerFirstBody {
    LayerFirstVec pos_{7.0};
};

int bodySetPos(lua_State *state) {
    auto &body = OwnedLua::requireObject<LayerFirstBody>(state, 1, "LayerFirstBody.setPos: self");
    body.pos_ = OwnedLua::requireObject<LayerFirstVec>(state, 2, "LayerFirstBody.setPos: pos");
    return 0;
}

int bodyX(lua_State *state) {
    lua_pushnumber(
        state,
        OwnedLua::requireObject<LayerFirstBody>(state, 1, "LayerFirstBody.x: self").pos_.x_
    );
    return 1;
}

// Counts its destruction once, on the copy that was not moved from.
class DestructionCounter {
  public:
    DestructionCounter(int *count, int tag)
        : m_count{count}
        , m_tag{tag} {}
    DestructionCounter(DestructionCounter &&other) noexcept
        : m_count{std::exchange(other.m_count, nullptr)}
        , m_tag{other.m_tag} {}
    DestructionCounter(const DestructionCounter &) = delete;
    DestructionCounter &operator=(const DestructionCounter &) = delete;
    DestructionCounter &operator=(DestructionCounter &&) = delete;
    ~DestructionCounter() {
        if (m_count != nullptr) {
            ++*m_count;
        }
    }

    int tag() const {
        return m_tag;
    }

  private:
    int *m_count;
    int m_tag;
};

int counterTag(lua_State *state) {
    lua_pushinteger(
        state,
        OwnedLua::requireObject<DestructionCounter>(state, 1, "DestructionCounter.tag: self").tag()
    );
    return 1;
}

class Sol2ExitPrototypeLayerFirst : public testing::Test {
  protected:
    Sol2ExitPrototypeLayerFirst()
        : m_state{luaL_newstate()} {
        luaL_openlibs(m_state);
    }

    ~Sol2ExitPrototypeLayerFirst() override {
        close();
    }

    void close() {
        if (m_state != nullptr) {
            lua_close(m_state);
            m_state = nullptr;
        }
    }

    // The error @p source raises, empty when it raises nothing.
    std::string error(const std::string &source) {
        std::string message;
        if (luaL_loadstring(m_state, source.c_str()) != 0 || lua_pcall(m_state, 0, 0, 0) != 0) {
            message = lua_tostring(m_state, -1);
            lua_pop(m_state, 1);
        }
        return message;
    }

    // A registered object, owned by Lua, under the global @p name.
    void setCounterGlobal(const char *name, int *destroyed) {
        OwnedLua::registerType<DestructionCounter>(
            m_state,
            "DestructionCounter",
            {OwnedLua::method<&counterTag>("tag")}
        );
        OwnedLua::pushObject<DestructionCounter>(m_state, destroyed, 7);
        lua_setglobal(m_state, name);
    }

    lua_State *m_state;
};

// sol2 compiles its type checks only where `SOL_ALL_SAFETIES_ON` is defined
// before its first include. This file defines nothing and includes the layer
// first.
TEST_F(Sol2ExitPrototypeLayerFirst, ChecksHoldWhereTheLayerIsIncludedFirst) {
    ASSERT_TRUE(OwnedLua::registerType<LayerFirstVec>(m_state, "LayerFirstVec", {}));
    ASSERT_TRUE(
        OwnedLua::registerType<LayerFirstBody>(
            m_state,
            "LayerFirstBody",
            {OwnedLua::method<&bodySetPos>("setPos"), OwnedLua::method<&bodyX>("x")}
        )
    );
    OwnedLua::pushObject<LayerFirstBody>(m_state);
    lua_setglobal(m_state, "body");
    OwnedLua::pushObject<LayerFirstVec>(m_state).x_ = 42.0;
    lua_setglobal(m_state, "vec");

    for (const char *value : {"nil", "3", "'x'", "{}", "body"}) {
        SCOPED_TRACE(value);
        const std::string message = error(std::string{"body:setPos("} + value + ")");
        EXPECT_EQ(message.find("LayerFirstBody.setPos: pos must be LayerFirstVec userdata"), 0u)
            << message;
        EXPECT_EQ(error("assert(body:x() == 7)"), "");
    }
    EXPECT_EQ(error("body:setPos(vec); assert(body:x() == 42)"), "");
}

// sol2 finds a stored callable's collector by the spelling of its type name,
// and two lambdas can share one spelling. Here each closure carries its own.
TEST_F(Sol2ExitPrototypeLayerFirst, EachClosureRunsItsOwnDestructor) {
    int smallDestroyed = 0;
    int largeDestroyed = 0;
    int replacedDestroyed = 0;

    lua_newtable(m_state);
    OwnedLua::setClosure(
        m_state,
        -1,
        "small",
        [guard = DestructionCounter{&smallDestroyed, 1}](lua_State *state) {
            lua_pushinteger(state, guard.tag());
            return 1;
        }
    );
    OwnedLua::setClosure(
        m_state,
        -1,
        "large",
        [guard = DestructionCounter{&largeDestroyed, 2},
         padding = std::array<double, 16>{}](lua_State *state) {
            lua_pushinteger(state, guard.tag() + static_cast<int>(padding[0]));
            return 1;
        }
    );
    OwnedLua::setClosure(
        m_state,
        -1,
        "replaced",
        [guard = DestructionCounter{&replacedDestroyed, 3}](lua_State *state) {
            lua_pushinteger(state, guard.tag());
            return 1;
        }
    );
    lua_setglobal(m_state, "closures");

    EXPECT_EQ(
        error(
            "assert(closures.small() == 1 and closures.large() == 2 and closures.replaced() == 3)"
        ),
        ""
    );
    EXPECT_EQ(error("closures.replaced = nil; collectgarbage(); collectgarbage()"), "");
    EXPECT_EQ(replacedDestroyed, 1);
    EXPECT_EQ(smallDestroyed, 0);
    EXPECT_EQ(largeDestroyed, 0);
    EXPECT_EQ(error("assert(closures.small() == 1 and closures.large() == 2)"), "");

    close();
    EXPECT_EQ(smallDestroyed, 1);
    EXPECT_EQ(largeDestroyed, 1);
    EXPECT_EQ(replacedDestroyed, 1);
}

// The type is looked up before the object is built, so nothing is constructed
// or left on the stack.
TEST_F(Sol2ExitPrototypeLayerFirst, ObjectOfAnUnregisteredTypeIsRefused) {
    struct Unregistered {};
    EXPECT_THROW(OwnedLua::pushObject<Unregistered>(m_state), OwnedLua::Error);
    EXPECT_EQ(lua_gettop(m_state), 0);
}

TEST_F(Sol2ExitPrototypeLayerFirst, ObjectWhoseConstructorThrowsLeavesTheStackAlone) {
    struct Throws {
        Throws() {
            throw std::runtime_error{"constructor refused"};
        }
    };
    ASSERT_TRUE(OwnedLua::registerType<Throws>(m_state, "Throws", {}));
    EXPECT_THROW(OwnedLua::pushObject<Throws>(m_state), std::runtime_error);
    EXPECT_EQ(lua_gettop(m_state), 0);
    EXPECT_EQ(error("collectgarbage(); collectgarbage()"), "");
}

// A relative index names the caller's slot, whatever the check pushes.
TEST_F(Sol2ExitPrototypeLayerFirst, ObjectIsReadAtAbsoluteAndRelativeIndices) {
    ASSERT_TRUE(OwnedLua::registerType<LayerFirstVec>(m_state, "LayerFirstVec", {}));
    ASSERT_TRUE(OwnedLua::registerType<LayerFirstBody>(m_state, "LayerFirstBody", {}));
    LayerFirstVec *vec = &OwnedLua::pushObject<LayerFirstVec>(m_state);
    LayerFirstBody *body = &OwnedLua::pushObject<LayerFirstBody>(m_state);

    EXPECT_EQ(&OwnedLua::requireObject<LayerFirstVec>(m_state, 1, "vec"), vec);
    EXPECT_EQ(&OwnedLua::requireObject<LayerFirstVec>(m_state, -2, "vec"), vec);
    EXPECT_EQ(&OwnedLua::requireObject<LayerFirstBody>(m_state, 2, "body"), body);
    EXPECT_EQ(&OwnedLua::requireObject<LayerFirstBody>(m_state, -1, "body"), body);
    for (int index : {2, -1}) {
        SCOPED_TRACE(index);
        try {
            OwnedLua::requireObject<LayerFirstVec>(m_state, index, "vec");
            ADD_FAILURE() << "an object of another type was accepted";
        } catch (const OwnedLua::Error &raised) {
            EXPECT_STREQ(
                raised.what(),
                "vec must be LayerFirstVec userdata, received userdata of another type"
            );
        }
    }
    EXPECT_EQ(lua_gettop(m_state), 2);
}

// The slot of a missing argument is the one the check's own push fills next.
TEST_F(Sol2ExitPrototypeLayerFirst, MissingObjectArgumentIsNamedAsNoValue) {
    ASSERT_TRUE(OwnedLua::registerType<LayerFirstVec>(m_state, "LayerFirstVec", {}));
    for (int present : {0, 1}) {
        SCOPED_TRACE(present);
        lua_settop(m_state, present);
        try {
            OwnedLua::requireObject<LayerFirstVec>(m_state, present + 1, "self");
            ADD_FAILURE() << "a missing argument was accepted";
        } catch (const OwnedLua::Error &raised) {
            EXPECT_STREQ(raised.what(), "self must be LayerFirstVec userdata, received no value");
        }
        EXPECT_EQ(lua_gettop(m_state), present);
    }
}

// The destination is checked before the callable moves into the Lua state, so
// a refused registration destroys it at once.
TEST_F(Sol2ExitPrototypeLayerFirst, RefusedClosureReleasesItsCapture) {
    int destroyed = 0;
    auto callable = [guard = DestructionCounter{&destroyed, 1}](lua_State *) { return 0; };
    lua_pushboolean(m_state, 1);
    try {
        OwnedLua::setClosure(m_state, -1, "closure", std::move(callable));
        ADD_FAILURE() << "a boolean was accepted as the destination";
    } catch (const OwnedLua::Error &raised) {
        EXPECT_STREQ(raised.what(), "closure must be a table, received boolean");
    }
    EXPECT_EQ(destroyed, 1);
    EXPECT_EQ(lua_gettop(m_state), 1);
    EXPECT_EQ(lua_type(m_state, -1), LUA_TBOOLEAN);
}

// The write to the destination runs Lua code when the table has `__newindex`.
// An error raised there reaches the caller, and collection releases the
// capture.
TEST_F(Sol2ExitPrototypeLayerFirst, ClosureRefusedByTheTableIsCollected) {
    int destroyed = 0;
    lua_pushlightuserdata(m_state, &destroyed);
    lua_setglobal(m_state, "counter");
    lua_pushcfunction(m_state, [](lua_State *state) {
        lua_getglobal(state, "counter");
        int *count = static_cast<int *>(lua_touserdata(state, -1));
        OwnedLua::setClosure(
            state,
            1,
            "closure",
            [guard = DestructionCounter{count, 1}](lua_State *) { return 0; }
        );
        return 0;
    });
    lua_setglobal(m_state, "attach");

    const std::string message = error(
        "attach(setmetatable({}, { __newindex = function() error('read-only table', 0) end }))"
    );
    EXPECT_EQ(message, "read-only table");
    EXPECT_EQ(error("collectgarbage(); collectgarbage()"), "");
    EXPECT_EQ(destroyed, 1);
}

// `getmetatable` is in the base library. A script that reached the metatable
// could clear the collector, or run it on an object it still holds.
TEST_F(Sol2ExitPrototypeLayerFirst, ScriptCannotReachTheCollectorOfAType) {
    int keptDestroyed = 0;
    int droppedDestroyed = 0;
    setCounterGlobal("kept", &keptDestroyed);
    setCounterGlobal("dropped", &droppedDestroyed);

    EXPECT_EQ(error("assert(getmetatable(kept) == false)"), "");
    EXPECT_EQ(error("assert(kept.__gc == nil and kept.__metatable == nil)"), "");
    EXPECT_NE(error("getmetatable(kept).__gc = nil"), "");
    EXPECT_NE(error("getmetatable(kept).__gc(kept)"), "");
    EXPECT_NE(error("setmetatable(kept, {})"), "");
    EXPECT_EQ(keptDestroyed, 0);

    EXPECT_EQ(error("dropped = nil; collectgarbage(); collectgarbage()"), "");
    EXPECT_EQ(droppedDestroyed, 1);
    EXPECT_EQ(error("assert(kept:tag() == 7)"), "");
    EXPECT_EQ(keptDestroyed, 0);

    close();
    EXPECT_EQ(keptDestroyed, 1);
    EXPECT_EQ(droppedDestroyed, 1);
}

// The `debug` library ignores `__metatable`. The collector then still destroys
// an object once, and only an object of its own type.
TEST_F(Sol2ExitPrototypeLayerFirst, CollectorCalledByHandDestroysOnce) {
    int destroyed = 0;
    setCounterGlobal("object", &destroyed);
    ASSERT_TRUE(OwnedLua::registerType<LayerFirstVec>(m_state, "LayerFirstVec", {}));
    OwnedLua::pushObject<LayerFirstVec>(m_state);
    lua_setglobal(m_state, "vec");

    EXPECT_EQ(
        error(
            "collect = debug.getmetatable(object).__gc; collect(); collect(3); collect(vec); "
            "debug.getmetatable(vec).__gc(object)"
        ),
        ""
    );
    EXPECT_EQ(destroyed, 0);
    EXPECT_EQ(error("tag = object.tag; collect(object); collect(object)"), "");
    EXPECT_EQ(destroyed, 1);
    EXPECT_EQ(
        error("tag(object)"),
        "DestructionCounter.tag: self must be DestructionCounter userdata, "
        "received userdata of another type"
    );

    close();
    EXPECT_EQ(destroyed, 1);
}

// Lua runs the finalizers of one collection newest object first. An older
// object's finalizer can therefore hold an object that is already destroyed.
TEST_F(Sol2ExitPrototypeLayerFirst, FinalizerCannotReadADestroyedObject) {
    int destroyed = 0;
    EXPECT_EQ(error("older = newproxy(true)"), "");
    setCounterGlobal("object", &destroyed);
    EXPECT_EQ(
        error(
            "local held, tag = object, object.tag; "
            "getmetatable(older).__gc = function() accepted, message = pcall(tag, held) end; "
            "older, object = nil, nil"
        ),
        ""
    );
    EXPECT_EQ(error("collectgarbage(); collectgarbage()"), "");
    EXPECT_EQ(destroyed, 1);
    EXPECT_EQ(error("assert(accepted == false, 'the destroyed object was read')"), "");
    EXPECT_EQ(
        error("error(message, 0)"),
        "DestructionCounter.tag: self must be DestructionCounter userdata, "
        "received userdata of another type"
    );
}

TEST_F(Sol2ExitPrototypeLayerFirst, FinalizerCannotCallADestroyedClosure) {
    int destroyed = 0;
    EXPECT_EQ(error("older = newproxy(true)"), "");
    lua_newtable(m_state);
    OwnedLua::setClosure(
        m_state,
        -1,
        "tag",
        [guard = DestructionCounter{&destroyed, 7}](lua_State *state) {
            lua_pushinteger(state, guard.tag());
            return 1;
        }
    );
    lua_setglobal(m_state, "closures");
    EXPECT_EQ(
        error(
            "local tag = closures.tag; "
            "getmetatable(older).__gc = function() accepted, message = pcall(tag) end; "
            "assert(tag() == 7); older, closures = nil, nil"
        ),
        ""
    );
    EXPECT_EQ(error("collectgarbage(); collectgarbage()"), "");
    EXPECT_EQ(destroyed, 1);
    EXPECT_EQ(error("assert(accepted == false, 'the destroyed closure was called')"), "");
    EXPECT_EQ(error("error(message, 0)"), "function called after Lua collected its state");
}

} // namespace
