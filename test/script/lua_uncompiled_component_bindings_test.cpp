#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/render/components/component_light_blocker_lua.hpp>
#include <irreden/render/components/component_light_source_lua.hpp>
#include <irreden/render/components/component_triangle_canvas_background_lua.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior_lua.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/voxel/components/component_bind_points_lua.hpp>

#include <sol/sol.hpp>

namespace {

class LuaUncompiledComponentBindingsTest : public testing::Test {
  protected:
    LuaUncompiledComponentBindingsTest()
        : m_lua{}
        , m_entityManager{} {
        m_lua.bindLuaDrivenEcs();
        m_lua.registerTypeFromTraits<IRComponents::C_LightBlocker>();
        m_lua.registerTypeFromTraits<IRComponents::C_LightSource>();
        m_lua.registerTypeFromTraits<IRComponents::C_TriangleCanvasBackground>();
        m_lua.registerTypeFromTraits<IRComponents::C_TrixelCanvasRenderBehavior>();
        m_lua.registerTypeFromTraits<IRComponents::C_BindPoints>();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
};

TEST_F(LuaUncompiledComponentBindingsTest, RegistersAndRoundTripsWritableComponentFields) {
    auto result = m_lua.lua().safe_script(
        R"lua(
            local blocker = C_LightBlocker.new()
            blocker.blocksLOS = true
            blocker.opacity = 0.75
            local source = C_LightSource.new()
            source.intensity = 3.5
            source.radius = 11
            local behavior = C_TrixelCanvasRenderBehavior.new()
            behavior.useCameraZoom = false
            behavior.staticPixelOffsetX = 2.5
            return blocker.blocksLOS, blocker.opacity, source.intensity, source.radius,
                   behavior.useCameraZoom, behavior.staticPixelOffsetX
        )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_TRUE(result.get<bool>(0));
    EXPECT_FLOAT_EQ(result.get<float>(1), 0.75f);
    EXPECT_FLOAT_EQ(result.get<float>(2), 3.5f);
    EXPECT_EQ(result.get<int>(3), 11);
    EXPECT_FALSE(result.get<bool>(4));
    EXPECT_FLOAT_EQ(result.get<float>(5), 2.5f);
}

TEST_F(LuaUncompiledComponentBindingsTest, RegistersBehaviorAndBindPointMethods) {
    auto result = m_lua.lua().safe_script(
        R"lua(
            local background = C_TriangleCanvasBackground.new()
            background:setPatternZoomMultiplier(2)
            background:zoomPatternIn()
            background:zoomPatternOut()
            local points = C_BindPoints.new()
            return points:pointCount(), points:hasPoint('tip')
        )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_EQ(result.get<lua_Integer>(0), 0);
    EXPECT_FALSE(result.get<bool>(1));
}

} // namespace
