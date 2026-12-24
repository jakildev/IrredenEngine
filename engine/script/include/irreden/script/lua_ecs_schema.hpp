#ifndef LUA_ECS_SCHEMA_H
#define LUA_ECS_SCHEMA_H

#define SOL_ALL_SAFETIES_ON 1
#include <sol/sol.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace IRScript::LuaEcsSchema {

enum class FieldKind : std::uint8_t {
    INT32,
    FLOAT,
    BOOL,
    STRING,
    FUNCTION,
    TABLE,
    VEC3,
    IVEC3,
    VEC4,
};

enum class SystemMode : std::uint8_t {
    DEFAULT,
    CODEGEN,
    EVAL,
};

// Most elements one inline array field can declare.
inline constexpr int kMaxFieldCount = 64;

// `count_` is the number of `kind_` elements each row holds: 1 for a scalar
// field, `K` for an inline array declared with `count = K`. `default_` is one
// scalar, applied to every element.
struct Field {
    std::string name_;
    FieldKind kind_;
    sol::object default_;
    int count_ = 1;
};

struct ComponentReference {
    std::string typeName_;
    lua_Integer componentId_ = 0;
};

struct SystemSpec {
    std::string name_;
    SystemMode mode_ = SystemMode::DEFAULT;
    std::vector<ComponentReference> components_;
    std::vector<ComponentReference> reads_;
    std::vector<ComponentReference> excludes_;
    lua_Integer concurrency_ = 0;
    sol::function tick_;
};

inline const char *fieldKindName(FieldKind kind) {
    constexpr std::array names{
        "int32",
        "float",
        "bool",
        "string",
        "function",
        "table",
        "vec3",
        "ivec3",
        "vec4",
    };
    const auto index = static_cast<std::size_t>(kind);
    return index < names.size() ? names[index] : "?";
}

