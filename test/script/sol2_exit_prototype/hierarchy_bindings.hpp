#ifndef SOL2_EXIT_PROTOTYPE_HIERARCHY_BINDINGS_H
#define SOL2_EXIT_PROTOTYPE_HIERARCHY_BINDINGS_H

#include <irreden/entity/ir_entity_types.hpp>

struct lua_State;

namespace IRTest::Sol2ExitPrototype {

// The table the prototype verbs are bound on. The production verbs stay on
// `IREntity`, bound by sol2 in the same Lua state.
inline constexpr const char *kPrototypeTable = "IRProtoEntity";

// The seven verbs of `IRScript::detail::bindEntityHierarchy`, written on the
// owned layer: `setParent`, `clearParent`, `getParent`, `forEachChild`,
// `destroyTree`, `deferredDestroyTree`, `detachChildren`. Creates the global
// table `kPrototypeTable` when it is absent and raises `OwnedLua::Error` when
// that global holds anything but a table.
void bindEntityHierarchy(lua_State *state);

// True, with the id in @p entity, when the value at @p index is a `LuaEntity`
// that sol2 registered. The definition is the one prototype source that
// includes sol2.
bool readSol2LuaEntity(lua_State *state, int index, IREntity::EntityId &entity);

} // namespace IRTest::Sol2ExitPrototype

#endif /* SOL2_EXIT_PROTOTYPE_HIERARCHY_BINDINGS_H */
