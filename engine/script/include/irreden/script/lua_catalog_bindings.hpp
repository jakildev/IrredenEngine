#ifndef LUA_CATALOG_BINDINGS_H
#define LUA_CATALOG_BINDINGS_H

#include <irreden/ir_catalog.hpp>
#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace IRScript::detail {

inline const char *creationKindName(IRAsset::CreationKind kind) {
    switch (kind) {
    case IRAsset::CreationKind::DEMO:
        return "demo";
    case IRAsset::CreationKind::EDITOR:
        return "editor";
    case IRAsset::CreationKind::GAME:
        return "game";
    case IRAsset::CreationKind::TOOL:
        return "tool";
    case IRAsset::CreationKind::TEST:
        return "test";
    }
    throw std::invalid_argument("unknown creation kind");
}

// An unspecified tier is the empty string.
inline const char *creationTierName(IRAsset::CreationTier tier) {
    switch (tier) {
    case IRAsset::CreationTier::UNSPECIFIED:
        return "";
    case IRAsset::CreationTier::SHOWCASE:
        return "showcase";
    case IRAsset::CreationTier::EXAMPLE:
        return "example";
    case IRAsset::CreationTier::FIXTURE:
        return "fixture";
    case IRAsset::CreationTier::TOOL:
        return "tool";
    }
    throw std::invalid_argument("unknown creation tier");
}

inline const char *assetKindName(IRCatalog::AssetKind kind) {
    switch (kind) {
    case IRCatalog::AssetKind::VOXEL_SET:
        return "voxel_set";
    case IRCatalog::AssetKind::PREFAB:
        return "prefab";
    case IRCatalog::AssetKind::PNG:
        return "png";
    case IRCatalog::AssetKind::DATA:
        return "data";
    }
    throw std::invalid_argument("unknown asset kind");
}

inline const char *projectFileKindName(IRCatalog::ProjectFileKind kind) {
    switch (kind) {
    case IRCatalog::ProjectFileKind::DOCS:
        return "docs";
    case IRCatalog::ProjectFileKind::SCRIPTS:
        return "scripts";
    case IRCatalog::ProjectFileKind::CONFIG:
        return "config";
    case IRCatalog::ProjectFileKind::SOURCE:
        return "source";
    case IRCatalog::ProjectFileKind::VOXEL_SET:
        return "voxel_set";
    case IRCatalog::ProjectFileKind::PREFAB:
        return "prefab";
    case IRCatalog::ProjectFileKind::PNG:
        return "png";
    case IRCatalog::ProjectFileKind::DATA:
        return "data";
    }
    throw std::invalid_argument("unknown project file kind");
}

inline const char *projectFileOriginName(IRCatalog::ProjectFileOrigin origin) {
    switch (origin) {
    case IRCatalog::ProjectFileOrigin::OWNED:
        return "owned";
    case IRCatalog::ProjectFileOrigin::DOC:
        return "doc";
    case IRCatalog::ProjectFileOrigin::SHARED:
        return "shared";
    }
    throw std::invalid_argument("unknown project file origin");
}

inline sol::table stringsToLua(sol::state_view lua, const std::vector<std::string> &strings) {
    sol::table result = lua.create_table(static_cast<int>(strings.size()), 0);
    for (std::size_t index = 0; index < strings.size(); ++index) {
        result[static_cast<lua_Integer>(index + 1)] = strings[index];
    }
    return result;
}

inline sol::table
sourcesToLua(sol::state_view lua, const std::vector<IRAsset::CreationSource> &sources) {
    sol::table result = lua.create_table(static_cast<int>(sources.size()), 0);
    for (std::size_t index = 0; index < sources.size(); ++index) {
        sol::table source = lua.create_table(0, 2);
        source["path"] = sources[index].path_;
        source["note"] = sources[index].note_;
        result[static_cast<lua_Integer>(index + 1)] = source;
    }
    return result;
}

