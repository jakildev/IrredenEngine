#ifndef LUA_COMPONENT_DATA_H
#define LUA_COMPONENT_DATA_H

// Native-SoA storage for Lua-defined components.
//
// Each Lua-registered component owns N typed columns — one per declared
// field. Reading or writing a field is a typed vector index into the
// matching column, never a sol::table lookup. The schema (field name +
// type) is captured at IRComponent.register time and immutable; per Q4
// of the Lua-driven ECS design (docs/design/lua-driven-ecs.md), schema
// hot-reload is out of scope for v1.
//
// Lives in the script layer because sol::function and sol::table are
// first-class storable types. The base IComponentData interface (entity
// layer) is C++-only; entity sees IComponentDataLuaTyped only via the
// virtual interface, so the layering stays one-way (script → entity).

#define SOL_ALL_SAFETIES_ON 1
#include <sol/sol.hpp>

#include <irreden/entity/i_component_data.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/script/ir_script_utils.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace IRScript {

// Native-storage tag for one Lua-registered field. SoA columns are
// dispatched on this enum: each field has exactly one column type. Q1 of
// the Lua-driven ECS design intentionally has no implicit fallback — a
// field whose default value cannot be classified raises an error at
// IRComponent.register time, before any storage is allocated.
enum class LuaFieldType : std::uint8_t {
    INT32,
    FLOAT,
    BOOL,
    STRING,
    FUNCTION, // sol::function — per-entity callbacks (onDeath, behavior)
    TABLE,    // explicit opt-in only; pays per-access sol::table cost
    VEC3,     // IRMath::vec3 — packed 3-float field (G1a, docs/design/lua-driven-ecs.md)
    IVEC3,    // IRMath::ivec3 — packed 3-int field
    VEC4,     // IRMath::vec4 — packed 4-float field; also the quat/quaternion tag alias
};

inline const char *toString(LuaFieldType t) {
    switch (t) {
    case LuaFieldType::INT32:
        return "int32";
    case LuaFieldType::FLOAT:
        return "float";
    case LuaFieldType::BOOL:
        return "bool";
    case LuaFieldType::STRING:
        return "string";
    case LuaFieldType::FUNCTION:
        return "function";
    case LuaFieldType::TABLE:
        return "table";
    case LuaFieldType::VEC3:
        return "vec3";
    case LuaFieldType::IVEC3:
        return "ivec3";
    case LuaFieldType::VEC4:
        return "vec4";
    }
    return "?";
}

struct LuaFieldSchema {
    std::string name_;
    LuaFieldType type_;
    sol::object default_; // bound to the schema's owning sol::state
    int count_ = 1;       // elements per row; above 1 only for INT32 and FLOAT
};

// One IComponentDataLuaTyped impl owns one column-vector per declared
// field. The variant is matched 1:1 to LuaFieldType ordering so
// dispatch is a switch on the enum. Row `r` of a field with `count_ == K`
// is the contiguous elements `[r * K, (r + 1) * K)`, so every helper that
// touches a row takes `K`.
using LuaFieldColumn = std::variant<
    std::vector<std::int32_t>,
    std::vector<float>,
    std::vector<std::uint8_t>, // bool stored as uint8 to keep std::vector indexable as &[i]
    std::vector<std::string>,
    std::vector<sol::function>,
    std::vector<sol::table>,
    std::vector<IRMath::vec3>,
    std::vector<IRMath::ivec3>,
    std::vector<IRMath::vec4>>;

