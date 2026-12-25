#ifndef LUA_ARCHETYPE_VIEW_H
#define LUA_ARCHETYPE_VIEW_H

// Column views passed to a Lua-defined system body via the per-archetype
// `archetype` table (see `LuaScript::registerSystem`). One per matched
// component per archetype tick; lifetimes are bounded by the body
// invocation. Do NOT cache across ticks — the underlying ArchetypeNode
// can have its column vectors moved or rebuilt by structural changes
// at the next pipeline boundary.
//
// `LuaCppColumnView` covers C++ components: it dispatches per-row read
// and replace through accessors registered alongside the type's Lua
// binding (see LuaScript::registerType). A tick body receives it wrapped
// by `LuaCppColumnViews`, which adds per-field access. `LuaTypedColumnView`
// covers Lua-defined components and goes directly through the schema-aware
// `IComponentDataLuaTyped` API for per-field access.

#define SOL_ALL_SAFETIES_ON 1
#include <sol/sol.hpp>

#include <irreden/entity/i_component_data.hpp>
#include <irreden/script/lua_component_data.hpp>

#include <cstddef>
#include <functional>
#include <string>
#include <tuple>
#include <unordered_map>

namespace IRScript {

// Per-row reader: given a row index, return the row's value as a
// sol::object. Captured at registerType<T> time — one pair per C++
// component type that has a Lua binding: `reader_` hands Lua a reference
// to the live row, so a usertype property write lands in place;
// `copyReader_` hands Lua a copy, so no usertype route reaches the row.
using LuaColumnRowReader =
    std::function<sol::object(sol::state_view, IREntity::IComponentData *, int)>;

// Per-row replacer: given a row index and a sol::object holding a value
// of the same userdata type, copy-assign the column's slot. Allows Lua
// to write back component values whose member fields aren't directly
// assignable from Lua (most existing `*_lua.hpp` bindings expose fields
// as getter lambdas, not sol::property pairs). Construct a new value
// from Lua and `setAt(i, value)` to overwrite.
using LuaColumnRowReplacer =
    std::function<void(sol::state_view, IREntity::IComponentData *, int, const sol::object &)>;

// A field type a Lua tick loads and stores through an FFI view of the column.
// Every other type is NONE and goes through the usertype property.
enum class LuaColumnScalar : int { NONE = 0, FLOAT, INT32, BOOL };

// One field bound as a member pointer.
struct LuaColumnField {
    LuaColumnScalar scalar_ = LuaColumnScalar::NONE;
    // Address of the field in the given row; empty for NONE.
    std::function<void *(IREntity::IComponentData *, int)> address_;
    // The field by value, so a usertype it holds never aliases the row.
    LuaColumnRowReader copy_;
    // Whether a Lua value converts to the field's type without loss. sol2's own
    // check on a member write is compiled out in a source file that includes
    // sol2 before `SOL_ALL_SAFETIES_ON` is defined.
    std::function<bool(const sol::object &)> holds_;
};

struct LuaColumnStorage {
    // Where the column keeps the pointer to its first row, which moves when
    // rows are added. Null for an empty column, and for a standard library
    // whose vector does not start with that pointer.
    void *firstRowSlot_ = nullptr;
    void *firstRow_ = nullptr;
    std::size_t stride_ = 0;
};

struct LuaCppColumnAccessor {
    LuaColumnRowReader reader_;
    LuaColumnRowReader copyReader_;
    LuaColumnRowReplacer replacer_;
    std::unordered_map<std::string, LuaColumnField> fields_;
    std::function<LuaColumnStorage(IREntity::IComponentData *)> storage_;
    // Whether the usertype binds the name at all, as a property or a method.
    std::function<bool(lua_State *, const std::string &)> hasMember_;
};

// View of one C++ component column inside an archetype tick. Holds a
// non-owning pointer to the column's `IComponentData*` plus a pointer
// to the per-component-type accessor pair stored in LuaScript. The
// accessor pointer remains valid because LuaScript's accessor map only
// grows; references to map elements are not invalidated by rehash.
class LuaCppColumnView {
  public:
    LuaCppColumnView() = default;
    /// `readOnly` marks a column the system declared under `reads`: `at`
    /// returns a copy of the row, so a property write on it never reaches
    /// the column, and `setAt` raises instead of writing. `liveRows` is the
    /// archetype's row count, which a tick that moves entities changes; it
    /// must outlive the view.
    LuaCppColumnView(
        IREntity::IComponentData *data,
        const LuaCppColumnAccessor *accessor,
        const int *liveRows,
        bool readOnly = false
    )
        : m_data{data}
        , m_accessor{accessor}
        , m_liveRows{liveRows}
        , m_length{*liveRows}
        , m_readOnly{readOnly} {}