inline sol::table manifestToLua(sol::state_view lua, const IRAsset::CreationManifest &manifest) {
    sol::table result = lua.create_table(0, 12);
    result["version"] = manifest.version_;
    result["name"] = manifest.name_;
    result["description"] = manifest.description_;
    result["group"] = manifest.group_;
    result["tags"] = stringsToLua(lua, manifest.tags_);
    result["kind"] = creationKindName(manifest.kind_);
    result["thumbnail"] = manifest.thumbnail_;
    result["docs"] = stringsToLua(lua, manifest.docs_);
    result["shared"] = stringsToLua(lua, manifest.shared_);
    result["tier"] = creationTierName(manifest.tier_);
    result["source"] = sourcesToLua(lua, manifest.sources_);

    sol::table targets = lua.create_table(static_cast<int>(manifest.targets_.size()), 0);
    for (std::size_t targetIndex = 0; targetIndex < manifest.targets_.size(); ++targetIndex) {
        const auto &target = manifest.targets_[targetIndex];
        sol::table targetTable = lua.create_table(0, 7);
        targetTable["name"] = target.name_;
        targetTable["display"] = target.display_;
        targetTable["description"] = target.description_;
        targetTable["tier"] = creationTierName(IRAsset::effectiveTier(manifest, target));
        targetTable["source"] = sourcesToLua(lua, IRAsset::effectiveSources(manifest, target));
        targetTable["package"] = target.package_;
        sol::table presets = lua.create_table(static_cast<int>(target.presets_.size()), 0);
        for (std::size_t presetIndex = 0; presetIndex < target.presets_.size(); ++presetIndex) {
            sol::table preset = lua.create_table(0, 2);
            preset["name"] = target.presets_[presetIndex].name_;
            preset["args"] = stringsToLua(lua, target.presets_[presetIndex].args_);
            presets[static_cast<lua_Integer>(presetIndex + 1)] = preset;
        }
        targetTable["presets"] = presets;
        targets[static_cast<lua_Integer>(targetIndex + 1)] = targetTable;
    }
    result["targets"] = targets;
    return result;
}

inline sol::table verdictToLua(sol::state_view lua, const IRCatalog::RunVerdict &verdict) {
    sol::table result = lua.create_table(0, 6);
    result["verdict"] = verdict.verdict_;
    result["exe"] = verdict.exe_;
    if (verdict.exit_) {
        result["exit"] = *verdict.exit_;
    }
    if (verdict.signal_) {
        result["signal"] = *verdict.signal_;
    }
    result["argv"] = stringsToLua(lua, verdict.argv_);
    result["at"] = verdict.at_;
    return result;
}

// `{status = "fresh"|..., options = {...}}`; `options` only when fresh. Rows
// use the schema-v1 key names and value types; a null alias is left absent.
inline sol::table
launchDescriptorToLua(sol::state_view lua, const IRCatalog::LaunchDescriptorRead &read) {
    sol::table result = lua.create_table(0, 2);
    result["status"] = IRCatalog::launchDescriptorStatusName(read.status_);
    if (!read.descriptor_) {
        return result;
    }
    const auto &options = read.descriptor_->options_;
    sol::table rows = lua.create_table(static_cast<int>(options.size()), 0);
    for (std::size_t index = 0; index < options.size(); ++index) {
        const auto &option = options[index];
        sol::table row = lua.create_table(0, 10);
        row["name"] = option.name_;
        if (option.alias_) {
            row["alias"] = *option.alias_;
        }
        row["type"] = IRCatalog::launchOptionTypeName(option.type_);
        row["scope"] = IRCatalog::launchOptionScopeName(option.scope_);
        row["help"] = option.help_;
        std::visit(
            [&](const auto &value) {
                using Value = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<Value, std::vector<double>>) {
                    row["default"] = sol::as_table(value);
                } else if constexpr (!std::is_same_v<Value, std::monostate>) {
                    row["default"] = value;
                }
            },
            option.default_
        );
        switch (option.type_) {
        case IRCatalog::LaunchOptionType::OPTIONAL_INT:
            row["bareDefault"] = option.bareDefault_;
            break;
        case IRCatalog::LaunchOptionType::FLOAT_LIST:
            row["count"] = option.count_;
            break;
        case IRCatalog::LaunchOptionType::ENUM:
            row["choices"] = stringsToLua(lua, option.choices_);
            break;
        default:
            break;
        }
        if (option.shadows_) {
            row["shadows"] = true;
        }
        rows[static_cast<lua_Integer>(index + 1)] = row;
    }
    result["options"] = rows;
    return result;
}

