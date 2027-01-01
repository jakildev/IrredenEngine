// The sol2 side of the compile-time comparison: the production hierarchy
// binding compiled as one source file, as hierarchy_bindings.cpp is for the
// owned layer.

#include "script/sol2_exit_prototype/sol2_twin.hpp"

#include <irreden/script/lua_hierarchy_bindings.hpp>

namespace IRTest::Sol2ExitPrototype {

void bindSol2Twin(IRScript::LuaScript &script) {
    IRScript::detail::bindEntityHierarchy(script);
}

} // namespace IRTest::Sol2ExitPrototype
