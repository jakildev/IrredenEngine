// A wrong-typed write to a member pointer through `arch.C:at(i)` in an EVAL
// tick. The binding header comes before `lua_script.hpp` on purpose: it reaches
// sol2 through `ir_script_utils.hpp`.

#include <gtest/gtest.h>

#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/script/lua_bindings_default.hpp>
#include <irreden/script/lua_script.hpp>

#include <string>

namespace {

struct SolCheckProbe {
    IRMath::vec3 pos_{1.0f, 2.0f, 3.0f};
};

} // namespace

namespace IRScript {
template <> inline constexpr bool kHasLuaBinding<SolCheckProbe> = true;

template <> inline void bindLuaType<SolCheckProbe>(LuaScript &script) {
    script
        .registerType<SolCheckProbe, SolCheckProbe()>("SolCheckProbe", "pos", &SolCheckProbe::pos_);
}
} // namespace IRScript

namespace {

class LuaSolChecksTest : public testing::Test {
  protected:
    LuaSolChecksTest() {
        m_lua.bindLuaDrivenEcs();
        IRScript::registerStandardBindings(m_lua);
        m_lua.registerTypeFromTraits<SolCheckProbe>();
    }

    // Assigns the Lua expression @p value to `pos` of row 0 in one tick and
    // returns the message the assignment raised, empty when it raised nothing.
    // Only the assignment is protected, so a failed row lookup is not a pass.
    std::string assignPosError(const std::string &value) {
        const auto system = m_lua.lua().safe_script(
            "caught = 'no tick ran'\n"
            "return IRSystem.registerSystem({ name = 'SolCheck" +
                std::to_string(m_ticks++) +
                "', components = { IRComponent.SolCheckProbe }, tick = function(arch)\n"
                "    local row, value = arch.SolCheckProbe:at(0), " +
                value +
                "\n"
                "    local ok, message = pcall(function() row.pos = value end)\n"
                "    caught = ok and '' or tostring(message)\n"
                "end })",
            sol::script_pass_on_error
        );
        if (!system.valid()) {
            return sol::error{system}.what();
        }
        m_system_manager.executeSystem(system.get<lua_Integer>());
        return m_lua.lua()["caught"].get<std::string>();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    int m_ticks = 0;
};

TEST_F(LuaSolChecksTest, WrongTypedMemberWriteRaisesAndLeavesTheRowUnchanged) {
    const auto entity = IREntity::createEntity(SolCheckProbe{});
    const auto pos = [&] { return IREntity::getComponent<SolCheckProbe>(entity).pos_; };

    for (const std::string value : {"nil", "3", "'x'"}) {
        SCOPED_TRACE(value);
        EXPECT_NE(assignPosError(value).find("userdata"), std::string::npos);
        EXPECT_EQ(pos(), IRMath::vec3(1.0f, 2.0f, 3.0f));
    }

    EXPECT_EQ(assignPosError("vec3.new(4, 5, 6)"), "");
    EXPECT_EQ(pos(), IRMath::vec3(4.0f, 5.0f, 6.0f));
}

} // namespace
