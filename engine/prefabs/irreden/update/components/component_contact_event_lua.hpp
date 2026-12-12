#ifndef COMPONENT_CONTACT_EVENT_LUA_H
#define COMPONENT_CONTACT_EVENT_LUA_H

#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/script/lua_script.hpp>

namespace IRScript {
template <> inline constexpr bool kHasLuaBinding<IRComponents::C_ContactEvent> = true;

template <> inline void bindLuaType<IRComponents::C_ContactEvent>(LuaScript &luaScript) {
    using IRComponents::C_ContactEvent;
    // `C_ContactEvent.new()` and `C_ContactEvent.new(bornTouching)`.
    sol::usertype<C_ContactEvent> type =
        luaScript.registerType<C_ContactEvent, C_ContactEvent(), C_ContactEvent(bool)>(
            "C_ContactEvent"
        );
    type["other"] = sol::readonly(&C_ContactEvent::otherEntity_);
    type["time"] = sol::readonly(&C_ContactEvent::time_);
    type["entered"] = sol::readonly(&C_ContactEvent::entered_);
    type["touching"] = sol::readonly(&C_ContactEvent::touching_);
    type["first"] = sol::readonly(&C_ContactEvent::first_);
    type["count"] = sol::readonly(&C_ContactEvent::count_);
}
} // namespace IRScript

#endif /* COMPONENT_CONTACT_EVENT_LUA_H */
