#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/script/lua_script.hpp>

#include <system_dsl.hpp>

#include <sol/sol.hpp>

#include <string>

namespace {

// A CODEGEN tick body may call exactly the intrinsics in the codegen
// registry, and the same body must run unchanged under `mode = "eval"`. This
// walks the registry against the EVAL runtime's bindings, so an entry added on
// the CODEGEN side without its runtime twin fails here instead of raising
// "attempt to call nil" in a creation that switches modes. No RenderManager:
// binding only registers lambdas, so presence is checkable headless.
class LuaIntrinsicParityTest : public testing::Test {
  protected:
    LuaIntrinsicParityTest() {
        m_lua.bindLuaDrivenEcs();
    }

    bool isFunction(const std::string &expr) {
        auto result = m_lua.lua().safe_script(
            "return type(" + expr + ") == 'function'",
            sol::script_pass_on_error
        );
        return result.valid() && result.get<bool>();
    }

    IRScript::LuaScript m_lua; // declared FIRST → destroyed LAST
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

TEST_F(LuaIntrinsicParityTest, EveryCodegenIntrinsicIsBoundInEval) {
    const auto &registry = IRLuaCodegen::intrinsicRegistry();
    ASSERT_GT(registry.size(), 0u);

    std::string missing;
    for (const auto &intrinsic : registry) {
        const std::string expr = std::string(intrinsic.luaNamespace_) + "." + intrinsic.luaName_;
        if (!isFunction(expr)) {
            missing += (missing.empty() ? "" : ", ") + expr;
        }
    }
    EXPECT_TRUE(missing.empty()) << "codegen intrinsics with no EVAL binding: " << missing;
}

TEST_F(LuaIntrinsicParityTest, IRMathClampMatchesCodegenLowering) {
    auto result = m_lua.lua().safe_script(
        R"lua(
        return IRMath.clamp(5, 0, 3), IRMath.clamp(-1, 0, 3), IRMath.clamp(1.5, 0, 3)
    )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid());
    EXPECT_FLOAT_EQ(result.get<float>(0), 3.0f);
    EXPECT_FLOAT_EQ(result.get<float>(1), 0.0f);
    EXPECT_FLOAT_EQ(result.get<float>(2), 1.5f);
}

} // namespace
