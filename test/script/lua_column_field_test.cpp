// Per-field access to a C++ column in an EVAL tick: `arch.C:getField(i, "f")`
// and `arch.C:setField(i, "f", v)`.

#include <gtest/gtest.h>

#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/render/components/component_text_style_lua.hpp>
#include <irreden/script/lua_bindings_default.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/update/components/component_collision_response_lua.hpp>
#include <irreden/update/components/component_velocity_3d_lua.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace {

struct ColumnProbe {
    double wide_ = 0.25;
    bool on_ = false;
    std::int32_t hits_ = 0;
    float speed_ = 0.0f;
    IRMath::vec3 pos_{0.0f};
    std::string label_ = "start";
    std::uint8_t small_ = 0;
    std::vector<int> trail_;

    bool operator==(const ColumnProbe &) const = default;
};

} // namespace

namespace IRScript {
template <> inline constexpr bool kHasLuaBinding<ColumnProbe> = true;

template <> inline void bindLuaType<ColumnProbe>(LuaScript &script) {
    sol::usertype<ColumnProbe> type = script.registerType<ColumnProbe, ColumnProbe()>(
        "ColumnProbe",
        "wide",
        &ColumnProbe::wide_,
        "on",
        &ColumnProbe::on_,
        "hits",
        &ColumnProbe::hits_,
        "speed",
        &ColumnProbe::speed_,
        "pos",
        &ColumnProbe::pos_,
        "label",
        &ColumnProbe::label_,
        "small",
        &ColumnProbe::small_,
        "doubled",
        [](const ColumnProbe &probe) { return probe.speed_ * 2.0f; }
    );
    // Hands Lua a reference into the row, as a container property does.
    type["trail"] =
        sol::property([](ColumnProbe &probe) -> std::vector<int> & { return probe.trail_; });
    type["tint"] = sol::property(
        [](const ColumnProbe &probe) { return probe.pos_; },
        [](ColumnProbe &probe, IRMath::vec3 value) { probe.pos_ = value; }
    );
    type["half"] = sol::property(
        [](const ColumnProbe &probe) { return probe.speed_ * 0.5f; },
        [](ColumnProbe &probe, float value) { probe.speed_ = value * 2.0f; }
    );
    // Optional: reads nil while the trail is empty, and nil clears it.
    type["first"] = sol::property(
        [](const ColumnProbe &probe) {
            return probe.trail_.empty() ? sol::optional<int>{} : probe.trail_.front();
        },
        [](ColumnProbe &probe, sol::object value) {
            probe.trail_.clear();
            if (value.get_type() != sol::type::lua_nil) {
                probe.trail_.push_back(value.as<int>());
            }
        }
    );
    type["span"] = sol::property(
        [](ColumnProbe &probe, sol::this_state ts) {
            return sol::state_view{ts}.create_table_with("low", probe.speed_, "high", probe.wide_);
        },
        [](ColumnProbe &probe, sol::object value) {
            const bool isTable = value.get_type() == sol::type::table;
            probe.speed_ = isTable ? value.as<sol::table>().get<float>("low") : 0.0f;
        }
    );
}
} // namespace IRScript

namespace {

class LuaColumnFieldTest : public testing::Test {
  protected:
    LuaColumnFieldTest() {
        m_lua.bindLuaDrivenEcs();
        IRScript::registerStandardBindings(m_lua);
        m_lua.registerTypeFromTraits<ColumnProbe>();
        m_lua.registerTypeFromTraits<IRComponents::C_Velocity3D>();
        m_lua.registerTypeFromTraits<IRComponents::C_LocalTransform>();
        m_lua.registerTypeFromTraits<IRComponents::C_TextStyle>();
        m_lua.registerTypeFromTraits<IRComponents::C_CollisionResponse>();
        m_lua.lua()["spawnProbes"] = [](int count) {
            for (int i = 0; i < count; ++i) {
                IREntity::createEntity(ColumnProbe{});
            }
        };
    }