namespace detail {

inline bool isWholeNumber(const sol::object &value) {
    if (value.get_type() != sol::type::number) {
        return false;
    }
    lua_State *lua = value.lua_state();
    sol::stack::push(lua, value);
    const bool whole = lua_isinteger(lua, -1) != 0;
    lua_pop(lua, 1);
    return whole;
}

template <typename Fail>
FieldKind parseFieldTag(const std::string &tag, const std::string &field, Fail &&fail) {
    if (tag == "int" || tag == "int32" || tag == "integer") {
        return FieldKind::INT32;
    }
    if (tag == "float" || tag == "number") {
        return FieldKind::FLOAT;
    }
    if (tag == "bool" || tag == "boolean") {
        return FieldKind::BOOL;
    }
    if (tag == "string") {
        return FieldKind::STRING;
    }
    if (tag == "function") {
        return FieldKind::FUNCTION;
    }
    if (tag == "table") {
        return FieldKind::TABLE;
    }
    if (tag == "vec3") {
        return FieldKind::VEC3;
    }
    if (tag == "ivec3") {
        return FieldKind::IVEC3;
    }
    if (tag == "vec4" || tag == "quat" || tag == "quaternion") {
        return FieldKind::VEC4;
    }
    fail(
        field + " has unknown type tag '" + tag +
        "' (expected int|int32|integer|float|number|bool|boolean|string|function|table|vec3|"
        "ivec3|vec4|quat|quaternion)"
    );
    return FieldKind::TABLE;
}

template <typename Fail>
void validateIntegerDefault(const sol::object &value, const std::string &field, Fail &&fail) {
    if (!isWholeNumber(value)) {
        return;
    }
    const auto integer = value.as<std::int64_t>();
    if (integer < std::numeric_limits<std::int32_t>::min() ||
        integer > std::numeric_limits<std::int32_t>::max()) {
        fail(field + " integer default is out of int32 range");
    }
}

// The `count` of an explicit field spec, 1 when absent.
template <typename Fail>
int parseFieldCount(const sol::table &spec, FieldKind kind, const std::string &field, Fail &&fail) {
    const sol::object value = spec["count"];
    if (value.get_type() == sol::type::lua_nil) {
        return 1;
    }
    if (kind != FieldKind::INT32 && kind != FieldKind::FLOAT) {
        fail(
            field + " has a 'count' but type '" + fieldKindName(kind) +
            "'; only int32 and float fields can be arrays"
        );
    }
    if (!isWholeNumber(value) || value.as<lua_Integer>() < 1 ||
        value.as<lua_Integer>() > kMaxFieldCount) {
        fail(field + " 'count' must be a whole number in 1.." + std::to_string(kMaxFieldCount));
    }
    const sol::object defaultValue = spec["default"];
    if (defaultValue.get_type() != sol::type::lua_nil &&
        defaultValue.get_type() != sol::type::number) {
        fail(field + " 'default' must be one number, applied to every array element");
    }
    return static_cast<int>(value.as<lua_Integer>());
}

template <typename UserdataClassifier, typename Fail>
Field parseField(
    const std::string &componentName,
    const std::string &fieldName,
    const sol::object &raw,
    UserdataClassifier &&classifyUserdata,
    Fail &&fail
) {
    const std::string field = "field '" + componentName + "." + fieldName + "'";
    if (raw.get_type() == sol::type::table) {
        const sol::table spec = raw.as<sol::table>();
        const sol::object tagValue = spec["type"];
        if (tagValue.get_type() == sol::type::lua_nil) {
            fail(
                field + " has a table default with no 'type' tag; use the explicit "
                        "{ type = 'table', default = {...} } form"
            );
        }
        if (tagValue.get_type() != sol::type::string) {
            fail(field + " has a non-string 'type' tag");
        }
        const FieldKind kind =
            parseFieldTag(tagValue.as<std::string>(), field, std::forward<Fail>(fail));
        const sol::object defaultValue = spec["default"];
        if (kind == FieldKind::INT32) {
            validateIntegerDefault(defaultValue, field, std::forward<Fail>(fail));
        }
        const int count = parseFieldCount(spec, kind, field, std::forward<Fail>(fail));
        return Field{fieldName, kind, defaultValue, count};
    }

    FieldKind kind;
    if (raw.get_type() == sol::type::boolean) {
        kind = FieldKind::BOOL;
    } else if (raw.get_type() == sol::type::number) {
        kind = isWholeNumber(raw) ? FieldKind::INT32 : FieldKind::FLOAT;
        if (kind == FieldKind::INT32) {
            validateIntegerDefault(raw, field, std::forward<Fail>(fail));
        }
    } else if (raw.get_type() == sol::type::string) {
        kind = FieldKind::STRING;
    } else if (raw.get_type() == sol::type::function) {
        kind = FieldKind::FUNCTION;
    } else if (const std::optional<FieldKind> userdataKind = classifyUserdata(raw)) {
        kind = *userdataKind;
    } else {
        fail(
            field + " has unsupported default value; use { type = '...', default = ... } to "
                    "disambiguate"
        );
        kind = FieldKind::TABLE;
    }
    return Field{fieldName, kind, raw};
}

template <typename Fail>
ComponentReference parseComponentReference(
    const sol::object &entry,
    const std::string &systemName,
    const std::string &fieldName,
    Fail &&fail
) {
    const std::string context = "system '" + systemName + "' field '" + fieldName + "'";
    if (entry.get_type() == sol::type::string) {
        return ComponentReference{entry.as<std::string>(), 0};
    }
    if (entry.get_type() != sol::type::table) {
        fail(context + " entry must be a string name or an IRComponent.register handle");
    }
    const sol::table handle = entry.as<sol::table>();
    const sol::object nameValue = handle["typeName"];
    const sol::object idValue = handle["componentId"];
    if (nameValue.get_type() != sol::type::string || !isWholeNumber(idValue)) {
        fail(context + " handle must contain string typeName and integer componentId fields");
    }
    return ComponentReference{nameValue.as<std::string>(), idValue.as<lua_Integer>()};
}

template <typename Fail>
std::vector<ComponentReference> parseComponentList(
    const sol::object &value,
    const std::string &systemName,
    const std::string &fieldName,
    bool required,
    Fail &&fail
) {
    if (value.get_type() == sol::type::lua_nil) {
        if (required) {
            fail("system '" + systemName + "' missing required field '" + fieldName + "'");
        }
        return {};
    }
    if (value.get_type() != sol::type::table) {
        fail("system '" + systemName + "' field '" + fieldName + "' must be a table");
    }
    std::vector<ComponentReference> references;
    const sol::table list = value.as<sol::table>();
    references.reserve(list.size());
    for (const auto &entry : list) {
        references.push_back(
            parseComponentReference(entry.second, systemName, fieldName, std::forward<Fail>(fail))
        );
    }
    return references;
}

} // namespace detail

