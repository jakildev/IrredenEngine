#include <irreden/script/lua_script.hpp>
#include <irreden/world/run_verdict.hpp>
#include <irreden/world/run_verdict_lua.hpp>

#include <gtest/gtest.h>

namespace IREngine {

class LuaRunVerdictTest : public testing::Test {
  protected:
    LuaRunVerdictTest() {
        bindRunVerdictLua(
            m_lua,
            m_verdict,
            [this]() { ++m_closeRequests; },
            [this]() { return m_onMainThread; }
        );
    }

    IRScript::LuaScript m_lua;
    RunVerdict m_verdict;
    int m_closeRequests = 0;
    bool m_onMainThread = true;
};

TEST_F(LuaRunVerdictTest, FailKeepsFirstReasonAndRequestsClose) {
    const auto result = m_lua.lua().safe_script(R"lua(
        IRRun.fail("scripted failure")
        IRRun.fail("later failure")
        return IRRun.failed()
    )lua");

    ASSERT_TRUE(result.valid());
    EXPECT_TRUE(result.get<bool>());
    EXPECT_EQ(m_closeRequests, 2);
    EXPECT_EQ(m_verdict.failureReason(), "scripted failure");
}

TEST_F(LuaRunVerdictTest, FinishResolvesACompletedCheckCleanly) {
    const auto result = m_lua.lua().safe_script(R"lua(
        IRRun.expect("frame-check")
        IRRun.pass("frame-check")
        IRRun.finish()
        return IRRun.failed()
    )lua");

    ASSERT_TRUE(result.valid());
    EXPECT_FALSE(result.get<bool>());
    EXPECT_EQ(m_closeRequests, 1);
    EXPECT_EQ(m_verdict.finalize(), 0);
}

TEST_F(LuaRunVerdictTest, InvalidCheckOperationsRaise) {
    EXPECT_THROW(
        m_lua.lua().safe_script(R"lua(
            IRRun.expect("same")
            IRRun.expect("same")
        )lua"),
        sol::error
    );
    EXPECT_THROW(m_lua.lua().safe_script("IRRun.pass('missing')"), sol::error);
    EXPECT_THROW(m_lua.lua().safe_script("IRRun.fail('')"), sol::error);
    EXPECT_EQ(m_closeRequests, 0);
}

TEST_F(LuaRunVerdictTest, CallsOffTheMainThreadRaiseBeforeMutation) {
    m_onMainThread = false;

    EXPECT_THROW(m_lua.lua().safe_script("IRRun.fail('must not land')"), sol::error);
    EXPECT_FALSE(m_verdict.failed());
    EXPECT_EQ(m_closeRequests, 0);
}

} // namespace IREngine