inline sol::table catalogToLua(sol::state_view lua, const IRCatalog::Catalog &catalog) {
    sol::table result = lua.create_table(0, 1);
    sol::table creations = lua.create_table(static_cast<int>(catalog.creations_.size()), 0);
    for (std::size_t creationIndex = 0; creationIndex < catalog.creations_.size();
         ++creationIndex) {
        const auto &creation = catalog.creations_[creationIndex];
        sol::table creationTable = lua.create_table(0, 5);
        creationTable["root"] = creation.root_;
        creationTable["dir"] = creation.dir_;
        if (creation.manifest_) {
            creationTable["manifest"] = manifestToLua(lua, *creation.manifest_);
        }
        if (creation.error_) {
            sol::table error = lua.create_table(0, 4);
            error["line"] = creation.error_->line_;
            error["column"] = creation.error_->column_;
            error["path"] = creation.error_->path_;
            error["message"] = creation.error_->message_;
            creationTable["error"] = error;
        }

        sol::table targets = lua.create_table(static_cast<int>(creation.targets_.size()), 0);
        for (std::size_t targetIndex = 0; targetIndex < creation.targets_.size(); ++targetIndex) {
            const auto &target = creation.targets_[targetIndex];
            sol::table targetTable = lua.create_table(0, 9);
            targetTable["name"] = target.name_;
            targetTable["display"] = target.display_;
            targetTable["built"] = target.built_;
            targetTable["rebuildSuggested"] = target.rebuildSuggested_;
            targetTable["exePath"] = target.exePath_;
            targetTable["mtime"] = target.mtime_;
            targetTable["packagePath"] = target.packagePath_;
            targetTable["launchOptions"] = launchDescriptorToLua(lua, target.launchDescriptor_);
            if (target.lastRun_) {
                targetTable["lastRun"] = verdictToLua(lua, *target.lastRun_);
            }
            targets[static_cast<lua_Integer>(targetIndex + 1)] = targetTable;
        }
        creationTable["targets"] = targets;
        creations[static_cast<lua_Integer>(creationIndex + 1)] = creationTable;
    }
    result["creations"] = creations;
    return result;
}

inline sol::table assetIndexToLua(sol::state_view lua, const IRCatalog::AssetIndex &index) {
    sol::table result = lua.create_table(0, 1);
    sol::table entries = lua.create_table(static_cast<int>(index.entries_.size()), 0);
    for (std::size_t indexValue = 0; indexValue < index.entries_.size(); ++indexValue) {
        const auto &entry = index.entries_[indexValue];
        sol::table entryTable = lua.create_table(0, 5);
        entryTable["kind"] = assetKindName(entry.kind_);
        entryTable["path"] = entry.path_;
        entryTable["mtime"] = entry.mtime_;
        sol::table fields = lua.create_table(0, static_cast<int>(entry.fields_.size()));
        for (const auto &[name, value] : entry.fields_) {
            fields[name] = value;
        }
        entryTable["fields"] = fields;
        entryTable["parts"] = stringsToLua(lua, entry.parts_);
        entries[static_cast<lua_Integer>(indexValue + 1)] = entryTable;
    }
    result["entries"] = entries;
    return result;
}

inline sol::table
inventoryToLua(sol::state_view lua, const IRCatalog::ProjectInventory &inventory) {
    sol::table files = lua.create_table(static_cast<int>(inventory.files_.size()), 0);
    for (std::size_t index = 0; index < inventory.files_.size(); ++index) {
        const auto &file = inventory.files_[index];
        sol::table fileTable = lua.create_table(0, 5);
        fileTable["path"] = file.path_;
        fileTable["name"] = file.name_;
        fileTable["kind"] = projectFileKindName(file.kind_);
        fileTable["origin"] = projectFileOriginName(file.origin_);
        fileTable["linked"] = file.origin_ != IRCatalog::ProjectFileOrigin::OWNED;
        files[static_cast<lua_Integer>(index + 1)] = fileTable;
    }
    sol::table issues = lua.create_table(static_cast<int>(inventory.issues_.size()), 0);
    for (std::size_t index = 0; index < inventory.issues_.size(); ++index) {
        sol::table issue = lua.create_table(0, 2);
        issue["path"] = inventory.issues_[index].path_;
        issue["message"] = inventory.issues_[index].message_;
        issues[static_cast<lua_Integer>(index + 1)] = issue;
    }
    sol::table result = lua.create_table(0, 2);
    result["files"] = files;
    result["issues"] = issues;
    return result;
}