namespace detail {

inline LuaFieldColumn makeEmptyColumn(LuaFieldType t) {
    switch (t) {
    case LuaFieldType::INT32:
        return std::vector<std::int32_t>{};
    case LuaFieldType::FLOAT:
        return std::vector<float>{};
    case LuaFieldType::BOOL:
        return std::vector<std::uint8_t>{};
    case LuaFieldType::STRING:
        return std::vector<std::string>{};
    case LuaFieldType::FUNCTION:
        return std::vector<sol::function>{};
    case LuaFieldType::TABLE:
        return std::vector<sol::table>{};
    case LuaFieldType::VEC3:
        return std::vector<IRMath::vec3>{};
    case LuaFieldType::IVEC3:
        return std::vector<IRMath::ivec3>{};
    case LuaFieldType::VEC4:
        return std::vector<IRMath::vec4>{};
    }
    return std::vector<std::int32_t>{};
}

// Element types a field can hold more than one of per row.
template <typename Elem>
inline constexpr bool kIsNumericElement =
    std::is_same_v<Elem, std::int32_t> || std::is_same_v<Elem, float>;

template <typename Elem> std::optional<Elem> numberFromLua(const sol::object &value) {
    static_assert(kIsNumericElement<Elem>);
    if (!value.is<Elem>()) {
        return std::nullopt;
    }
    return value.as<Elem>();
}

// True for a table holding exactly the keys `1..n`, `n <= count`, each with a
// number `Elem` can store. The empty table qualifies.
template <typename Elem> bool isNumberSequence(const sol::object &value, int count) {
    // Exact type: `is<sol::table>()` is true for userdata.
    if (value.get_type() != sol::type::table) {
        return false;
    }
    int entries = 0;
    int lastIndex = 0;
    for (const auto &entry : value.as<sol::table>()) {
        const std::optional<std::int32_t> index = numberFromLua<std::int32_t>(entry.first);
        if (!index || *index < 1 || *index > count || !numberFromLua<Elem>(entry.second)) {
            return false;
        }
        ++entries;
        lastIndex = IRMath::max(lastIndex, *index);
    }
    return entries == lastIndex;
}

// Writes a sequence of up to `dest.size()` numbers; the elements past its end
// take `fallback`. Any other value leaves `dest` unchanged.
template <typename Elem>
void writeNumberSequence(const sol::object &value, std::span<Elem> dest, Elem fallback) {
    if (!isNumberSequence<Elem>(value, static_cast<int>(dest.size()))) {
        return;
    }
    const sol::table sequence = value.as<sol::table>();
    for (std::size_t element = 0; element < dest.size(); ++element) {
        const sol::object entry = sequence[element + 1];
        dest[element] = numberFromLua<Elem>(entry).value_or(fallback);
    }
}

inline int columnSize(const LuaFieldColumn &c, int count) {
    return std::visit([count](const auto &v) { return static_cast<int>(v.size()) / count; }, c);
}

inline void columnAppendDefault(LuaFieldColumn &c, const sol::object &defaultValue, int count) {
    std::visit(
        [&](auto &v) {
            using V = std::decay_t<decltype(v)>;
            using Elem = typename V::value_type;
            if constexpr (kIsNumericElement<Elem>) {
                v.insert(
                    v.end(),
                    static_cast<std::size_t>(count),
                    numberFromLua<Elem>(defaultValue).value_or(Elem{})
                );
            } else if constexpr (std::is_same_v<Elem, std::uint8_t>) {
                v.push_back(defaultValue.is<bool>() ? (defaultValue.as<bool>() ? 1u : 0u) : 0u);
            } else if constexpr (std::is_same_v<Elem, std::string>) {
                v.push_back(
                    defaultValue.is<std::string>() ? defaultValue.as<std::string>() : std::string{}
                );
            } else if constexpr (std::is_same_v<Elem, sol::function>) {
                v.push_back(
                    defaultValue.is<sol::function>() ? defaultValue.as<sol::function>()
                                                     : sol::function{}
                );
            } else if constexpr (std::is_same_v<Elem, sol::table>) {
                v.push_back(
                    defaultValue.get_type() == sol::type::table ? defaultValue.as<sol::table>()
                                                                : sol::table{}
                );
            } else if constexpr (std::is_same_v<Elem, IRMath::vec3>) {
                v.push_back(vec3FromLua(defaultValue));
            } else if constexpr (std::is_same_v<Elem, IRMath::ivec3>) {
                v.push_back(ivec3FromLua(defaultValue));
            } else if constexpr (std::is_same_v<Elem, IRMath::vec4>) {
                // quatFromLua identity-defaults nil/partial to (0,0,0,1) — the
                // correct default for the primary rotation consumer; a plain
                // vec4 author passes an explicit 4-element default.
                v.push_back(quatFromLua(defaultValue));
            }
        },
        c
    );
}

template <typename Column> void swapRemoveRow(Column &column, int row, int count) {
    const auto lastRow = column.end() - count;
    const auto removedRow = column.begin() + static_cast<std::ptrdiff_t>(row) * count;
    if (removedRow != lastRow) {
        std::move(lastRow, column.end(), removedRow);
    }
    column.erase(lastRow, column.end());
}

inline void columnMoveAndPack(LuaFieldColumn &src, LuaFieldColumn &dest, int srcIdx, int count) {
    std::visit(
        [srcIdx, count](auto &s, auto &d) {
            using S = std::decay_t<decltype(s)>;
            using D = std::decay_t<decltype(d)>;
            if constexpr (std::is_same_v<S, D>) {
                const auto row = s.begin() + static_cast<std::ptrdiff_t>(srcIdx) * count;
                d.insert(
                    d.end(),
                    std::make_move_iterator(row),
                    std::make_move_iterator(row + count)
                );
                swapRemoveRow(s, srcIdx, count);
            }
        },
        src,
        dest
    );
}

inline void columnPushCopy(const LuaFieldColumn &src, LuaFieldColumn &dest, int srcIdx, int count) {
    std::visit(
        [srcIdx, count](const auto &s, auto &d) {
            using S = std::decay_t<decltype(s)>;
            using D = std::decay_t<decltype(d)>;
            if constexpr (std::is_same_v<S, D>) {
                const auto row = s.begin() + static_cast<std::ptrdiff_t>(srcIdx) * count;
                d.insert(d.end(), row, row + count);
            }
        },
        src,
        dest
    );
}

inline void columnMoveAll(LuaFieldColumn &src, LuaFieldColumn &dest) {
    std::visit(
        [](auto &s, auto &d) {
            using S = std::decay_t<decltype(s)>;
            using D = std::decay_t<decltype(d)>;
            if constexpr (std::is_same_v<S, D>) {
                d.insert(
                    d.end(),
                    std::make_move_iterator(s.begin()),
                    std::make_move_iterator(s.end())
                );
                s.clear();
            }
        },
        src,
        dest
    );
}

inline void columnSwapRemove(LuaFieldColumn &c, int idx, int count) {
    std::visit([idx, count](auto &v) { swapRemoveRow(v, idx, count); }, c);
}

} // namespace detail

