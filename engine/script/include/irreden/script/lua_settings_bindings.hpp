#ifndef IR_LUA_SETTINGS_BINDINGS_H
#define IR_LUA_SETTINGS_BINDINGS_H

#include <irreden/common/settings_registry.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace IRScript::detail {

inline float
settingValueFromLua(const IRComponents::SettingEntry &entry, const sol::object &value) {
    switch (entry.kind_) {
    case IRComponents::SettingEntry::Kind::BOOL:
        if (value.get_type() != sol::type::boolean) {
            throw std::invalid_argument("BOOL setting value must be a boolean");
        }
        return value.as<bool>() ? 1.0f : 0.0f;
    case IRComponents::SettingEntry::Kind::ENUM: {
        if (value.get_type() != sol::type::number) {
            throw std::invalid_argument("ENUM setting value must be a zero-based integer index");
        }
        const double number = value.as<double>();
        if (!IRMath::isFinite(number) || number != IRMath::floor(number) || number < 0.0 ||
            number >= static_cast<double>(entry.enumLabels_.size())) {
            throw std::out_of_range("ENUM setting index is out of range");
        }
        return static_cast<float>(number);
    }
    case IRComponents::SettingEntry::Kind::FLOAT: {
        if (value.get_type() != sol::type::number) {
            throw std::invalid_argument("FLOAT setting value must be a number");
        }
        const float narrowed = static_cast<float>(value.as<double>());
        if (!IRMath::isFinite(narrowed) || narrowed < entry.min_ || narrowed > entry.max_) {
            throw std::out_of_range("FLOAT setting value is outside its range");
        }
        return narrowed;
    }
    }
    throw std::logic_error("unknown setting kind");
}

inline sol::object
settingValueToLua(sol::state_view lua, const IRComponents::SettingEntry &entry, float value) {
    switch (entry.kind_) {
    case IRComponents::SettingEntry::Kind::BOOL:
        return sol::make_object(lua, value != 0.0f);
    case IRComponents::SettingEntry::Kind::ENUM:
        return sol::make_object(lua, static_cast<lua_Integer>(value));
    case IRComponents::SettingEntry::Kind::FLOAT:
        return sol::make_object(lua, value);
    }
    return sol::make_object(lua, sol::lua_nil);
}

inline float protectedSettingGet(
    const std::string &name,
    const IRComponents::SettingEntry &shape,
    sol::protected_function &get,
    const std::shared_ptr<float> &lastValue
) {
    sol::protected_function_result result = get();
    if (!result.valid()) {
        sol::error error = result;
        IRE_LOG_ERROR("IRSettings '{}' getter error: {}", name, error.what());
        return *lastValue;
    }
    try {
        *lastValue = settingValueFromLua(shape, result.get<sol::object>());
    } catch (const std::exception &error) {
        IRE_LOG_ERROR("IRSettings '{}' getter error: {}", name, error.what());
    }
    return *lastValue;
}

inline void protectedSettingSet(
    const std::string &name,
    const IRComponents::SettingEntry &shape,
    sol::protected_function &set,
    const std::shared_ptr<float> &lastValue,
    float value
) {
    sol::state_view lua{set.lua_state()};
    sol::protected_function_result result = set(settingValueToLua(lua, shape, value));
    if (!result.valid()) {
        sol::error error = result;
        IRE_LOG_ERROR("IRSettings '{}' setter error: {}", name, error.what());
        return;
    }
    *lastValue = value;
}

inline std::vector<std::string> settingLabelsFromLua(const sol::table &labels) {
    std::vector<std::string> result;
    const std::size_t labelCount = labels.size();
    result.reserve(labelCount);
    for (std::size_t i = 1; i <= labelCount; ++i) {
        sol::object label = labels[i];
        if (label.get_type() != sol::type::string || label.as<std::string>().empty()) {
            throw std::invalid_argument("IRSettings.registerEnum labels must be non-empty strings");
        }
        result.push_back(label.as<std::string>());
    }
    if (result.empty()) {
        throw std::invalid_argument("IRSettings.registerEnum requires at least one label");
    }
    return result;
}

inline std::string settingDescriptionFromLua(const sol::object &description) {
    if (!description.valid() || description.get_type() == sol::type::lua_nil) {
        return {};
    }
    if (description.get_type() != sol::type::string) {
        throw std::invalid_argument("IRSettings description must be a string");
    }
    return description.as<std::string>();
}

