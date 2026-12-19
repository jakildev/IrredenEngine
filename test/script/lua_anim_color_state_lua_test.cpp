#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/update/components/component_anim_color_state.hpp>
#include <irreden/update/components/component_anim_color_state_lua.hpp>

#include <irreden/script/lua_script.hpp>

namespace {

using IRComponents::C_AnimColorState;
using IRMath::Color;

// The spring and clip colour systems paint from the base colour they capture
// on their first tick. A script that recolours the voxels underneath writes
// the base (and the current colour) through the binding, and marks the base
// captured, or the next tick paints the old colour back.
class AnimColorStateLuaTest : public testing::Test {
  protected:
    AnimColorStateLuaTest()
        : m_lua{}
        , m_entity_manager{}
        , m_system_manager{} {
        m_lua.bindLuaDrivenEcs();
        m_lua.registerType<Color, Color(int, int, int, int)>(
            "Color",
            "r",
            &Color::red_,
            "g",
            &Color::green_,
            "b",
            &Color::blue_,
            "a",
            &Color::alpha_
        );
        m_lua.registerTypeFromTraits<C_AnimColorState>();
    }

    static bool sameColor(Color a, Color b) {
        return a.red_ == b.red_ && a.green_ == b.green_ && a.blue_ == b.blue_ &&
               a.alpha_ == b.alpha_;
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

TEST_F(AnimColorStateLuaTest, LuaWritesTheColorStateBaseAndCurrent) {
    auto &lua = m_lua.lua();
    const auto id =
        IREntity::createEntity(C_AnimColorState{IRComponents::ANIM_COLOR_BLEND_REPLACE});

    auto registerResult = lua.safe_script(
        R"(
        return IRSystem.registerSystem({
            name = 'RecolorState',
            components = { IRComponent.C_AnimColorState },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    local st = arch.C_AnimColorState:at(i)
                    readInit = st.baseInitialized
                    st.baseColor = Color.new(10, 120, 130, 255)
                    st.currentColor = Color.new(10, 120, 130, 255)
                    st.baseInitialized = true
                end
            end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(registerResult.valid()) << sol::error{registerResult}.what();
    const IRSystem::SystemId stateSysId = registerResult.get<lua_Integer>();
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {stateSysId});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    const auto &state = IREntity::getComponent<C_AnimColorState>(id);
    EXPECT_FALSE(lua["readInit"].get<bool>());
    EXPECT_TRUE(state.baseInitialized_);
    EXPECT_TRUE(sameColor(state.baseColor_, Color{10, 120, 130, 255}));
    EXPECT_TRUE(sameColor(state.currentColor_, Color{10, 120, 130, 255}));
}

} // namespace
