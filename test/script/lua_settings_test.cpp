#include <gtest/gtest.h>

#include <irreden/common/settings_registry.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/script/lua_script.hpp>

#include "../common/engine_log_capture.hpp"

#include <optional>
#include <string>
#include <vector>

namespace {

class LuaSettingsTest : public testing::Test {
  protected:
    LuaSettingsTest()
        : m_lua{}
        , m_entityManager{} {
        m_lua.bindLuaSettings();
    }

    sol::protected_function_result run(const char *source) {
        return m_lua.lua().safe_script(source, sol::script_pass_on_error);
    }

    testing::AssertionResult raisesWith(const char *source, const std::string &needle) {
        auto result = run(source);
        if (result.valid()) {
            return testing::AssertionFailure() << source << " did not raise";
        }
        const std::string message = sol::error{result}.what();
        if (message.find(needle) == std::string::npos) {
            return testing::AssertionFailure() << "expected '" << needle << "' in: " << message;
        }
        return testing::AssertionSuccess();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
};

TEST_F(LuaSettingsTest, RegistersListsAndRoundTripsEveryKind) {
    auto registered = run(R"lua(
        boolValue = false
        enumValue = 1
        floatValue = 0.25
        IRSettings.registerBool('LUA BOOL', function() return boolValue end,
            function(value) boolValue = value end, 'Lua bool setting.')
        IRSettings.registerEnum('LUA ENUM', {'ZERO', 'ONE', 'TWO'},
            function() return enumValue end, function(value) enumValue = value end, 'Lua enum setting.')
        IRSettings.registerFloat('LUA FLOAT', -1, 1,
            function() return floatValue end, function(value) floatValue = value end, 'Lua float setting.')
    )lua");
    ASSERT_TRUE(registered.valid()) << sol::error{registered}.what();

    bool cppValue = true;
    IRPrefab::Settings::registerBool(
        "CPP BOOL",
        [&cppValue] { return cppValue; },
        [&cppValue](bool value) { cppValue = value; },
        "C++ bool setting."
    );

    auto listed = run(R"lua(
        local rows = IRSettings.list()
        assert(#rows == 4)
        assert(rows[1].name == 'LUA BOOL' and rows[1].kind == IRSettings.Kind.BOOL)
        assert(rows[2].name == 'LUA ENUM' and rows[2].kind == IRSettings.Kind.ENUM)
        assert(#rows[2].labels == 3 and rows[2].labels[3] == 'TWO')
        assert(rows[3].name == 'LUA FLOAT' and rows[3].kind == IRSettings.Kind.FLOAT)
        assert(rows[3].min == -1 and rows[3].max == 1)
        assert(rows[4].name == 'CPP BOOL' and rows[4].kind == IRSettings.Kind.BOOL)

        assert(IRSettings.get('LUA BOOL') == false)
        assert(IRSettings.get('LUA ENUM') == 1)
        assert(IRSettings.get('LUA FLOAT') == 0.25)
        assert(IRSettings.get('CPP BOOL') == true)

        IRSettings.set('LUA BOOL', true)
        IRSettings.set('LUA ENUM', 2)
        IRSettings.set('LUA FLOAT', 0.75)
        IRSettings.set('CPP BOOL', false)
        assert(boolValue and enumValue == 2 and floatValue == 0.75)
    )lua");
    ASSERT_TRUE(listed.valid()) << sol::error{listed}.what();
    EXPECT_FALSE(cppValue);

    auto &registry = IRPrefab::Settings::registry();
    EXPECT_EQ(registry.find("LUA BOOL")->description_, "Lua bool setting.");
    EXPECT_EQ(registry.find("LUA ENUM")->description_, "Lua enum setting.");
    EXPECT_EQ(registry.find("LUA FLOAT")->description_, "Lua float setting.");
    EXPECT_EQ(registry.find("CPP BOOL")->description_, "C++ bool setting.");
    registry.set("LUA BOOL", 0.0f);
    registry.set("LUA ENUM", 0.0f);
    registry.set("LUA FLOAT", -0.5f);
    auto cppPathApplied = run("return not boolValue and enumValue == 0 and floatValue == -0.5");
    ASSERT_TRUE(cppPathApplied.valid()) << sol::error{cppPathApplied}.what();
    EXPECT_TRUE(cppPathApplied.get<bool>());

    auto changedInLua = run("boolValue = true; enumValue = 1; floatValue = 0.5");
    ASSERT_TRUE(changedInLua.valid()) << sol::error{changedInLua}.what();
    EXPECT_EQ(registry.get("LUA BOOL"), 1.0f);
    EXPECT_EQ(registry.get("LUA ENUM"), 1.0f);
    EXPECT_FLOAT_EQ(registry.get("LUA FLOAT"), 0.5f);
}

TEST_F(LuaSettingsTest, RejectsUnknownNamesAndInvalidTypedValues) {
    EXPECT_TRUE(raisesWith("return IRSettings.get('MISSING')", "unknown setting"));
    EXPECT_TRUE(raisesWith("IRSettings.set('MISSING', true)", "unknown setting"));
    EXPECT_TRUE(raisesWith(
        "IRSettings.registerEnum('EMPTY', {}, function() return 0 end, function() end)",
        "at least one label"
    ));
    EXPECT_TRUE(raisesWith(
        "IRSettings.registerFloat('RANGE', 2, 1, function() return 1 end, function() end)",
        "finite min < max"
    ));
    EXPECT_TRUE(raisesWith(
        "IRSettings.registerFloat('HUGE', -1e300, 1e300, function() return 0 end, function() end)",
        "fit in float"
    ));
    EXPECT_TRUE(raisesWith(
        "IRSettings.registerBool('DESCRIPTION', function() return false end, function() end, 1)",
        "description must be a string"
    ));

    auto registered = run(R"lua(
        IRSettings.registerBool('BOOL', function() return false end, function() end)
        IRSettings.registerEnum('ENUM', {'A', 'B'}, function() return 0 end, function() end)
        IRSettings.registerFloat('FLOAT', 0, 1, function() return 0 end, function() end)
    )lua");
    ASSERT_TRUE(registered.valid()) << sol::error{registered}.what();
    EXPECT_TRUE(raisesWith("IRSettings.set('BOOL', 1)", "must be a boolean"));
    EXPECT_TRUE(raisesWith("IRSettings.set('ENUM', 2)", "out of range"));
    EXPECT_TRUE(raisesWith("IRSettings.set('FLOAT', 0/0)", "outside its range"));
    EXPECT_TRUE(raisesWith(
        "IRSettings.registerBool('BOOL', function() return false end, function() end)",
        "duplicate setting name"
    ));
}

TEST_F(LuaSettingsTest, LiveEnumLabelsAreReadWhenListedAndWhenSet) {
    std::vector<std::string> labels{"A"};
    int value = 0;
    IRPrefab::Settings::registerLiveEnum(
        "LIVE",
        [&labels](std::vector<std::string> &shown) {
            if (shown == labels) {
                return false;
            }
            shown = labels;
            return true;
        },
        [&value] { return value; },
        [&value](int index) { value = index; }
    );

    auto listed = run(R"lua(
        local row = IRSettings.list()[1]
        assert(row.name == 'LIVE' and row.kind == IRSettings.Kind.ENUM)
        assert(#row.labels == 1 and row.labels[1] == 'A')
    )lua");
    ASSERT_TRUE(listed.valid()) << sol::error{listed}.what();
    EXPECT_TRUE(raisesWith("IRSettings.set('LIVE', 1)", "out of range"));

    labels = {"A", "B"};
    auto set = run("IRSettings.set('LIVE', 1) assert(#IRSettings.list()[1].labels == 2)");
    ASSERT_TRUE(set.valid()) << sol::error{set}.what();
    EXPECT_EQ(value, 1);
}

TEST_F(LuaSettingsTest, AcceptsFloatRangeEndpointsAfterNarrowing) {
    auto endpoints = run(R"lua(
        endpointValue = 0.7
        IRSettings.registerFloat('ENDPOINTS', 0.1, 0.7,
            function() return endpointValue end, function(value) endpointValue = value end)
        assert(math.abs(IRSettings.get('ENDPOINTS') - 0.7) < 0.000001)
        IRSettings.set('ENDPOINTS', 0.1)
        assert(math.abs(IRSettings.get('ENDPOINTS') - 0.1) < 0.000001)
        IRSettings.set('ENDPOINTS', 0.7)
        return IRSettings.get('ENDPOINTS')
    )lua");
    ASSERT_TRUE(endpoints.valid()) << sol::error{endpoints}.what();
    EXPECT_NEAR(endpoints.get<double>(), 0.7, 0.000001);
}

TEST_F(LuaSettingsTest, CallbackErrorsAreLoggedAndDoNotBlockOtherSettings) {
    auto registered = run(R"lua(
        healthy = false
        IRSettings.registerBool('BAD GET', function() error('getter exploded') end, function() end)
        IRSettings.registerBool('BAD SET', function() return false end,
            function() error('setter exploded') end)
        IRSettings.registerBool('HEALTHY', function() return healthy end,
            function(value) healthy = value end)
    )lua");
    ASSERT_TRUE(registered.valid()) << sol::error{registered}.what();

    IRTest::EngineLogCapture logs;
    auto &registry = IRPrefab::Settings::registry();
    EXPECT_NO_THROW(EXPECT_EQ(registry.get("BAD GET"), 0.0f));
    EXPECT_NO_THROW(registry.set("BAD SET", 1.0f));
    EXPECT_NO_THROW(registry.set("HEALTHY", 1.0f));
    EXPECT_EQ(registry.get("HEALTHY"), 1.0f);
    const std::string text = logs.text();
    EXPECT_NE(text.find("IRSettings 'BAD GET' getter error"), std::string::npos);
    EXPECT_NE(text.find("getter exploded"), std::string::npos);
    EXPECT_NE(text.find("IRSettings 'BAD SET' setter error"), std::string::npos);
    EXPECT_NE(text.find("setter exploded"), std::string::npos);
}

TEST_F(LuaSettingsTest, RefusesRegistrationDuringGetterAndSetterCallbacks) {
    auto registered = run(R"lua(
        getterError = ''
        setterError = ''
        IRSettings.registerBool('REENTRANT GET', function()
            local ok, message = pcall(IRSettings.registerBool, 'NESTED GET',
                function() return false end, function() end)
            assert(not ok)
            getterError = message
            return false
        end, function() end)
        IRSettings.registerBool('REENTRANT SET', function() return false end, function()
            local ok, message = pcall(IRSettings.registerBool, 'NESTED SET',
                function() return false end, function() end)
            assert(not ok)
            setterError = message
        end)
    )lua");
    ASSERT_TRUE(registered.valid()) << sol::error{registered}.what();

    auto &registry = IRPrefab::Settings::registry();
    EXPECT_EQ(registry.get("REENTRANT GET"), 0.0f);
    registry.set("REENTRANT SET", 1.0f);
    auto refused = run(R"lua(
        assert(string.find(getterError, 'cannot be registered from a getter or setter', 1, true))
        assert(string.find(setterError, 'cannot be registered from a getter or setter', 1, true))
        IRSettings.registerBool('AFTER CALLBACK', function() return true end, function() end)
        return #IRSettings.list()
    )lua");
    ASSERT_TRUE(refused.valid()) << sol::error{refused}.what();
    EXPECT_EQ(refused.get<int>(), 3);
}

TEST(LuaSettingsLifetimeTest, RegistryReleasesLuaClosuresBeforeStateCloses) {
    IRScript::LuaScript lua;
    std::optional<IREntity::EntityManager> entityManager{std::in_place};
    lua.bindLuaSettings();
    auto registered = lua.lua().safe_script(
        R"lua(
        released = 0
        do
            local token = newproxy(true)
            getmetatable(token).__gc = function() released = released + 1 end
            IRSettings.registerBool('LIFETIME', function() return token ~= nil end, function() end)
        end
    )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(registered.valid()) << sol::error{registered}.what();

    auto retained = lua.lua().safe_script(
        "collectgarbage('collect'); collectgarbage('collect'); return released",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(retained.valid()) << sol::error{retained}.what();
    EXPECT_EQ(retained.get<int>(), 0);

    entityManager.reset();
    auto collected = lua.lua().safe_script(
        "collectgarbage('collect'); collectgarbage('collect'); return released",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(collected.valid()) << sol::error{collected}.what();
    EXPECT_EQ(collected.get<int>(), 1);
}

} // namespace
