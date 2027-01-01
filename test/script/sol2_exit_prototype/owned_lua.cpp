#include "script/sol2_exit_prototype/owned_lua.hpp"

#include <algorithm>

namespace IRTest::OwnedLua {

namespace {

// Registry slot of the `typeName -> metatable` table. The registry is shared
// with sol2, which keys its entries by string and by `luaL_ref` integer; a
// light userdata key collides with neither.
const char kTypeDirectoryKey = 0;

constexpr const char *kTypeNameField = "__name";

std::string describe(lua_State *state, int index) {
    return typeNameAt(state, index);
}

// Pushes the type directory, creating it on first use.
void pushTypeDirectory(lua_State *state) {
    lua_pushlightuserdata(state, const_cast<char *>(&kTypeDirectoryKey));
    lua_rawget(state, LUA_REGISTRYINDEX);
    if (lua_type(state, -1) == LUA_TTABLE) {
        return;
    }
    lua_pop(state, 1);
    lua_newtable(state);
    lua_pushlightuserdata(state, const_cast<char *>(&kTypeDirectoryKey));
    lua_pushvalue(state, -2);
    lua_rawset(state, LUA_REGISTRYINDEX);
}

// Pushes the metatable registered under @p key, or nil.
void pushTypeMetatable(lua_State *state, const void *key) {
    lua_pushlightuserdata(state, const_cast<void *>(key));
    lua_rawget(state, LUA_REGISTRYINDEX);
}

} // namespace

const char *typeNameAt(lua_State *state, int index) {
    return lua_typename(state, lua_type(state, index));
}

bool isTable(lua_State *state, int index) {
    return lua_type(state, index) == LUA_TTABLE;
}

double requireNumber(lua_State *state, int index, const char *what) {
    // `lua_isnumber` also accepts a numeric string; a bound function does not.
    if (lua_type(state, index) != LUA_TNUMBER) {
        throw Error{std::string{what} + " must be a number, received " + describe(state, index)};
    }
    return lua_tonumber(state, index);
}

void requireTable(lua_State *state, int index, const char *what) {
    if (!isTable(state, index)) {
        throw Error{std::string{what} + " must be a table, received " + describe(state, index)};
    }
}

void requireCallable(lua_State *state, int index, const char *what) {
    if (lua_type(state, index) == LUA_TFUNCTION) {
        return;
    }
    requireStack(state, 1);
    if (luaL_getmetafield(state, index, "__call") != 0) {
        lua_pop(state, 1);
        return;
    }
    throw Error{std::string{what} + " must be a function, received " + describe(state, index)};
}

void requireStack(lua_State *state, int extra) {
    if (lua_checkstack(state, extra) == 0) {
        throw Error{"Lua stack cannot grow by " + std::to_string(extra) + " slots"};
    }
}

void pushInteger(lua_State *state, std::uint64_t value) {
    const auto number = static_cast<lua_Number>(value);
    constexpr lua_Number kFirstInexactInteger = 9007199254740992.0;
    if (number >= kFirstInexactInteger) {
        throw Error{"integer " + std::to_string(value) + " has no exact Lua number"};
    }
    requireStack(state, 1);
    lua_pushnumber(state, number);
}

void pushGlobalTable(lua_State *state, const char *name) {
    requireStack(state, 1);
    lua_getglobal(state, name);
    if (!isTable(state, -1)) {
        const std::string received = describe(state, -1);
        lua_pop(state, 1);
        throw Error{std::string{"global "} + name + " must be a table, received " + received};
    }
}

void callProtected(lua_State *state, int argumentCount, int resultCount, const char *context) {
    if (lua_pcall(state, argumentCount, resultCount, 0) == 0) {
        return;
    }
    std::size_t length = 0;
    const char *text = lua_tolstring(state, -1, &length);
    std::string message = context;
    if (text != nullptr) {
        message.append(text, length);
    } else {
        message += "(error value is a " + describe(state, -1) + ")";
    }
    lua_pop(state, 1);
    throw Error{message};
}

std::vector<std::string> memberNames(lua_State *state, const char *typeName) {
    std::vector<std::string> names;
    const int top = lua_gettop(state);
    requireStack(state, 5);
    pushTypeDirectory(state);
    lua_getfield(state, -1, typeName);
    if (isTable(state, -1)) {
        lua_getfield(state, -1, "__index");
        lua_pushnil(state);
        while (lua_next(state, -2) != 0) {
            names.emplace_back(lua_tostring(state, -2));
            lua_pop(state, 1);
        }
    }
    lua_settop(state, top);
    std::sort(names.begin(), names.end());
    return names;
}

namespace detail {

int absoluteIndex(lua_State *state, int index) {
    return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(state) + index + 1;
}

// No `catch (...)`: LuaJIT is built to unwind with the platform unwinder, so a
// Lua error raised under @p body travels as a foreign exception and a
// catch-all would take it and lose its message.
int invokeGuarded(lua_State *state, Function body) {
    try {
        return body(state);
    } catch (const std::exception &error) {
        lua_pushstring(state, error.what());
    }
    return -1;
}

void setFunctionField(lua_State *state, int tableIndex, const char *name, lua_CFunction function) {
    const int table = absoluteIndex(state, tableIndex);
    requireTable(state, table, name);
    requireStack(state, 1);
    lua_pushcfunction(state, function);
    lua_setfield(state, table, name);
}

void *pushStorage(lua_State *state, std::size_t size) {
    requireStack(state, 1);
    return lua_newuserdata(state, size);
}

void setClosureField(
    lua_State *state,
    int tableIndex,
    const char *name,
    lua_CFunction function,
    lua_CFunction collect
) {
    requireTable(state, tableIndex, name);
    requireStack(state, 2);
    lua_createtable(state, 0, 1);
    lua_pushcfunction(state, collect);
    lua_setfield(state, -2, "__gc");
    lua_setmetatable(state, -2);
    lua_pushcclosure(state, function, 1);
    lua_setfield(state, tableIndex, name);
}

void *pushObjectStorage(lua_State *state, const void *key, std::size_t size) {
    requireStack(state, 2);
    pushTypeMetatable(state, key);
    const bool registered = isTable(state, -1);
    lua_pop(state, 1);
    if (!registered) {
        throw Error{"object of a type that is not registered in this Lua state"};
    }
    return lua_newuserdata(state, size);
}

void adoptObject(lua_State *state, const void *key) {
    pushTypeMetatable(state, key);
    lua_setmetatable(state, -2);
}

bool registerType(
    lua_State *state,
    const void *key,
    const char *typeName,
    const Method *methods,
    std::size_t methodCount,
    lua_CFunction collect
) {
    const int top = lua_gettop(state);
    requireStack(state, 5);
    pushTypeMetatable(state, key);
    const bool registered = isTable(state, -1);
    lua_settop(state, top);
    if (registered) {
        return false;
    }

    lua_createtable(state, 0, 3);
    lua_pushstring(state, typeName);
    lua_setfield(state, -2, kTypeNameField);
    lua_pushcfunction(state, collect);
    lua_setfield(state, -2, "__gc");
    lua_createtable(state, 0, static_cast<int>(methodCount));
    for (std::size_t i = 0; i < methodCount; ++i) {
        lua_pushcfunction(state, methods[i].function_);
        lua_setfield(state, -2, methods[i].name_);
    }
    lua_setfield(state, -2, "__index");

    lua_pushlightuserdata(state, const_cast<void *>(key));
    lua_pushvalue(state, -2);
    lua_rawset(state, LUA_REGISTRYINDEX);

    pushTypeDirectory(state);
    lua_pushvalue(state, -2);
    lua_setfield(state, -2, typeName);
    lua_settop(state, top);
    return true;
}

void *requireObject(lua_State *state, int index, const void *key, const char *what) {
    const int top = lua_gettop(state);
    requireStack(state, 3);
    pushTypeMetatable(state, key);
    if (!isTable(state, -1)) {
        lua_settop(state, top);
        throw Error{std::string{what} + " names a type that is not registered in this Lua state"};
    }
    lua_getfield(state, -1, kTypeNameField);
    const std::string expected = lua_tostring(state, -1);
    lua_pop(state, 1);

    std::string received;
    if (lua_type(state, index) != LUA_TUSERDATA) {
        received = describe(state, index);
    } else if (lua_getmetatable(state, index) == 0 || lua_rawequal(state, -1, -2) == 0) {
        received = "userdata of another type";
    }
    lua_settop(state, top);
    if (!received.empty()) {
        throw Error{std::string{what} + " must be " + expected + " userdata, received " + received};
    }
    return lua_touserdata(state, index);
}

} // namespace detail

} // namespace IRTest::OwnedLua
