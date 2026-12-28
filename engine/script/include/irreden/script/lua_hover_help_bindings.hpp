#ifndef LUA_HOVER_HELP_BINDINGS_H
#define LUA_HOVER_HELP_BINDINGS_H

#include <irreden/ir_entity.hpp>
#include <irreden/render/hover_help_state.hpp>
#include <irreden/script/lua_hierarchy_bindings.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

#include <string>

namespace IRScript::detail {

inline void bindHoverHelp(LuaScript &script) {
    sol::state &lua = script.lua();
    if (!lua["IRGui"].valid()) {
        lua["IRGui"] = lua.create_table();
    }
    sol::table gui = lua["IRGui"];
    gui["setHelp"] = [](sol::object entityArg, std::string text) {
        const auto entity = requireEntityId(entityArg, "setHelp", "entity", "IRGui");
        if (!IREntity::entityExists(entity)) {
            throw sol::error{"IRGui.setHelp: unknown entity id"};
        }
        IRPrefab::HoverHelp::set(entity, text);
    };
    gui["setSceneHelp"] = [](std::string text) { IRPrefab::HoverHelp::setSceneDefault(text); };
}

} // namespace IRScript::detail

#endif /* LUA_HOVER_HELP_BINDINGS_H */