inline void bindSettings(LuaScript &script) {
    IRPrefab::Settings::ensureRegistrySingleton();

    sol::state &lua = script.lua();
    sol::object existing = lua["IRSettings"];
    if (existing.valid() && existing.get_type() != sol::type::lua_nil &&
        existing.get_type() != sol::type::table) {
        throw std::invalid_argument("IRSettings must be a table before bindLuaSettings()");
    }
    sol::table settings =
        existing.get_type() == sol::type::table ? existing.as<sol::table>() : lua.create_table();

    sol::table kind = lua.create_table();
    kind["BOOL"] = static_cast<lua_Integer>(IRComponents::SettingEntry::Kind::BOOL);
    kind["ENUM"] = static_cast<lua_Integer>(IRComponents::SettingEntry::Kind::ENUM);
    kind["FLOAT"] = static_cast<lua_Integer>(IRComponents::SettingEntry::Kind::FLOAT);
    settings["Kind"] = kind;

    settings["registerBool"] = [](std::string name,
                                  sol::protected_function get,
                                  sol::protected_function set,
                                  sol::object description) {
        IRComponents::SettingEntry shape;
        shape.kind_ = IRComponents::SettingEntry::Kind::BOOL;
        auto lastValue = std::make_shared<float>(0.0f);

        IRPrefab::Settings::registerBool(
            name,
            [name, shape, get = std::move(get), lastValue]() mutable {
                return protectedSettingGet(name, shape, get, lastValue) != 0.0f;
            },
            [name, shape, set = std::move(set), lastValue](bool value) mutable {
                protectedSettingSet(name, shape, set, lastValue, value ? 1.0f : 0.0f);
            },
            settingDescriptionFromLua(description)
        );
    };
    settings["registerEnum"] = [](std::string name,
                                  sol::table labels,
                                  sol::protected_function get,
                                  sol::protected_function set,
                                  sol::object description) {
        IRComponents::SettingEntry shape;
        shape.kind_ = IRComponents::SettingEntry::Kind::ENUM;
        shape.enumLabels_ = settingLabelsFromLua(labels);
        auto lastValue = std::make_shared<float>(0.0f);

        IRPrefab::Settings::registerEnum(
            name,
            shape.enumLabels_,
            [name, shape, get = std::move(get), lastValue]() mutable {
                return static_cast<int>(protectedSettingGet(name, shape, get, lastValue));
            },
            [name, shape, set = std::move(set), lastValue](int value) mutable {
                protectedSettingSet(name, shape, set, lastValue, static_cast<float>(value));
            },
            settingDescriptionFromLua(description)
        );
    };
    settings["registerFloat"] = [](std::string name,
                                   double min,
                                   double max,
                                   sol::protected_function get,
                                   sol::protected_function set,
                                   sol::object description) {
        if (!IRMath::isFinite(min) || !IRMath::isFinite(max) || !(min < max)) {
            throw std::invalid_argument("IRSettings.registerFloat requires finite min < max");
        }
        IRComponents::SettingEntry shape;
        shape.kind_ = IRComponents::SettingEntry::Kind::FLOAT;
        shape.min_ = static_cast<float>(min);
        shape.max_ = static_cast<float>(max);
        if (!IRMath::isFinite(shape.min_) || !IRMath::isFinite(shape.max_)) {
            throw std::invalid_argument("IRSettings.registerFloat bounds must fit in float");
        }
        auto lastValue = std::make_shared<float>(shape.min_);

        IRPrefab::Settings::registerFloat(
            name,
            shape.min_,
            shape.max_,
            [name, shape, get = std::move(get), lastValue]() mutable {
                return protectedSettingGet(name, shape, get, lastValue);
            },
            [name, shape, set = std::move(set), lastValue](float value) mutable {
                protectedSettingSet(name, shape, set, lastValue, value);
            },
            settingDescriptionFromLua(description)
        );
    };
    settings["list"] = [](sol::this_state state) {
        sol::state_view luaView{state};
        sol::table result = luaView.create_table();
        auto &registry = IRPrefab::Settings::registry();
        for (std::size_t i = 0; i < registry.settings_.size(); ++i) {
            registry.refreshEnumLabels(i);
            const IRComponents::SettingEntry &entry = registry.settings_[i];
            sol::table descriptor = luaView.create_table();
            descriptor["name"] = entry.name_;
            descriptor["kind"] = static_cast<lua_Integer>(entry.kind_);
            if (entry.kind_ == IRComponents::SettingEntry::Kind::ENUM) {
                sol::table labels = luaView.create_table();
                for (const std::string &label : entry.enumLabels_) {
                    labels.add(label);
                }
                descriptor["labels"] = labels;
            } else if (entry.kind_ == IRComponents::SettingEntry::Kind::FLOAT) {
                descriptor["min"] = entry.min_;
                descriptor["max"] = entry.max_;
            }
            result.add(descriptor);
        }
        return result;
    };
    settings["get"] = [](const std::string &name, sol::this_state state) {
        auto &registry = IRPrefab::Settings::registry();
        const IRComponents::SettingEntry *entry = registry.find(name);
        if (entry == nullptr) {
            throw std::out_of_range("unknown setting: " + name);
        }
        const float value = registry.get(name);
        return settingValueToLua(sol::state_view{state}, *entry, value);
    };
    settings["set"] = [](const std::string &name, sol::object value) {
        auto &registry = IRPrefab::Settings::registry();
        const IRComponents::SettingEntry *entry = registry.find(name);
        if (entry == nullptr) {
            throw std::out_of_range("unknown setting: " + name);
        }
        registry.refreshEnumLabels(name);
        registry.set(name, settingValueFromLua(*entry, value));
    };

    lua["IRSettings"] = settings;
}

} // namespace IRScript::detail

#endif /* IR_LUA_SETTINGS_BINDINGS_H */