inline std::string
option(sol::optional<sol::table> options, const char *name, const char *fallback) {
    if (!options) {
        return fallback;
    }
    sol::object value = (*options)[name];
    if (!value.valid() || value.get_type() == sol::type::lua_nil) {
        return fallback;
    }
    if (value.get_type() != sol::type::string) {
        throw std::invalid_argument(std::string("IRCatalog ") + name + " must be a string");
    }
    return value.as<std::string>();
}

inline std::vector<std::string> rootList(sol::optional<sol::table> options) {
    if (!options) {
        throw std::invalid_argument("IRCatalog.scanRoots expects { roots = { ... } }");
    }
    sol::object value = (*options)["roots"];
    if (!value.valid() || value.get_type() != sol::type::table) {
        throw std::invalid_argument("IRCatalog roots must be a table of strings");
    }
    const sol::table table = value.as<sol::table>();
    std::vector<std::string> roots;
    for (std::size_t index = 1; index <= table.size(); ++index) {
        sol::object entry = table[index];
        if (entry.get_type() != sol::type::string) {
            throw std::invalid_argument("IRCatalog roots must be a table of strings");
        }
        roots.push_back(entry.as<std::string>());
    }
    return roots;
}

inline void bindCatalog(LuaScript &script, const std::filesystem::path &toolRoot) {
    auto service = std::make_shared<IRCatalog::CatalogService>(toolRoot);
    sol::state &lua = script.lua();
    sol::object existing = lua["IRCatalog"];
    if (existing.valid() && existing.get_type() != sol::type::lua_nil &&
        existing.get_type() != sol::type::table) {
        throw std::invalid_argument("IRCatalog must be a table before bindLuaCatalog()");
    }
    sol::table table =
        existing.get_type() == sol::type::table ? existing.as<sol::table>() : lua.create_table();

    table["scan"] =
        statefulLuaFunction([&script, service](sol::optional<sol::table> options) -> sol::table {
            const auto root = option(options, "root", ".");
            const auto buildDir = option(options, "buildDir", "build");
            return catalogToLua(
                sol::state_view{script.lua().lua_state()},
                service->scan(root, buildDir)
            );
        });
    table["roots"] = statefulLuaFunction([&script, service]() -> sol::table {
        return stringsToLua(sol::state_view{script.lua().lua_state()}, service->roots());
    });
    table["scanRoots"] =
        statefulLuaFunction([&script, service](sol::optional<sol::table> options) -> sol::table {
            return catalogToLua(
                sol::state_view{script.lua().lua_state()},
                service->scanRoots(rootList(options))
            );
        });
    table["assets"] =
        statefulLuaFunction([&script, service](sol::optional<sol::table> options) -> sol::table {
            const auto root = option(options, "root", ".");
            return assetIndexToLua(
                sol::state_view{script.lua().lua_state()},
                service->assets(root)
            );
        });
    table["inventory"] =
        statefulLuaFunction([&script, service](sol::optional<sol::table> options) -> sol::table {
            const auto root = option(options, "root", ".");
            const auto dir = option(options, "dir", "");
            if (dir.empty()) {
                throw std::invalid_argument("IRCatalog.inventory expects { dir = <creation dir> }");
            }
            return inventoryToLua(
                sol::state_view{script.lua().lua_state()},
                service->inventory(root, dir)
            );
        });
    lua["IRCatalog"] = table;
}

} // namespace IRScript::detail

#endif // LUA_CATALOG_BINDINGS_H
