#ifndef IR_CATALOG_LAUNCH_DESCRIPTOR_H
#define IR_CATALOG_LAUNCH_DESCRIPTOR_H

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// Reader for `<target>.irargs.json`, the IRArgs launch descriptor a build
// writes next to an executable (`irreden_args_descriptor`). It is a build-tree
// record of that executable, trusted only when it validates in full against
// schema v1 and is at least as new as the executable; anything else is
// discarded, never repaired. Schema: docs/design/engine-launcher.md
// "Launch descriptor".
namespace IRCatalog {

enum class LaunchDescriptorStatus {
    FRESH,
    MISSING,
    STALE,
    INVALID,
    UNSUPPORTED_VERSION,
};

enum class LaunchOptionType {
    FLAG,
    INT,
    FLOAT,
    STRING,
    OPTIONAL_INT,
    FLOAT_LIST,
    ENUM,
};

enum class LaunchOptionScope {
    BUILTIN,
    ENGINE,
    TARGET,
};

// FLAG: bool. INT: int64. FLOAT: double. STRING / ENUM: string. FLOAT_LIST:
// `count_` doubles. OPTIONAL_INT has none (monostate).
using LaunchOptionDefault =
    std::variant<std::monostate, bool, std::int64_t, double, std::string, std::vector<double>>;

struct LaunchOption {
    std::string name_;
    std::optional<std::string> alias_;
    LaunchOptionType type_ = LaunchOptionType::FLAG;
    LaunchOptionScope scope_ = LaunchOptionScope::TARGET;
    std::string help_;
    LaunchOptionDefault default_;
    std::int64_t bareDefault_ = 0;     // OPTIONAL_INT
    std::int64_t count_ = 0;           // FLOAT_LIST
    std::vector<std::string> choices_; // ENUM
    bool shadows_ = false;
};

struct LaunchPositional {
    std::string name_;
    std::string help_;
    bool variadic_ = false;
    std::int64_t minCount_ = 0;
};

struct LaunchDescriptor {
    std::string description_;
    std::vector<LaunchOption> options_;
    std::vector<LaunchPositional> positionals_;
};

struct LaunchDescriptorRead {
    LaunchDescriptorStatus status_ = LaunchDescriptorStatus::MISSING;
    // Present only when status_ is FRESH.
    std::optional<LaunchDescriptor> descriptor_;
};

// Classifies the descriptor at @p descriptor against an executable whose
// modification time is @p exeMtime (seconds, as `TargetState::mtime_`).
LaunchDescriptorRead readLaunchDescriptor(const std::filesystem::path &descriptor, double exeMtime);

// Schema spellings: "fresh", "missing", "stale", "invalid", "unsupported".
const char *launchDescriptorStatusName(LaunchDescriptorStatus status);
// Schema spellings: "flag", "int", "float", "string", "optional_int",
// "float_list", "enum".
const char *launchOptionTypeName(LaunchOptionType type);
// Schema spellings: "builtin", "engine", "target".
const char *launchOptionScopeName(LaunchOptionScope scope);

} // namespace IRCatalog

#endif // IR_CATALOG_LAUNCH_DESCRIPTOR_H