class IComponentDataLuaTyped : public IREntity::IComponentData {
  public:
    explicit IComponentDataLuaTyped(std::vector<LuaFieldSchema> schema)
        : m_schema{std::move(schema)} {
        m_columns.reserve(m_schema.size());
        for (const auto &f : m_schema) {
            m_columns.emplace_back(detail::makeEmptyColumn(f.type_));
        }
    }

    int size() const override {
        if (m_columns.empty())
            return 0;
        return detail::columnSize(m_columns.front(), m_schema.front().count_);
    }

    IREntity::smart_ComponentData cloneEmpty() const override {
        return std::make_unique<IComponentDataLuaTyped>(m_schema);
    }

    void moveDataAndPack(IREntity::IComponentData *dest, const int indexSource) override {
        auto *castedDest = static_cast<IComponentDataLuaTyped *>(dest);
        IR_ASSERT(
            castedDest->m_schema.size() == m_schema.size(),
            "Lua-typed component archetype move: schema-arity mismatch"
        );
        for (std::size_t i = 0; i < m_columns.size(); ++i) {
            detail::columnMoveAndPack(
                m_columns[i],
                castedDest->m_columns[i],
                indexSource,
                m_schema[i].count_
            );
        }
    }

    void moveAllInto(IREntity::IComponentData *dest) override {
        auto *castedDest = static_cast<IComponentDataLuaTyped *>(dest);
        IR_ASSERT(
            castedDest->m_schema.size() == m_schema.size(),
            "Lua-typed component archetype move: schema-arity mismatch"
        );
        for (std::size_t i = 0; i < m_columns.size(); ++i) {
            detail::columnMoveAll(m_columns[i], castedDest->m_columns[i]);
        }
    }

    void pushCopyData(IREntity::IComponentData *dest, const int indexSource) override {
        auto *castedDest = static_cast<IComponentDataLuaTyped *>(dest);
        for (std::size_t i = 0; i < m_columns.size(); ++i) {
            detail::columnPushCopy(
                m_columns[i],
                castedDest->m_columns[i],
                indexSource,
                m_schema[i].count_
            );
        }
    }

    void removeDataAndPack(const int index) override {
        for (std::size_t i = 0; i < m_columns.size(); ++i) {
            detail::columnSwapRemove(m_columns[i], index, m_schema[i].count_);
        }
    }

    void destroy(const int /*index*/) override {
        // Lua-typed components have no per-entity onDestroy hook — sol2
        // handles ref-count cleanup of sol::function / sol::table when
        // the column entry is overwritten or popped.
    }

