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
// binding (see LuaScript::registerType). `LuaTypedColumnView` covers
// Lua-defined components and goes directly through the schema-aware
// `IComponentDataLuaTyped` API for per-field access.

#define SOL_ALL_SAFETIES_ON 1
#include <sol/sol.hpp>

#include <irreden/entity/i_component_data.hpp>
#include <irreden/script/lua_component_data.hpp>

#include <functional>
#include <string>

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

struct LuaCppColumnAccessor {
    LuaColumnRowReader reader_;
    LuaColumnRowReader copyReader_;
    LuaColumnRowReplacer replacer_;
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
    /// the column, and `setAt` raises instead of writing.
    LuaCppColumnView(
        IREntity::IComponentData *data,
        const LuaCppColumnAccessor *accessor,
        int length,
        bool readOnly = false
    )
        : m_data{data}
        , m_accessor{accessor}
        , m_length{length}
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

  private:
    static sol::error elementAccessError(const std::string &method) {
        return sol::error{
            method + " on a C++ column: only a Lua-typed column has array elements in an EVAL "
                     "tick. Over a codegen'd component, pin the system with mode = \"codegen\""
        };
    }

    IREntity::IComponentData *m_data = nullptr;
    const LuaCppColumnAccessor *m_accessor = nullptr;
    int m_length = 0;
    bool m_readOnly = false;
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
