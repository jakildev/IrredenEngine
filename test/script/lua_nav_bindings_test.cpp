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
#include <set>
#include <tuple>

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

TEST_F(LuaNavBindingsTest, SetCostClipsWorldRectangleToFieldWindow) {
    auto result = m_lua.lua().safe_script(
        R"lua(
        local field = IRNav.createField({
            cellSize = 1, minX = 0, minY = 0, maxX = 12, maxY = 10,
        })
        assert(IRNav.setCost(field, -10000, -10000, 10000, 10000, 1))
        assert(IRNav.setGoal(field, 11, 9))
        assert(IRNav.rebuild(field))
        return IRNav.distance(field, 0, 0)
    )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error(result).what();
    EXPECT_GT(result.get<float>(), 0.0f);
}

TEST_F(LuaNavBindingsTest, QueryableGatherUsesCappedThreadScratch) {
    constexpr std::array<IRMath::vec3, 5> kPositions{
        IRMath::vec3{1.0f, 2.0f, 3.0f},
        IRMath::vec3{2.0f, 3.0f, 4.0f},
        IRMath::vec3{3.0f, 4.0f, 5.0f},
        IRMath::vec3{4.0f, 5.0f, 6.0f},
        IRMath::vec3{5.0f, 6.0f, 7.0f},
    };
    std::array<IREntity::EntityId, 5> entities{};
    for (std::size_t i = 0; i < entities.size(); ++i) {
        entities[i] = IREntity::createEntity(
            IRComponents::C_WorldTransform{
                kPositions[i],
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f},
            }
        );
        auto tagged =
            m_lua.lua()["IRSpatial"]["setQueryable"](static_cast<lua_Integer>(entities[i]), true);
        ASSERT_TRUE(tagged.valid());
    }

    m_systemManager.executeSystem(IRSystem::System<IRSystem::BUILD_SPATIAL_INDEX>::create());

    auto result = m_lua.lua().safe_script(
        R"lua(
        local all = IRSpatial.gather(3, 4, 5, 8, 64)
        local hits = {}
        for k = 0, all - 1 do
            hits[k + 1] = { IRSpatial.hitX(k), IRSpatial.hitY(k), IRSpatial.hitZ(k) }
        end
        local capped = IRSpatial.gather(3, 4, 5, 8, 2)
        return hits, all, capped, IRSpatial.hitX(2)
    )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error(result).what();
    EXPECT_EQ(result.get<int>(1), 5);
    EXPECT_EQ(result.get<int>(2), 2);
    EXPECT_FLOAT_EQ(result.get<float>(3), 0.0f);

    std::set<std::tuple<float, float, float>> actual;
    const sol::table hits = result.get<sol::table>(0);
    for (std::size_t i = 1; i <= kPositions.size(); ++i) {
        const sol::table hit = hits.get<sol::table>(i);
        actual.emplace(hit.get<float>(1), hit.get<float>(2), hit.get<float>(3));
    }
    std::set<std::tuple<float, float, float>> expected;
    for (const IRMath::vec3 &position : kPositions) {
        expected.emplace(position.x, position.y, position.z);
    }
    EXPECT_EQ(actual, expected);
}

TEST_F(LuaNavBindingsTest, EvalSystemRefreshesSpatialCacheBeforeRows) {
    std::array<IREntity::EntityId, 5> entities{};
    for (std::size_t i = 0; i < entities.size(); ++i) {
        entities[i] = IREntity::createEntity(
            IRComponents::C_WorldTransform{
                {static_cast<float>(i), 2.0f, 3.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f},
            }
        );
        IREntity::setComponent(entities[i], IRComponents::C_SpatialQueryable{});
    }

    IRScript::detail::refreshSpatialQueryCaches();
    m_systemManager.executeSystem(IRSystem::System<IRSystem::BUILD_SPATIAL_INDEX>::create());
    m_lua.lua()["driver"] = static_cast<lua_Integer>(entities[0]);
    auto registered = m_lua.lua().safe_script(
        R"lua(
        local Marker = IRComponent.register('EvalOnlyGatherMarker', { value = 0 })
        IREntity.addLuaComponent(LuaEntity.new(driver), Marker)
        evalGatherCount = -1
        return IRSystem.registerSystem({
            name = 'EvalOnlyGather',
            components = { Marker },
            mode = 'eval',
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    evalGatherCount = IRSpatial.gather(2, 2, 3, 8, 64)
                end
            end,
        })
    )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(registered.valid()) << sol::error(registered).what();

    m_systemManager.executeSystem(static_cast<IRSystem::SystemId>(registered.get<lua_Integer>()));
    EXPECT_EQ(m_lua.lua()["evalGatherCount"].get<int>(), 5);
}

TEST_F(LuaNavBindingsTest, SetQueryableErrorNamesSpatialApi) {
    auto result = m_lua.lua().safe_script(
        "local ok, err = pcall(IRSpatial.setQueryable, {}, true); return ok, err",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error(result).what();
    EXPECT_FALSE(result.get<bool>(0));
    EXPECT_NE(result.get<std::string>(1).find("IRSpatial.setQueryable:"), std::string::npos);
}

} // namespace