    bool appendDefaultRow() override {
        for (std::size_t i = 0; i < m_columns.size(); ++i) {
            detail::columnAppendDefault(m_columns[i], m_schema[i].default_, m_schema[i].count_);
        }
        return true;
    }

    // Restore every field of an existing row to its schema default.
    void resetRow(int row) {
        appendDefaultRow();
        removeDataAndPack(row);
    }

    const std::vector<LuaFieldSchema> &schema() const {
        return m_schema;
    }

    // Returns the column index for `fieldName`, or -1 if absent. Linear
    // scan; field counts are small (typically <10) so this beats hashing.
    int findFieldIndex(std::string_view fieldName) const {
        for (std::size_t i = 0; i < m_schema.size(); ++i) {
            if (m_schema[i].name_ == fieldName)
                return static_cast<int>(i);
        }
        return -1;
    }

    LuaFieldColumn &columnAt(int fieldIdx) {
        return m_columns[fieldIdx];
    }

    const LuaFieldColumn &columnAt(int fieldIdx) const {
        return m_columns[fieldIdx];
    }

    // Apply a partial overwrite from a Lua values table to row `row`. Only
    // fields present in `values` are touched; missing fields keep their
    // existing column value (which, for a freshly appendDefaultRow'd row,
    // is the schema default). Unknown keys are silently ignored — a
    // stricter validator can land later if it proves useful.
    void writeRowFromTable(int row, const sol::table &values) {
        for (auto &kv : values) {
            sol::optional<std::string> keyName = kv.first.as<sol::optional<std::string>>();
            if (!keyName)
                continue;
            const int fieldIdx = findFieldIndex(*keyName);
            if (fieldIdx < 0)
                continue;
            writeFieldAt(row, fieldIdx, kv.second);
        }
    }

    // Every arm leaves the column UNCHANGED on a type mismatch. The vector arms
    // must therefore match the usertype first and the EXACT Lua table type
    // second: `is<sol::table>()` is true for userdata, so a table-first test
    // admits every wrong-typed userdata and hands it to the helper, which
    // zero-defaults it into the column. Silently zeroing a field is not "no
    // write". An array field takes a sequence of up to `count_` numbers; the
    // elements past its end take the schema default.
    void writeFieldAt(int row, int fieldIdx, const sol::object &value) {
        if (m_schema[fieldIdx].count_ > 1) {
            writeArrayAt(row, fieldIdx, value);
            return;
        }
        std::visit(
            [&](auto &v) {
                using V = std::decay_t<decltype(v)>;
                using Elem = typename V::value_type;
                if constexpr (detail::kIsNumericElement<Elem>) {
                    v[row] = detail::numberFromLua<Elem>(value).value_or(v[row]);
                } else if constexpr (std::is_same_v<Elem, std::uint8_t>) {
                    if (value.is<bool>())
                        v[row] = value.as<bool>() ? 1u : 0u;
                } else if constexpr (std::is_same_v<Elem, std::string>) {
                    if (value.is<std::string>())
                        v[row] = value.as<std::string>();
                } else if constexpr (std::is_same_v<Elem, sol::function>) {
                    if (value.is<sol::function>())
                        v[row] = value.as<sol::function>();
                } else if constexpr (std::is_same_v<Elem, sol::table>) {
                    if (value.get_type() == sol::type::table)
                        v[row] = value.as<sol::table>();
                } else if constexpr (std::is_same_v<Elem, IRMath::vec3>) {
                    if (value.is<IRMath::vec3>() || value.get_type() == sol::type::table)
                        v[row] = vec3FromLua(value);
                } else if constexpr (std::is_same_v<Elem, IRMath::ivec3>) {
                    if (value.is<IRMath::ivec3>() || value.get_type() == sol::type::table)
                        v[row] = ivec3FromLua(value);
                } else if constexpr (std::is_same_v<Elem, IRMath::vec4>) {
                    if (value.is<IRMath::vec4>() || value.get_type() == sol::type::table)
                        v[row] = quatFromLua(value);
                }
            },
            m_columns[fieldIdx]
        );
    }