    sol::object at(int row, sol::this_state ts) const {
        const LuaColumnRowReader &reader =
            m_readOnly ? m_accessor->copyReader_ : m_accessor->reader_;
        return reader(sol::state_view{ts}, m_data, row);
    }

    void setAt(int row, const sol::object &value, sol::this_state ts) const {
        if (m_readOnly) {
            throw sol::error{"setAt on a column the system listed under 'reads'"};
        }
        m_accessor->replacer_(sol::state_view{ts}, m_data, row, value);
    }

    // A struct column has no per-field storage to index, so both raise.
    lua_Number getElem(sol::variadic_args) const {
        throw elementAccessError("getElem");
    }

    void setElem(sol::variadic_args) const {
        throw elementAccessError("setElem");
    }

    int length() const {
        return m_length;
    }

    const int *liveRows() const {
        return m_liveRows;
    }

    bool readOnly() const {
        return m_readOnly;
    }

    // The checked half of `getField`: raises on a bad row or an unknown field,
    // and returns `{true, value}` for a field bound as a member pointer. A
    // field with another binding returns `{false, nil}`, for the caller to
    // read as a property.
    std::tuple<bool, sol::object>
    readField(const sol::object &row, const sol::object &name, sol::this_state ts) const;

    // The checked half of `setField`: also raises on a `reads` column and on a
    // value a field bound as a member pointer cannot hold. False leaves the
    // write to the caller, through the property.
    bool writeField(
        const sol::object &row,
        const sol::object &name,
        const sol::object &value,
        sol::this_state ts
    ) const;

    sol::object copyRow(int row, sol::this_state ts) const;

    void *firstRowSlot() const;

    // `{ stride, fields = { name = { scalar, offset } } }` in bytes, listing
    // the fields an FFI view can address.
    sol::table layout(sol::this_state ts) const;

  private:
    int requireRow(const char *method, const sol::object &row) const;
    // Null when `name` is bound, but not as a member pointer.
    const LuaColumnField *
    requireField(const char *method, const sol::object &name, sol::this_state ts) const;

    static sol::error elementAccessError(const std::string &method) {
        return sol::error{
            method + " on a C++ column: only a Lua-typed column has array elements in an EVAL "
                     "tick. Over a codegen'd component, pin the system with mode = \"codegen\""
        };
    }

    IREntity::IComponentData *m_data = nullptr;
    const LuaCppColumnAccessor *m_accessor = nullptr;
    const int *m_liveRows = nullptr;
    int m_length = 0;
    bool m_readOnly = false;
};

// Makes the Lua-side view a tick body receives for a C++ column: the methods
// of `LuaCppColumnView` plus `getField` / `setField`, which read and write a
// float, int32 or bool field in place through LuaJIT's FFI. A view works from
// `open` to `close`; every method raises after that.
class LuaCppColumnViews {
  public:
    LuaCppColumnViews() = default;
    explicit LuaCppColumnViews(sol::state_view lua);

    sol::table open(const LuaCppColumnView &column, IREntity::ComponentId componentId) const;
    void close(const sol::table &view) const;

