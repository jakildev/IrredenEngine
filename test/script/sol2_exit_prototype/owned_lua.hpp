#ifndef SOL2_EXIT_PROTOTYPE_OWNED_LUA_H
#define SOL2_EXIT_PROTOTYPE_OWNED_LUA_H

// A thin, engine-owned layer over the Lua C API, sized to the hierarchy
// bindings. Every read of a Lua value is checked and there is no unchecked
// form. The checks are compiled once, in owned_lua.cpp, and this header reads
// no configuration macro, so every includer gets the same behaviour.
//
// A failed check throws `Error`. A bound function never calls `lua_error`
// itself: it throws, and the call boundary turns the exception into a Lua
// error carrying `what()`.

#include <lua.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <new> // IWYU pragma: keep (placement new)
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace IRTest::OwnedLua {

class Error : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

// The body of a bound function: reads its arguments from the stack, pushes
// its results and returns their count. It may throw.
using Function = int (*)(lua_State *);

struct Method {
    const char *name_;
    lua_CFunction function_;
};

// The Lua type name of the value at @p index, "no value" past the top.
const char *typeNameAt(lua_State *state, int index);

// True for a table only. Userdata with an `__index` metamethod is not a table.
bool isTable(lua_State *state, int index);

// @p what names the value in the error text, for example
// "IREntity.setParent: child".
double requireNumber(lua_State *state, int index, const char *what);
void requireTable(lua_State *state, int index, const char *what);
// A function, or a value whose metatable has `__call`.
void requireCallable(lua_State *state, int index, const char *what);

// Room for @p extra more stack slots, or an `Error`.
void requireStack(lua_State *state, int extra);

// Raises when @p value has no exact Lua number: Lua 5.1 numbers are doubles.
void pushInteger(lua_State *state, std::uint64_t value);

// Pushes the global table named @p name, or raises when the global is
// anything else.
void pushGlobalTable(lua_State *state, const char *name);

// Calls the function under its @p argumentCount arguments on the stack top
// and pops them all. An error raised inside the call comes back as an `Error`
// whose text is @p context followed by the Lua message.
void callProtected(lua_State *state, int argumentCount, int resultCount, const char *context);

// The names given to `registerType` for the type registered as @p typeName,
// sorted. Empty when no such type is registered.
std::vector<std::string> memberNames(lua_State *state, const char *typeName);

namespace detail {

// Runs @p body and returns its result count, or -1 with `what()` on the stack
// top when it threw a `std::exception`.
int invokeGuarded(lua_State *state, Function body);

// @p index as a position counted from the stack bottom, which a later push
// does not move.
int absoluteIndex(lua_State *state, int index);

void setFunctionField(lua_State *state, int tableIndex, const char *name, lua_CFunction function);

// Pushes raw storage owned by the Lua state. Nothing collects it until one of
// the two calls below runs, so a constructor that throws leaves plain bytes.
void *pushStorage(lua_State *state, std::size_t size);
// The same for an object of the type under @p key; raises before allocating
// when that type is not registered.
void *pushObjectStorage(lua_State *state, const void *key, std::size_t size);
// Pops the storage on the stack top into `table[name]` as the state of
// @p function, with @p collect run when the function is collected.
// @p tableIndex is absolute.
void setClosureField(
    lua_State *state,
    int tableIndex,
    const char *name,
    lua_CFunction function,
    lua_CFunction collect
);
// Marks the storage on the stack top as an object of the type under @p key.
void adoptObject(lua_State *state, const void *key);

bool registerType(
    lua_State *state,
    const void *key,
    const char *typeName,
    const Method *methods,
    std::size_t methodCount,
    lua_CFunction collect
);
void *requireObject(lua_State *state, int index, const void *key, const char *what);

// `lua_error` unwinds the C stack, so nothing with a destructor may be alive
// in the frame that calls it. The guarded call has already returned here.
template <Function body> int boundary(lua_State *state) {
    const int resultCount = invokeGuarded(state, body);
    return resultCount < 0 ? lua_error(state) : resultCount;
}

template <typename Callable> int callStored(lua_State *state) {
    return (*static_cast<Callable *>(lua_touserdata(state, lua_upvalueindex(1))))(state);
}

template <typename T> int collect(lua_State *state) {
    static_cast<T *>(lua_touserdata(state, 1))->~T();
    return 0;
}

// One address per type for the whole program. A type is found by this
// address, never by the spelling of its name.
template <typename T> struct TypeKey {
    static inline const char kAddress = 0;
};

} // namespace detail

// `table[name] = body` for the table at @p tableIndex.
template <Function body> void setFunction(lua_State *state, int tableIndex, const char *name) {
    detail::setFunctionField(state, tableIndex, name, &detail::boundary<body>);
}

// The same for a callable with state. The callable lives in the Lua state and
// its destructor runs when the function is collected. Each closure carries its
// own collector, so two callable types never share one.
template <typename Callable>
void setClosure(lua_State *state, int tableIndex, const char *name, Callable callable) {
    const int table = detail::absoluteIndex(state, tableIndex);
    new (detail::pushStorage(state, sizeof(Callable))) Callable(std::move(callable));
    detail::setClosureField(
        state,
        table,
        name,
        &detail::boundary<&detail::callStored<Callable>>,
        &detail::collect<Callable>
    );
}

// A method row for `registerType`.
template <Function body> constexpr Method method(const char *name) {
    return Method{name, &detail::boundary<body>};
}

// Registers `T` under @p typeName with its methods. Returns false and changes
// nothing when `T` is already registered in this state.
template <typename T>
bool registerType(lua_State *state, const char *typeName, std::initializer_list<Method> methods) {
    return detail::registerType(
        state,
        &detail::TypeKey<T>::kAddress,
        typeName,
        methods.begin(),
        methods.size(),
        &detail::collect<T>
    );
}

// Pushes a new `T` owned by the Lua state. `T` must be registered.
template <typename T, typename... Arguments>
T &pushObject(lua_State *state, Arguments &&...arguments) {
    const void *key = &detail::TypeKey<T>::kAddress;
    T *object = new (detail::pushObjectStorage(state, key, sizeof(T)))
        T(std::forward<Arguments>(arguments)...);
    detail::adoptObject(state, key);
    return *object;
}

// The `T` at @p index. Raises for nil, for a value of another Lua type and
// for userdata of any other type, owned or not.
template <typename T> T &requireObject(lua_State *state, int index, const char *what) {
    return *static_cast<T *>(
        detail::requireObject(state, index, &detail::TypeKey<T>::kAddress, what)
    );
}

} // namespace IRTest::OwnedLua

#endif /* SOL2_EXIT_PROTOTYPE_OWNED_LUA_H */
