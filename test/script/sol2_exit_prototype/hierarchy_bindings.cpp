#include "script/sol2_exit_prototype/hierarchy_bindings.hpp"

#include "script/sol2_exit_prototype/owned_lua.hpp"

#include <irreden/ir_entity.hpp>

#include <string>
#include <vector>

namespace IRTest::Sol2ExitPrototype {

namespace {

using IREntity::EntityId;
using OwnedLua::Error;

Error entityArgumentError(const char *function, const char *param, const char *reason) {
    return Error{std::string{kPrototypeTable} + "." + function + ": " + param + reason};
}

// The id an entity argument names: an integer id or a `LuaEntity`, flag bits
// stripped. Raises on any other value; says nothing about liveness.
EntityId requireEntityId(lua_State *state, int index, const char *function, const char *param) {
    EntityId entity = IREntity::kNullEntity;
    if (readSol2LuaEntity(state, index, entity)) {
        return entity & IREntity::IR_ENTITY_ID_BITS;
    }
    if (lua_type(state, index) != LUA_TNUMBER) {
        throw entityArgumentError(function, param, " must be an entity id or LuaEntity");
    }
    constexpr double kLargestExactLuaInteger = 9007199254740991.0;
    const double number = lua_tonumber(state, index);
    if (!(number >= 0.0 && number <= kLargestExactLuaInteger)) {
        throw entityArgumentError(function, param, " must be an integer entity id");
    }
    entity = static_cast<EntityId>(number);
    if (static_cast<double>(entity) != number) {
        throw entityArgumentError(function, param, " must be an integer entity id");
    }
    return entity & IREntity::IR_ENTITY_ID_BITS;
}

EntityId requireLiveEntity(lua_State *state, int index, const char *function, const char *param) {
    const EntityId entity = requireEntityId(state, index, function, param);
    // A deferred create has a record but no archetype node until the flush.
    const IREntity::EntityRecord *record = IREntity::getEntityManager().findRecord(entity);
    if (record == nullptr || record->archetypeNode == nullptr) {
        throw entityArgumentError(function, param, " is not a live, placed entity");
    }
    return entity;
}

int setParent(lua_State *state) {
    auto &manager = IREntity::getEntityManager();
    const EntityId child = requireLiveEntity(state, 1, "setParent", "child");
    const EntityId parent = requireLiveEntity(state, 2, "setParent", "parent");
    if (child == parent || manager.isAncestor(child, parent)) {
        throw Error{
            std::string{kPrototypeTable} +
            ".setParent: parent is the child or one of its descendants (cycle)"
        };
    }
    manager.setRelation(IREntity::CHILD_OF, child, parent);
    return 0;
}

int clearParent(lua_State *state) {
    IREntity::getEntityManager().clearParent(requireLiveEntity(state, 1, "clearParent", "child"));
    return 0;
}

int getParent(lua_State *state) {
    const EntityId parent =
        IREntity::getEntityManager().getParent(requireLiveEntity(state, 1, "getParent", "entity"));
    if (parent == IREntity::kNullEntity) {
        OwnedLua::requireStack(state, 1);
        lua_pushnil(state);
    } else {
        OwnedLua::pushInteger(state, parent);
    }
    return 1;
}

int forEachChild(lua_State *state) {
    const std::vector<EntityId> children = IREntity::getEntityManager().getChildren(
        requireLiveEntity(state, 1, "forEachChild", "parent")
    );
    const std::string callback = std::string{kPrototypeTable} + ".forEachChild: fn";
    OwnedLua::requireCallable(state, 2, callback.c_str());
    const std::string context = std::string{kPrototypeTable} + ".forEachChild: callback error: ";
    for (EntityId child : children) {
        OwnedLua::requireStack(state, 2);
        lua_pushvalue(state, 2);
        OwnedLua::pushInteger(state, child);
        OwnedLua::callProtected(state, 1, 0, context.c_str());
    }
    return 0;
}

int destroyTree(lua_State *state) {
    IREntity::getEntityManager().destroyTree(requireLiveEntity(state, 1, "destroyTree", "root"));
    return 0;
}

int deferredDestroyTree(lua_State *state) {
    IREntity::getEntityManager().markTreeForDeletion(
        requireLiveEntity(state, 1, "deferredDestroyTree", "root")
    );
    return 0;
}

int detachChildren(lua_State *state) {
    IREntity::getEntityManager().detachChildren(
        requireLiveEntity(state, 1, "detachChildren", "parent")
    );
    return 0;
}

} // namespace

void bindEntityHierarchy(lua_State *state) {
    OwnedLua::requireStack(state, 2);
    lua_getglobal(state, kPrototypeTable);
    if (lua_type(state, -1) == LUA_TNIL) {
        lua_newtable(state);
        lua_setglobal(state, kPrototypeTable);
    }
    lua_pop(state, 1);
    OwnedLua::pushGlobalTable(state, kPrototypeTable);
    const int table = lua_gettop(state);

    OwnedLua::setFunction<&setParent>(state, table, "setParent");
    OwnedLua::setFunction<&clearParent>(state, table, "clearParent");
    OwnedLua::setFunction<&getParent>(state, table, "getParent");
    OwnedLua::setFunction<&forEachChild>(state, table, "forEachChild");
    OwnedLua::setFunction<&destroyTree>(state, table, "destroyTree");
    OwnedLua::setFunction<&deferredDestroyTree>(state, table, "deferredDestroyTree");
    OwnedLua::setFunction<&detachChildren>(state, table, "detachChildren");
    lua_pop(state, 1);
}

} // namespace IRTest::Sol2ExitPrototype