    // An array field reads as a fresh 1-based sequence of `count_` numbers.
    sol::object readFieldAt(int row, int fieldIdx, sol::state_view lua) const {
        const int count = m_schema[fieldIdx].count_;
        if (count > 1) {
            sol::table sequence = lua.create_table(count, 0);
            for (int element = 0; element < count; ++element) {
                sequence[element + 1] = readElementAt(row, fieldIdx, element);
            }
            return sequence;
        }
        return std::visit(
            [&](const auto &v) -> sol::object {
                using V = std::decay_t<decltype(v)>;
                using Elem = typename V::value_type;
                if constexpr (std::is_same_v<Elem, std::uint8_t>) {
                    return sol::make_object(lua, v[row] != 0);
                } else if constexpr (
                    std::is_same_v<Elem, IRMath::vec3> || std::is_same_v<Elem, IRMath::ivec3>
                ) {
                    // vec3 / ivec3 surface to Lua as an { x, y, z } table —
                    // round-trips through writeFieldAt (vec3FromLua accepts the
                    // same shape) without requiring the creation to register an
                    // IRMath::vec3 usertype. Index-style hot paths that need
                    // zero-alloc per-component reads use three scalar fields.
                    const Elem &val = v[row];
                    return lua.create_table_with("x", val.x, "y", val.y, "z", val.z);
                } else if constexpr (std::is_same_v<Elem, IRMath::vec4>) {
                    // vec4 / quat surfaces as an { x, y, z, w } table — same
                    // round-trip contract as vec3 (writeFieldAt's quatFromLua
                    // accepts the same shape), with .w the quaternion scalar.
                    const IRMath::vec4 &val = v[row];
                    return lua.create_table_with("x", val.x, "y", val.y, "z", val.z, "w", val.w);
                } else {
                    return sol::make_object(lua, v[row]);
                }
            },
            m_columns[fieldIdx]
        );
    }

    // One element of an INT32 or FLOAT field, `element` in `[0, count_)`. Both
    // element types are exact in a Lua number.
    lua_Number readElementAt(int row, int fieldIdx, int element) const {
        const int index = elementIndex(row, fieldIdx, element);
        return std::visit(
            [index](const auto &v) -> lua_Number {
                using Elem = typename std::decay_t<decltype(v)>::value_type;
                if constexpr (detail::kIsNumericElement<Elem>) {
                    return static_cast<lua_Number>(v[index]);
                } else {
                    return 0;
                }
            },
            m_columns[fieldIdx]
        );
    }

    // Leaves the element unchanged when the field cannot store @p value.
    void writeElementAt(int row, int fieldIdx, int element, const sol::object &value) {
        const int index = elementIndex(row, fieldIdx, element);
        std::visit(
            [index, &value](auto &v) {
                using Elem = typename std::decay_t<decltype(v)>::value_type;
                if constexpr (detail::kIsNumericElement<Elem>) {
                    v[index] = detail::numberFromLua<Elem>(value).value_or(v[index]);
                }
            },
            m_columns[fieldIdx]
        );
    }

    sol::table readRowAsTable(int row, sol::state_view lua) const {
        sol::table t = lua.create_table();
        for (std::size_t i = 0; i < m_schema.size(); ++i) {
            t[m_schema[i].name_] = readFieldAt(row, static_cast<int>(i), lua);
        }
        return t;
    }

  private:
    int elementIndex(int row, int fieldIdx, int element) const {
        const LuaFieldSchema &field = m_schema[fieldIdx];
        IR_ASSERT(
            field.type_ == LuaFieldType::INT32 || field.type_ == LuaFieldType::FLOAT,
            "element access needs an int32 or float field"
        );
        IR_ASSERT(element >= 0 && element < field.count_, "array element index out of range");
        return row * field.count_ + element;
    }

    void writeArrayAt(int row, int fieldIdx, const sol::object &value) {
        const LuaFieldSchema &field = m_schema[fieldIdx];
        const int first = elementIndex(row, fieldIdx, 0);
        std::visit(
            [&](auto &v) {
                using Elem = typename std::decay_t<decltype(v)>::value_type;
                if constexpr (detail::kIsNumericElement<Elem>) {
                    detail::writeNumberSequence<Elem>(
                        value,
                        std::span{v}.subspan(first, field.count_),
                        detail::numberFromLua<Elem>(field.default_).value_or(Elem{})
                    );
                }
            },
            m_columns[fieldIdx]
        );
    }

    std::vector<LuaFieldSchema> m_schema;
    std::vector<LuaFieldColumn> m_columns;
};

} // namespace IRScript

#endif /* LUA_COMPONENT_DATA_H */