    // Runs @p body once as a tick over @p component, listed under @p list,
    // and returns the message it raised, empty when it raised nothing.
    std::string tickError(
        const std::string &body,
        const std::string &list = "components",
        const std::string &component = "ColumnProbe"
    ) {
        const std::string other = list == "reads" ? "components = {}, " : "";
        const auto result = m_lua.lua().safe_script(
            "caught = 'no tick ran'\n"
            "return IRSystem.registerSystem({ name = 'Probe" +
                std::to_string(m_ticks++) + "', " + other + list + " = { IRComponent." + component +
                " }, tick = function(arch)\n"
                "    local C = arch." +
                component +
                "\n"
                "    local ok, message = pcall(function() " +
                body +
                " end)\n"
                "    caught = ok and '' or tostring(message)\n"
                "end })",
            sol::script_pass_on_error
        );
        if (!result.valid()) {
            return sol::error{result}.what();
        }
        m_system_manager.executeSystem(result.get<lua_Integer>());
        return m_lua.lua()["caught"].get<std::string>();
    }

    ColumnProbe &probe(IREntity::EntityId entity) {
        return IREntity::getComponent<ColumnProbe>(entity);
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    int m_ticks = 0;
};

TEST_F(LuaColumnFieldTest, EveryFieldTypeRoundTripsAndLeavesItsNeighboursAlone) {
    const auto first = IREntity::createEntity(ColumnProbe{});
    const auto second = IREntity::createEntity(ColumnProbe{.hits_ = 7, .speed_ = 1.5f});

    EXPECT_EQ(
        tickError(R"(
            seen = { C:getField(1, 'hits'), C:getField(1, 'speed'), C:getField(1, 'on'),
                     C:getField(1, 'wide'), C:getField(1, 'label') }
            C:setField(1, 'hits', C:getField(1, 'hits') + 1)
            C:setField(1, 'speed', -2.25)
            C:setField(1, 'on', true)
            C:setField(1, 'wide', 1e300)
            C:setField(1, 'label', 'moved')
            C:setField(1, 'small', 255)
            C:setField(1, 'pos', vec3.new(1, 2, 3))
        )"),
        ""
    );
    const sol::table seen = m_lua.lua()["seen"];
    EXPECT_EQ(seen.get<int>(1), 7);
    EXPECT_FLOAT_EQ(seen.get<float>(2), 1.5f);
    EXPECT_FALSE(seen.get<bool>(3));
    EXPECT_DOUBLE_EQ(seen.get<double>(4), 0.25);
    EXPECT_EQ(seen.get<std::string>(5), "start");

    EXPECT_EQ(probe(first), ColumnProbe{});
    EXPECT_EQ(
        probe(second),
        (ColumnProbe{
            .wide_ = 1e300,
            .on_ = true,
            .hits_ = 8,
            .speed_ = -2.25f,
            .pos_ = IRMath::vec3(1.0f, 2.0f, 3.0f),
            .label_ = "moved",
            .small_ = 255,
        })
    );
}

TEST_F(LuaColumnFieldTest, Int32FieldHoldsItsWholeRange) {
    const auto entity = IREntity::createEntity(ColumnProbe{});
    EXPECT_EQ(tickError("C:setField(0, 'hits', -2147483648) low = C:getField(0, 'hits')"), "");
    EXPECT_EQ(probe(entity).hits_, INT32_MIN);
    EXPECT_DOUBLE_EQ(m_lua.lua()["low"].get<double>(), -2147483648.0);
    EXPECT_EQ(tickError("C:setField(0, 'hits', 2147483647)"), "");
    EXPECT_EQ(probe(entity).hits_, INT32_MAX);
}

TEST_F(LuaColumnFieldTest, BadAccessRaisesAndLeavesTheRowUnchanged) {
    const ColumnProbe before{.on_ = true, .hits_ = 4, .speed_ = 2.0f, .label_ = "kept"};
    const auto entity = IREntity::createEntity(before);

    const std::vector<std::pair<std::string, std::string>> cases{
        {"C:getField(-1, 'speed')", "whole number in 0..0"},
        {"C:getField(1, 'speed')", "whole number in 0..0"},
        {"C:getField(1, 'label')", "whole number in 0..0"},
        {"C:getField(0.5, 'speed')", "whole number in 0..0"},
        {"C:getField(0/0, 'speed')", "whole number in 0..0"},
        {"C:getField(1/0, 'speed')", "whole number in 0..0"},
        {"C:getField('0', 'speed')", "whole number in 0..0"},
        {"C:getField(nil, 'speed')", "whole number in 0..0"},
        {"C:getField(0, 'missing')", "'missing' does not exist"},
        {"C:getField(0, nil)", "must be a string"},
        {"C:getField(0, 1)", "must be a string"},
        {"C:getField(0, 'doubled')", "is a method, not a field"},
        {"C:setField(-1, 'speed', 9)", "whole number in 0..0"},
        {"C:setField(1, 'speed', 9)", "whole number in 0..0"},
        {"C:setField(1, 'label', 'x')", "whole number in 0..0"},
        {"C:setField(0/0, 'speed', 9)", "whole number in 0..0"},
        {"C:setField(0, 'missing', 9)", "'missing' does not exist"},
        {"C:setField(0, 'speed', '9')", "'speed' takes a number"},
        {"C:setField(0, 'speed', nil)", "'speed' takes a number"},
        {"C:setField(0, 'speed')", "'speed' takes a number"},
        {"C:setField(0, 'speed', true)", "'speed' takes a number"},
        {"C:setField(0, 'hits', 1.5)", "'hits' takes a whole number"},
        {"C:setField(0, 'hits', 0/0)", "'hits' takes a whole number"},
        {"C:setField(0, 'hits', 2147483648)", "'hits' takes a whole number"},
        {"C:setField(0, 'hits', -2147483649)", "'hits' takes a whole number"},
        {"C:setField(0, 'hits', '1')", "'hits' takes a whole number"},
        {"C:setField(0, 'on', 0)", "'on' takes a boolean"},
        {"C:setField(0, 'on', nil)", "'on' takes a boolean"},
        {"C:setField(0, 'pos', 3)", "'pos' cannot hold the number 3"},
        {"C:setField(0, 'pos', nil)", "'pos' cannot hold a nil"},
        {"C:setField(0, 'pos', vec2.new(1, 1))", "'pos' cannot hold a userdata"},
        {"C:setField(0, 'label', {})", "'label' cannot hold a table"},
        {"C:setField(0, 'label', nil)", "'label' cannot hold a nil"},
        {"C:setField(0, 'label', 5)", "'label' cannot hold the number 5"},
        {"C:setField(0, 'wide', nil)", "'wide' cannot hold a nil"},
        {"C:setField(0, 'wide', '5')", "'wide' cannot hold a string"},
        {"C:setField(0, 'wide', true)", "'wide' cannot hold a boolean"},
        {"C:setField(0, 'small', 1.5)", "'small' cannot hold the number 1.5"},
        {"C:setField(0, 'small', 256)", "'small' cannot hold the number 256"},
        {"C:setField(0, 'small', nil)", "'small' cannot hold a nil"},
        {"C:setField(0, 'tint', nil)", "'tint' takes a userdata, got a nil"},
        {"C:setField(0, 'tint', 3)", "'tint' takes a userdata, got a number"},
        {"C:setField(0, 'half', 'x')", "'half' takes a number, got a string"},
        {"C:setField(0, 'half', nil)", "'half' takes a number, got a nil"},
        {"C:setField(0, 'half')", "'half' takes a number, got a nil"},
        {"C:setField(0, 'span', nil)", "'span' takes a table, got a nil"},
        {"C:setField(0, 'span', 3)", "'span' takes a table, got a number"},
        {"C:setField(0, 'doubled', 3)", "is a method, not a field"},
    };
    for (const auto &[body, expected] : cases) {
        SCOPED_TRACE(body);
        const std::string error = tickError(body);
        EXPECT_NE(error, "");
        EXPECT_NE(error.find(expected), std::string::npos) << error;
        EXPECT_EQ(probe(entity), before);
    }
}

TEST_F(LuaColumnFieldTest, ACompiledLoopStillRefusesABadAccess) {
    constexpr int kRows = 400;
    std::vector<IREntity::EntityId> entities;
    for (int i = 0; i < kRows; ++i) {
        entities.push_back(IREntity::createEntity(ColumnProbe{}));
    }
    ASSERT_TRUE(m_lua.lua().safe_script("assert(jit.status())").valid());

    const std::string badValue =
        tickError("for i = 0, 399 do C:setField(i, 'hits', i == 390 and 0.5 or i) end");
    EXPECT_NE(badValue.find("'hits' takes a whole number"), std::string::npos) << badValue;
    EXPECT_EQ(probe(entities[389]).hits_, 389);
    EXPECT_EQ(probe(entities[390]).hits_, 0);
    EXPECT_EQ(probe(entities[391]).hits_, 0);

    const std::string badRow =
        tickError("sum = 0 for i = 0, 400 do sum = sum + C:getField(i, 'hits') end");
    EXPECT_NE(badRow.find("whole number in 0..399"), std::string::npos) << badRow;
    EXPECT_EQ(m_lua.lua()["sum"].get<int>(), 389 * 390 / 2);
}

TEST_F(LuaColumnFieldTest, AReadsColumnReadsAndRefusesEveryWrite) {
    const ColumnProbe before{.hits_ = 4, .speed_ = 2.0f, .label_ = "kept"};
    const auto entity = IREntity::createEntity(before);

    EXPECT_EQ(tickError("got = C:getField(0, 'hits')", "reads"), "");
    EXPECT_EQ(m_lua.lua()["got"].get<int>(), 4);
    for (const char *body :
         {"C:setField(0, 'hits', 5)",
          "C:setField(0, 'label', 'x')",
          "C:setField(0, 'pos', vec3.new(1, 1, 1))"}) {
        const std::string error = tickError(body, "reads");
        EXPECT_NE(error.find("'reads'"), std::string::npos) << body << ": " << error;
        EXPECT_EQ(probe(entity), before) << body;
    }
}

TEST_F(LuaColumnFieldTest, AWriteAfterRowsWereAddedMidTickReachesTheColumn) {
    std::vector<IREntity::EntityId> entities;
    for (int i = 0; i < 4; ++i) {
        entities.push_back(IREntity::createEntity(ColumnProbe{}));
    }
    EXPECT_EQ(
        tickError(R"(
            C:setField(0, 'hits', 1)
            spawnProbes(1000)
            for i = 0, 3 do C:setField(i, 'hits', 10 + i) end
            sum = 0
            for i = 0, 3 do sum = sum + C:getField(i, 'hits') end
        )"),
        ""
    );
    EXPECT_EQ(m_lua.lua()["sum"].get<int>(), 46);
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(probe(entities[i]).hits_, 10 + i) << "row " << i;
    }
}

TEST_F(LuaColumnFieldTest, ARowMovedAwayMidTickIsOutOfRange) {
    const auto stays = IREntity::createEntity(ColumnProbe{.hits_ = 1});
    const auto moves = IREntity::createEntity(ColumnProbe{.hits_ = 2});
    m_lua.lua()["moveAway"] = [moves] {
        IREntity::setComponent(moves, IRComponents::C_Velocity3D{});
    };
    m_lua.lua()["row"] = 1;
    const std::string error =
        tickError("moveAway() before = arch.length C:setField(row, 'hits', 9)");
    EXPECT_NE(error.find("whole number in 0..0"), std::string::npos) << error;
    EXPECT_EQ(m_lua.lua()["before"].get<int>(), 2);
    EXPECT_EQ(probe(stays).hits_, 1);
    EXPECT_EQ(probe(moves).hits_, 2);
}

TEST_F(LuaColumnFieldTest, EveryMethodOfAViewKeptPastItsTickRaises) {
    const auto entity = IREntity::createEntity(ColumnProbe{});
    ASSERT_EQ(tickError("kept = C"), "");
    const std::string failing = tickError("failed = C error('stop')");
    ASSERT_NE(failing.find("stop"), std::string::npos) << failing;

    for (const std::string view : {"kept", "failed"}) {
        for (const std::string call :
             {":getField(0, 'hits')",
              ":setField(0, 'hits', 1)",
              ":at(0)",
              ":setAt(0, ColumnProbe.new())",
              ":getElem(0, 'hits', 0)",
              ":setElem(0, 'hits', 0, 1)",
              ":length()"}) {
            // From plain Lua, and from inside a later tick of another system.
            const auto result =
                m_lua.lua().safe_script("return " + view + call, sol::script_pass_on_error);
            ASSERT_FALSE(result.valid()) << view << call;
            const std::string error = sol::error{result}.what();
            EXPECT_NE(error.find("only during the tick"), std::string::npos) << error;
            EXPECT_NE(tickError(view + call).find("only during the tick"), std::string::npos)
                << view << call;
        }
    }
    EXPECT_EQ(probe(entity), ColumnProbe{});
}

TEST_F(LuaColumnFieldTest, TheOtherMethodsKeepTheirBehaviour) {
    const auto entity = IREntity::createEntity(ColumnProbe{.hits_ = 3});
    EXPECT_EQ(
        tickError(R"(
            rows = C:length()
            C:at(0).speed = 4
            local row = ColumnProbe.new()
            row.hits = C:at(0).hits + C:at(0).speed
            C:setAt(0, row)
        )"),
        ""
    );
    EXPECT_EQ(m_lua.lua()["rows"].get<int>(), 1);
    EXPECT_EQ(probe(entity), ColumnProbe{.hits_ = 7});
}

TEST_F(LuaColumnFieldTest, AVectorFieldIsACopy) {
    const auto entity = IREntity::createEntity(ColumnProbe{.pos_ = {1.0f, 2.0f, 3.0f}});
    EXPECT_EQ(
        tickError(R"(
            local old = C:getField(0, 'pos')
            C:setField(0, 'pos', vec3.new(4, 5, 6))
            oldX = old.x
            old.x = 70
            newX = C:getField(0, 'pos').x
        )"),
        ""
    );
    EXPECT_FLOAT_EQ(m_lua.lua()["oldX"].get<float>(), 1.0f);
    EXPECT_FLOAT_EQ(m_lua.lua()["newX"].get<float>(), 4.0f);
    EXPECT_EQ(probe(entity).pos_, IRMath::vec3(4.0f, 5.0f, 6.0f));

    EXPECT_EQ(
        tickError(
            R"(
            local pos = C:getField(0, 'pos')
            for _ = 1, 4 do collectgarbage() end
            sum = pos.x + pos.y + pos.z
        )",
            "reads"
        ),
        ""
    );
    EXPECT_FLOAT_EQ(m_lua.lua()["sum"].get<float>(), 15.0f);
}

