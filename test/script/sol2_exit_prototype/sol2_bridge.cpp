#include "script/sol2_exit_prototype/hierarchy_bindings.hpp"

#include <irreden/script/ir_script_types.hpp>

#include <sol/sol.hpp>

namespace IRTest::Sol2ExitPrototype {

bool readSol2LuaEntity(lua_State *state, int index, IREntity::EntityId &entity) {
    if (!sol::stack::check<IRScript::LuaEntity>(state, index, sol::no_panic)) {
        return false;
    }
    entity = sol::stack::get<IRScript::LuaEntity &>(state, index).entity;
    return true;
}

} // namespace IRTest::Sol2ExitPrototype
