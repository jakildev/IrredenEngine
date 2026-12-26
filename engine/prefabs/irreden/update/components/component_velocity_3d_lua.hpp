#ifndef COMPONENT_VELOCITY_3D_LUA_H
#define COMPONENT_VELOCITY_3D_LUA_H

#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/lua_script.hpp>

namespace IRScript {
template <> inline constexpr bool kHasLuaBinding<IRComponents::C_Velocity3D> = true;

template <> inline void bindLuaType<IRComponents::C_Velocity3D>(LuaScript &luaScript) {
    using IRComponents::C_Velocity3D;
    sol::usertype<C_Velocity3D> type = luaScript.registerType<
        C_Velocity3D,
        C_Velocity3D(float, float, float),
        C_Velocity3D(IRMath::vec3),
        C_Velocity3D()>("C_Velocity3D");
    type["velocity"] = sol::property(
        [](C_Velocity3D &obj, sol::this_state ts) {
            return sol::state_view{ts}.create_table_with(
                "x",
                obj.velocity_.x,
                "y",
                obj.velocity_.y,
                "z",
                obj.velocity_.z
            );
        },
        [](C_Velocity3D &obj, sol::object value) {
            obj.velocity_ = IRScript::requireVec3(value, "C_Velocity3D.velocity");
        }
    );
}
} // namespace IRScript

#endif /* COMPONENT_VELOCITY_3D_LUA_H */