    sol::protected_function getField_;
    sol::protected_function setField_;

  private:
    sol::protected_function m_open;
    sol::protected_function m_close;
};

// View of one Lua-defined component column inside an archetype tick.
// Per-field access is dispatched on the field name (linear scan;
// schemas typically have <10 fields).
class LuaTypedColumnView {
  public:
    LuaTypedColumnView() = default;
    LuaTypedColumnView(IComponentDataLuaTyped *data, int length, bool readOnly = false)
        : m_data{data}
        , m_length{length}
        , m_readOnly{readOnly} {}

    sol::object getField(int row, const std::string &fieldName, sol::this_state ts) const {
        const int fieldIdx = m_data->findFieldIndex(fieldName);
        if (fieldIdx < 0) {
            return sol::make_object(sol::state_view{ts}, sol::lua_nil);
        }
        return m_data->readFieldAt(row, fieldIdx, sol::state_view{ts});
    }

    void setField(int row, const std::string &fieldName, const sol::object &value) const {
        if (m_readOnly) {
            throw sol::error{"setField on a column the system listed under 'reads'"};
        }
        const int fieldIdx = m_data->findFieldIndex(fieldName);
        if (fieldIdx < 0) {
            return;
        }
        m_data->writeFieldAt(row, fieldIdx, value);
    }

    // Element @p element of an array field, 0-based like @p row. A scalar
    // int32 or float field has the one element 0. Raises on an unknown or
    // non-numeric field and on a row or element out of range.
    lua_Number getElem(int row, const std::string &fieldName, lua_Integer element) const {
        const int fieldIdx = requireElement("getElem", row, fieldName, element);
        return m_data->readElementAt(row, fieldIdx, static_cast<int>(element));
    }

    // Raises like `getElem`; a value the field cannot store leaves the element
    // unchanged, as `setField` does.
    void setElem(
        int row, const std::string &fieldName, lua_Integer element, const sol::object &value
    ) const {
        if (m_readOnly) {
            throw sol::error{"setElem on a column the system listed under 'reads'"};
        }
        const int fieldIdx = requireElement("setElem", row, fieldName, element);
        m_data->writeElementAt(row, fieldIdx, static_cast<int>(element), value);
    }

    sol::table getRow(int row, sol::this_state ts) const {
        return m_data->readRowAsTable(row, sol::state_view{ts});
    }

    void setRow(int row, const sol::table &values) const {
        if (m_readOnly) {
            throw sol::error{"setRow on a column the system listed under 'reads'"};
        }
        m_data->writeRowFromTable(row, values);
    }

    int length() const {
        return m_length;
    }

  private:
    int requireElement(
        const char *method, int row, const std::string &fieldName, lua_Integer element
    ) const {
        // Built on the failure paths only: this runs once per element access.
        const auto fail = [&](const std::string &reason) {
            throw sol::error{std::string{method} + ": field '" + fieldName + "' " + reason};
        };
        const int fieldIdx = m_data->findFieldIndex(fieldName);
        if (fieldIdx < 0) {
            fail("does not exist");
        }
        const LuaFieldSchema &field = m_data->schema()[fieldIdx];
        if (field.type_ != LuaFieldType::INT32 && field.type_ != LuaFieldType::FLOAT) {
            fail(std::string{"is a "} + toString(field.type_) + ", not an array");
        }
        if (row < 0 || row >= m_length) {
            fail("row " + std::to_string(row) + " is outside 0.." + std::to_string(m_length - 1));
        }
        if (element < 0 || element >= field.count_) {
            fail(
                "element " + std::to_string(element) + " is outside 0.." +
                std::to_string(field.count_ - 1)
            );
        }
        return fieldIdx;
    }

    IComponentDataLuaTyped *m_data = nullptr;
    int m_length = 0;
    bool m_readOnly = false;
};

} // namespace IRScript

#endif /* LUA_ARCHETYPE_VIEW_H */