TEST_F(LuaColumnFieldTest, APropertyThatReturnsAReferenceIsReadAsACopy) {
    const auto entity = IREntity::createEntity(ColumnProbe{.trail_ = {5, 6, 7}});
    for (const char *list : {"components", "reads"}) {
        SCOPED_TRACE(list);
        EXPECT_EQ(
            tickError(
                R"(
                local trail = C:getField(0, 'trail')
                for _ = 1, 4 do collectgarbage() end
                sum = trail[1] + trail[2] + trail[3]
                trail[1] = 100
            )",
                list
            ),
            ""
        );
        EXPECT_EQ(m_lua.lua()["sum"].get<int>(), 18);
        EXPECT_EQ(probe(entity).trail_, (std::vector<int>{5, 6, 7}));
    }
}

TEST_F(LuaColumnFieldTest, VelocityReadsAndWritesAsATable) {
    const auto entity =
        IREntity::createEntity(IRComponents::C_Velocity3D(IRMath::vec3(1.0f, 2.0f, 3.0f)));
    const auto result = m_lua.lua().safe_script(
        R"(
        return IRSystem.registerSystem({
            name = 'VelocityField', components = { IRComponent.C_Velocity3D },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    local v = arch.C_Velocity3D:getField(i, 'velocity')
                    arch.C_Velocity3D:setField(i, 'velocity', vec3.new(v.x + 1, v.y, v.z * 2))
                end
            end,
        })
    )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    m_system_manager.executeSystem(result.get<lua_Integer>());
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_Velocity3D>(entity).velocity_,
        IRMath::vec3(2.0f, 2.0f, 6.0f)
    );
}

