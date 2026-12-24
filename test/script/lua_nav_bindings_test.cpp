#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/script/lua_nav_bindings.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/spatial/components/component_spatial_index.hpp>
#include <irreden/spatial/systems/system_build_spatial_index.hpp>

#include <sol/sol.hpp>

#include <array>

namespace {

class LuaNavBindingsTest : public testing::Test {
  protected:
    LuaNavBindingsTest() {
        m_lua.bindLuaDrivenEcs();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
};

TEST_F(LuaNavBindingsTest, FlowRoutesTowardTheWallGap) {
    auto result = m_lua.lua().safe_script(
        R"lua(
        local field = IRNav.createField({
            cellSize = 1, minX = 0, minY = 0, maxX = 12, maxY = 10,
        })
        assert(field == 0)
        assert(IRNav.setCost(field, 0, 0, 12, 10, 1))
        assert(IRNav.setCost(field, 5, 0, 6, 7, 0))
        assert(IRNav.setCost(field, 5, 8, 6, 10, 0))
        assert(IRNav.setGoal(field, 9.5, 4.5))
        assert(IRNav.rebuild(field))
        return IRNav.flowX(field, 2.1, 4.2),
               IRNav.flowY(field, 2.1, 4.2),
               IRNav.distance(field, 2.1, 4.2)
    )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error(result).what();
    EXPECT_GT(result.get<float>(0), 0.0f);
    EXPECT_GT(result.get<float>(1), 0.0f);
    EXPECT_GT(result.get<float>(2), 0.0f);
}

TEST_F(LuaNavBindingsTest, QueryableGatherUsesCappedThreadScratch) {
    std::array<IREntity::EntityId, 5> entities{};
    for (std::size_t i = 0; i < entities.size(); ++i) {
        entities[i] = IREntity::createEntity(
            IRComponents::C_WorldTransform{
                {static_cast<float>(i), 2.0f, 3.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f},
            }
        );
        auto tagged =
            m_lua.lua()["IRSpatial"]["setQueryable"](static_cast<lua_Integer>(entities[i]), true);
        ASSERT_TRUE(tagged.valid());
    }

    m_systemManager.executeSystem(IRSystem::System<IRSystem::BUILD_SPATIAL_INDEX>::create());
    IRScript::detail::refreshSpatialQueryCaches();

    auto result = m_lua.lua().safe_script(
        R"lua(
        local all = IRSpatial.gather(2, 2, 3, 8, 64)
        local count = IRSpatial.gather(2, 2, 3, 8, 2)
        return all, count, IRSpatial.hitX(0), IRSpatial.hitY(0), IRSpatial.hitZ(0),
               IRSpatial.hitX(2)
    )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error(result).what();
    EXPECT_EQ(result.get<int>(0), 5);
    EXPECT_EQ(result.get<int>(1), 2);
    EXPECT_GE(result.get<float>(2), 0.0f);
    EXPECT_LE(result.get<float>(2), 4.0f);
    EXPECT_FLOAT_EQ(result.get<float>(3), 2.0f);
    EXPECT_FLOAT_EQ(result.get<float>(4), 3.0f);
    EXPECT_FLOAT_EQ(result.get<float>(5), 0.0f);
}

} // namespace
