#include <irreden/catalog/launch_descriptor.hpp>

#include <irreden/asset/json_reader.hpp>

#include "catalog_detail.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <string_view>

namespace IRCatalog {
namespace {

template <typename Enum> struct SchemaName {
    Enum value_;
    const char *name_;
};

// One table per enum drives both directions, so the written and the accepted
// spellings cannot drift apart.
constexpr std::array<SchemaName<LaunchOptionType>, 7> kTypeNames{{
    {LaunchOptionType::FLAG, "flag"},
    {LaunchOptionType::INT, "int"},
    {LaunchOptionType::FLOAT, "float"},
    {LaunchOptionType::STRING, "string"},
    {LaunchOptionType::OPTIONAL_INT, "optional_int"},
    {LaunchOptionType::FLOAT_LIST, "float_list"},
    {LaunchOptionType::ENUM, "enum"},
}};

constexpr std::array<SchemaName<LaunchOptionScope>, 3> kScopeNames{{
    {LaunchOptionScope::BUILTIN, "builtin"},
    {LaunchOptionScope::ENGINE, "engine"},
    {LaunchOptionScope::TARGET, "target"},
}};

template <typename Enum, std::size_t N>
const char *schemaNameOf(const std::array<SchemaName<Enum>, N> &table, Enum value) {
    for (const auto &entry : table) {
        if (entry.value_ == value) {
            return entry.name_;
        }
    }
    return "";
}

template <typename Enum, std::size_t N>
std::optional<Enum>
schemaValueOf(const std::array<SchemaName<Enum>, N> &table, const std::string &name) {
    for (const auto &entry : table) {
        if (name == entry.name_) {
            return entry.value_;
        }
    }
    return std::nullopt;
}

const std::string *stringMember(const IRAsset::JsonValue &object, std::string_view key) {
    const auto *value = object.find(key);
    return value != nullptr ? value->asString() : nullptr;
}

std::optional<std::int64_t> intMember(const IRAsset::JsonValue &object, std::string_view key) {
    const auto *value = object.find(key);
    return value != nullptr ? value->asInt() : std::nullopt;
}

std::optional<LaunchOptionDefault>
readDefault(const IRAsset::JsonValue &value, const LaunchOption &option) {
    switch (option.type_) {
    case LaunchOptionType::FLAG:
        if (const auto flag = value.asBool()) {
            return *flag;
        }
        return std::nullopt;
    case LaunchOptionType::INT:
        if (const auto integer = value.asInt()) {
            return *integer;
        }
        return std::nullopt;
    case LaunchOptionType::FLOAT:
        if (const auto number = value.asNumber()) {
            return *number;
        }
        return std::nullopt;
    case LaunchOptionType::STRING:
        if (const auto *text = value.asString()) {
            return *text;
        }
        return std::nullopt;
    case LaunchOptionType::ENUM: {
        const auto *text = value.asString();
        if (text == nullptr || std::find(option.choices_.begin(), option.choices_.end(), *text) ==
                                   option.choices_.end()) {
            return std::nullopt;
        }
        return *text;
    }
    case LaunchOptionType::FLOAT_LIST: {
        const auto *values = value.asArray();
        if (values == nullptr || static_cast<std::int64_t>(values->size()) != option.count_) {
            return std::nullopt;
        }
        std::vector<double> numbers;
        numbers.reserve(values->size());
        for (const auto &element : *values) {
            const auto number = element.asNumber();
            if (!number) {
                return std::nullopt;
            }
            numbers.push_back(*number);
        }
        return numbers;
    }
    case LaunchOptionType::OPTIONAL_INT:
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<LaunchOption> readOption(const IRAsset::JsonValue &value) {
    if (!value.isObject()) {
        return std::nullopt;
    }
    LaunchOption option;

    const auto *name = stringMember(value, "name");
    if (name == nullptr || !name->starts_with("--")) {
        return std::nullopt;
    }
    option.name_ = *name;

    const auto *alias = value.find("alias");
    if (alias == nullptr || !(alias->isNull() || alias->isString())) {
        return std::nullopt;
    }
    if (alias->isString()) {
        option.alias_ = *alias->asString();
    }

    const auto *type = stringMember(value, "type");
    const auto *scope = stringMember(value, "scope");
    const auto *help = stringMember(value, "help");
    if (type == nullptr || scope == nullptr || help == nullptr) {
        return std::nullopt;
    }
    const auto parsedType = schemaValueOf(kTypeNames, *type);
    const auto parsedScope = schemaValueOf(kScopeNames, *scope);
    if (!parsedType || !parsedScope) {
        return std::nullopt;
    }
    option.type_ = *parsedType;
    option.scope_ = *parsedScope;
    option.help_ = *help;

    if (option.type_ == LaunchOptionType::OPTIONAL_INT) {
        const auto bare = intMember(value, "bareDefault");
        if (!bare) {
            return std::nullopt;
        }
        option.bareDefault_ = *bare;
    } else if (option.type_ == LaunchOptionType::FLOAT_LIST) {
        const auto count = intMember(value, "count");
        if (!count || *count < 1) {
            return std::nullopt;
        }
        option.count_ = *count;
    } else if (option.type_ == LaunchOptionType::ENUM) {
        const auto *choices = value.find("choices");
        if (choices == nullptr || choices->asArray() == nullptr || choices->asArray()->empty()) {
            return std::nullopt;
        }
        for (const auto &choice : *choices->asArray()) {
            if (choice.asString() == nullptr) {
                return std::nullopt;
            }
            option.choices_.push_back(*choice.asString());
        }
    }

    const auto *defaultValue = value.find("default");
    if (option.type_ == LaunchOptionType::OPTIONAL_INT) {
        if (defaultValue != nullptr) {
            return std::nullopt;
        }
    } else {
        if (defaultValue == nullptr) {
            return std::nullopt;
        }
        auto parsedDefault = readDefault(*defaultValue, option);
        if (!parsedDefault) {
            return std::nullopt;
        }
        option.default_ = std::move(*parsedDefault);
    }

    if (const auto *shadows = value.find("shadows")) {
        const auto flag = shadows->asBool();
        if (!flag) {
            return std::nullopt;
        }
        option.shadows_ = *flag;
    }
    return option;
}

std::optional<LaunchPositional> readPositional(const IRAsset::JsonValue &value) {
    if (!value.isObject()) {
        return std::nullopt;
    }
    const auto *name = stringMember(value, "name");
    const auto *help = stringMember(value, "help");
    const auto *variadic = value.find("variadic");
    const auto minCount = intMember(value, "minCount");
    if (name == nullptr || help == nullptr || variadic == nullptr || !variadic->isBool() ||
        !minCount || *minCount < 0) {
        return std::nullopt;
    }
    return LaunchPositional{*name, *help, *variadic->asBool(), *minCount};
}

std::optional<LaunchDescriptor> readSchemaV1(const IRAsset::JsonValue &root) {
    const auto *description = stringMember(root, "description");
    const auto *options = root.find("options");
    const auto *positionals = root.find("positionals");
    if (description == nullptr || options == nullptr || options->asArray() == nullptr ||
        positionals == nullptr || positionals->asArray() == nullptr) {
        return std::nullopt;
    }

    LaunchDescriptor descriptor;
    descriptor.description_ = *description;
    std::set<std::string> names;
    for (const auto &value : *options->asArray()) {
        auto option = readOption(value);
        if (!option || !names.insert(option->name_).second) {
            return std::nullopt;
        }
        descriptor.options_.push_back(std::move(*option));
    }
    for (const auto &value : *positionals->asArray()) {
        auto positional = readPositional(value);
        if (!positional) {
            return std::nullopt;
        }
        descriptor.positionals_.push_back(std::move(*positional));
    }
    return descriptor;
}

LaunchDescriptorRead withStatus(LaunchDescriptorStatus status) {
    LaunchDescriptorRead read;
    read.status_ = status;
    return read;
}

} // namespace

LaunchDescriptorRead
readLaunchDescriptor(const std::filesystem::path &descriptor, double exeMtime) {
    std::error_code error;
    if (!std::filesystem::exists(descriptor, error) || error) {
        return withStatus(LaunchDescriptorStatus::MISSING);
    }
    const auto text = detail::readText(descriptor);
    if (!text) {
        return withStatus(LaunchDescriptorStatus::INVALID);
    }
    const auto root = IRAsset::parseJson(*text);
    if (!root || !root->isObject()) {
        return withStatus(LaunchDescriptorStatus::INVALID);
    }
    const auto *format = stringMember(*root, "format");
    if (format == nullptr || *format != "irargs") {
        return withStatus(LaunchDescriptorStatus::INVALID);
    }
    const auto version = intMember(*root, "version");
    if (!version) {
        return withStatus(LaunchDescriptorStatus::INVALID);
    }
    if (*version != 1) {
        return withStatus(LaunchDescriptorStatus::UNSUPPORTED_VERSION);
    }
    auto parsed = readSchemaV1(*root);
    if (!parsed) {
        return withStatus(LaunchDescriptorStatus::INVALID);
    }
    if (detail::modifiedTime(descriptor) < exeMtime) {
        return withStatus(LaunchDescriptorStatus::STALE);
    }
    LaunchDescriptorRead read;
    read.status_ = LaunchDescriptorStatus::FRESH;
    read.descriptor_ = std::move(*parsed);
    return read;
}

const char *launchDescriptorStatusName(LaunchDescriptorStatus status) {
    switch (status) {
    case LaunchDescriptorStatus::FRESH:
        return "fresh";
    case LaunchDescriptorStatus::MISSING:
        return "missing";
    case LaunchDescriptorStatus::STALE:
        return "stale";
    case LaunchDescriptorStatus::INVALID:
        return "invalid";
    case LaunchDescriptorStatus::UNSUPPORTED_VERSION:
        return "unsupported";
    }
    return "";
}

const char *launchOptionTypeName(LaunchOptionType type) {
    return schemaNameOf(kTypeNames, type);
}

const char *launchOptionScopeName(LaunchOptionScope scope) {
    return schemaNameOf(kScopeNames, scope);
}

} // namespace IRCatalog