TEST_F(LuaColumnFieldTest, AVectorPropertyRefusesAValueThatIsNotAVector) {
    using IRComponents::C_LocalTransform;
    using IRComponents::C_Velocity3D;
    const C_LocalTransform before{
        IRMath::vec3(1.0f, 2.0f, 3.0f),
        IRMath::vec4(1.0f, 0.0f, 0.0f, 0.0f),
        IRMath::vec3(2.0f)
    };
    const IRMath::vec3 velocity{4.0f, 5.0f, 6.0f};
    const auto entity = IREntity::createEntity(before, C_Velocity3D(velocity));

    const std::vector<std::pair<std::string, std::string>> fields{
        {"C_LocalTransform", "translation"},
        {"C_LocalTransform", "scale"},
        {"C_LocalTransform", "rotation"},
        {"C_Velocity3D", "velocity"},
    };
    for (const auto &[component, field] : fields) {
        for (const std::string value :
             {"nil", "7", "'up'", "true", "vec2.new(1, 1)", "ivec3.new(1, 1, 1)"}) {
            const std::string body = "C:setField(0, '" + field + "', " + value + ")";
            SCOPED_TRACE(component + " " + body);
            const std::string error = tickError(body, "components", component);
            EXPECT_NE(error.find("'" + field + "' must be an IRMath vec"), std::string::npos)
                << error;
            const auto &transform = IREntity::getComponent<C_LocalTransform>(entity);
            EXPECT_EQ(transform.translation_, before.translation_);
            EXPECT_EQ(transform.scale_, before.scale_);
            EXPECT_EQ(transform.rotation_, before.rotation_);
            EXPECT_EQ(IREntity::getComponent<C_Velocity3D>(entity).velocity_, velocity);
        }
    }

    EXPECT_EQ(
        tickError(
            R"(
            C:setField(0, 'translation', { x = 7, y = 8, z = 9 })
            C:setField(0, 'scale', vec3.new(3, 4, 5))
            C:setField(0, 'rotation', { 0, 1, 0, 0 })
        )",
            "components",
            "C_LocalTransform"
        ),
        ""
    );
    const auto &after = IREntity::getComponent<C_LocalTransform>(entity);
    EXPECT_EQ(after.translation_, IRMath::vec3(7.0f, 8.0f, 9.0f));
    EXPECT_EQ(after.scale_, IRMath::vec3(3.0f, 4.0f, 5.0f));
    EXPECT_EQ(after.rotation_, IRMath::vec4(0.0f, 1.0f, 0.0f, 0.0f));
}

