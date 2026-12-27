#include <gtest/gtest.h>

#include "common/lua_test_support.hpp"

#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/components/component_hover_help.hpp>
#include <irreden/render/hover_help_state.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

namespace {

class LuaHoverHelpTest : public testing::Test {
  protected:
    LuaHoverHelpTest() {
        m_lua.bindLuaDrivenEcs();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
};

TEST_F(LuaHoverHelpTest, SetHelpDescribesAHitRegion) {
    auto result = m_lua.lua().safe_script(
        "region = IRGui.makeHitRegion(0, 0, 20, 10); IRGui.setHelp(region, 'Region help')",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << result.get<sol::error>().what();
    const auto region = m_lua.lua()["region"].get<IREntity::EntityId>();
    const auto &help = IREntity::getComponent<IRComponents::C_HoverHelp>(region);
    EXPECT_EQ(IRPrefab::HoverHelp::text(help.textId_), "Region help");
}

TEST_F(LuaHoverHelpTest, SetHelpAcceptsALuaEntity) {
    auto result = m_lua.lua().safe_script(
        "region = IRGui.makeHitRegion(0, 0, 20, 10); "
        "IRGui.setHelp(LuaEntity.new(region), 'Entity help')",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << result.get<sol::error>().what();
    const auto region = m_lua.lua()["region"].get<IREntity::EntityId>();
    const auto &help = IREntity::getComponent<IRComponents::C_HoverHelp>(region);
    EXPECT_EQ(IRPrefab::HoverHelp::text(help.textId_), "Entity help");
}

TEST_F(LuaHoverHelpTest, SetSceneHelpSetsTheSceneFallback) {
    auto result =
        m_lua.lua().safe_script("IRGui.setSceneHelp('Scene help')", sol::script_pass_on_error);
    ASSERT_TRUE(result.valid()) << result.get<sol::error>().what();
    EXPECT_EQ(IRPrefab::HoverHelp::state().sceneDefault_, "Scene help");
}

TEST_F(LuaHoverHelpTest, UnknownEntityRaises) {
    const std::string error = IRTest::scriptError(m_lua.lua(), "IRGui.setHelp(999999, 'bad')");
    EXPECT_NE(error.find("unknown entity id"), std::string::npos);
}

} // namespace
