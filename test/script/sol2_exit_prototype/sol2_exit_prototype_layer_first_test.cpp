// The owned layer included before anything else and used with no sol2 header
// in the file, on a Lua state sol2 never touched. The sol2-first cases are in
// sol2_exit_prototype_test.cpp.

#include "script/sol2_exit_prototype/owned_lua.hpp"

#include <gtest/gtest.h>

#include <array>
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

} // namespace