TEST_F(LuaColumnFieldTest, OnlyAnOptionalPropertyTakesNil) {
    const auto entity = IREntity::createEntity(ColumnProbe{});
    // Unset, set, then cleared after the view has seen it hold a number.
    EXPECT_EQ(tickError("C:setField(0, 'first', nil)"), "");
    EXPECT_EQ(tickError("C:setField(0, 'first', 7) got = C:getField(0, 'first')"), "");
    EXPECT_EQ(m_lua.lua()["got"].get<int>(), 7);
    EXPECT_EQ(probe(entity).trail_, std::vector<int>{7});
    EXPECT_EQ(tickError("C:setField(0, 'first', nil) got = C:getField(0, 'first')"), "");
    EXPECT_FALSE(m_lua.lua()["got"].valid());
    EXPECT_TRUE(probe(entity).trail_.empty());
}

TEST_F(LuaColumnFieldTest, AnEngineNumberPropertyRefusesAValueItCannotHold) {
    using IRComponents::C_CollisionResponse;
    using IRComponents::C_TextStyle;
    C_TextStyle style;
    style.voxel_.voxelSize_ = 3;
    style.voxel_.depth_ = 2;
    C_CollisionResponse response;
    response.restSpeed_ = 1.5f;
    const auto entity = IREntity::createEntity(style, response);

    const std::vector<std::pair<std::string, std::string>> writes{
        {"C_TextStyle", "C:setField(0, 'voxelSize', nil)"},
        {"C_TextStyle", "C:setField(0, 'voxelSize', 1.5)"},
        {"C_TextStyle", "C:setField(0, 'voxelDepth', nil)"},
        {"C_TextStyle", "C:setField(0, 'voxelDepth', 1.5)"},
        {"C_CollisionResponse", "C:setField(0, 'restSpeed', nil)"},
    };
    for (const auto &[component, body] : writes) {
        SCOPED_TRACE(component + " " + body);
        EXPECT_NE(tickError(body, "components", component), "");
        const auto &voxel = IREntity::getComponent<C_TextStyle>(entity).voxel_;
        EXPECT_EQ(voxel.voxelSize_, 3);
        EXPECT_EQ(voxel.depth_, 2);
        EXPECT_FLOAT_EQ(IREntity::getComponent<C_CollisionResponse>(entity).restSpeed_, 1.5f);
    }
}

