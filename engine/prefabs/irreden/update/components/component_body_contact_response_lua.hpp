#ifndef COMPONENT_BODY_CONTACT_RESPONSE_LUA_H
#define COMPONENT_BODY_CONTACT_RESPONSE_LUA_H

#include <irreden/script/lua_script.hpp>
#include <irreden/script/prefab_component_factory.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>

namespace IRScript {
template <> inline constexpr bool kHasLuaBinding<IRComponents::C_BodyContactResponse> = true;

template <> inline void bindLuaType<IRComponents::C_BodyContactResponse>(LuaScript &luaScript) {
    using IRComponents::C_BodyContactResponse;
    luaScript.registerType<C_BodyContactResponse, C_BodyContactResponse()>("C_BodyContactResponse");
    registerComponentFactoryFor<C_BodyContactResponse>(
        "C_BodyContactResponse",
        [](C_BodyContactResponse &, const sol::table &) {}
    );
}
} // namespace IRScript

#endif /* COMPONENT_BODY_CONTACT_RESPONSE_LUA_H */