template <typename UserdataClassifier, typename Fail>
std::vector<Field> parseComponentFields(
    const std::string &componentName,
    const sol::table &schema,
    UserdataClassifier &&classifyUserdata,
    Fail &&fail
) {
    std::vector<Field> fields;
    fields.reserve(schema.size());
    for (const auto &entry : schema) {
        if (entry.first.get_type() != sol::type::string) {
            fail("component '" + componentName + "' has a non-string field key");
        }
        const std::string fieldName = entry.first.as<std::string>();
        fields.push_back(
            detail::parseField(
                componentName,
                fieldName,
                entry.second,
                std::forward<UserdataClassifier>(classifyUserdata),
                std::forward<Fail>(fail)
            )
        );
    }
    return fields;
}

template <typename Fail> SystemSpec parseSystemSpec(const sol::table &schema, Fail &&fail) {
    const sol::object nameValue = schema["name"];
    if (nameValue.get_type() != sol::type::string) {
        fail("IRSystem.registerSystem requires string field 'name'");
    }

    SystemSpec spec;
    spec.name_ = nameValue.as<std::string>();

    const sol::object modeValue = schema["mode"];
    if (modeValue.get_type() != sol::type::lua_nil) {
        if (modeValue.get_type() != sol::type::string) {
            fail("system '" + spec.name_ + "' field 'mode' must be 'codegen' or 'eval'");
        }
        const std::string mode = modeValue.as<std::string>();
        if (mode == "codegen") {
            spec.mode_ = SystemMode::CODEGEN;
        } else if (mode == "eval") {
            spec.mode_ = SystemMode::EVAL;
        } else {
            fail(
                "system '" + spec.name_ + "' has unknown mode '" + mode +
                "'; allowed: 'codegen', 'eval'"
            );
        }
    }

    spec.components_ = detail::parseComponentList(
        schema["components"],
        spec.name_,
        "components",
        true,
        std::forward<Fail>(fail)
    );
    spec.reads_ = detail::parseComponentList(
        schema["reads"],
        spec.name_,
        "reads",
        false,
        std::forward<Fail>(fail)
    );
    spec.excludes_ = detail::parseComponentList(
        schema["excludes"],
        spec.name_,
        "excludes",
        false,
        std::forward<Fail>(fail)
    );

    const sol::object concurrencyValue = schema["concurrency"];
    if (concurrencyValue.get_type() != sol::type::lua_nil) {
        if (concurrencyValue.get_type() == sol::type::string) {
            fail(
                "system '" + spec.name_ +
                "' field 'concurrency' must be an IRSystem.Concurrency.* value, not a string"
            );
        }
        if (!detail::isWholeNumber(concurrencyValue)) {
            fail(
                "system '" + spec.name_ +
                "' field 'concurrency' must be an integer-typed IRSystem.Concurrency.* value"
            );
        }
        spec.concurrency_ = concurrencyValue.as<lua_Integer>();
        if (spec.concurrency_ < 0 || spec.concurrency_ > 2) {
            fail(
                "system '" + spec.name_ +
                "' field 'concurrency' = " + std::to_string(spec.concurrency_) +
                " is out of range; use IRSystem.Concurrency.{SERIAL,PARALLEL_FOR,MAIN_THREAD}"
            );
        }
    }

    const sol::object tickValue = schema["tick"];
    if (tickValue.get_type() != sol::type::function) {
        fail("system '" + spec.name_ + "' missing required function field 'tick'");
    }
    spec.tick_ = tickValue.as<sol::function>();
    return spec;
}

} // namespace IRScript::LuaEcsSchema

#endif // LUA_ECS_SCHEMA_H