TEST_F(LuaColumnFieldTest, APropertyWriteThroughARowKeepsItsDefault) {
    using IRComponents::C_LocalTransform;
    const auto entity = IREntity::createEntity(C_LocalTransform(IRMath::vec3(1.0f, 2.0f, 3.0f)));
    EXPECT_EQ(tickError("C:at(0).translation = nil", "components", "C_LocalTransform"), "");
    EXPECT_EQ(IREntity::getComponent<C_LocalTransform>(entity).translation_, IRMath::vec3(0.0f));
}

TEST_F(LuaColumnFieldTest, VelocityRefusesABadValueThroughARowToo) {
    using IRComponents::C_Velocity3D;
    const IRMath::vec3 velocity{4.0f, 5.0f, 6.0f};
    const auto entity = IREntity::createEntity(C_Velocity3D(velocity));
    for (const std::string value : {"nil", "7"}) {
        const std::string error =
            tickError("C:at(0).velocity = " + value, "components", "C_Velocity3D");
        EXPECT_NE(error.find("C_Velocity3D.velocity must be"), std::string::npos) << error;
        EXPECT_EQ(IREntity::getComponent<C_Velocity3D>(entity).velocity_, velocity);
    }
}

TEST_F(LuaColumnFieldTest, ScriptsCannotReachTheFfiOrAViewsState) {
    IREntity::createEntity(ColumnProbe{});
    EXPECT_EQ(
        tickError(R"(
            assert(not pcall(require, 'ffi'), 'require("ffi") worked')
            assert(package.loaded.ffi == nil and rawget(_G, 'ffi') == nil, 'ffi is reachable')
            assert(next(C) == nil, 'the view exposes its state')
            assert(getmetatable(C) == false, 'the view exposes its metatable')
        )"),
        ""
    );
}

} // namespace
