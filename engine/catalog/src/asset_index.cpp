#include <irreden/ir_catalog.hpp>

#include <irreden/asset/voxel_set_format.hpp>

#include "catalog_detail.hpp"

#include <algorithm>
#include <filesystem>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace IRCatalog {
namespace {

void readVoxelFields(AssetEntry &entry, const std::filesystem::path &voxelPath) {
    const auto summary = IRAsset::readVoxelSetSummary(voxelPath.string());
    if (!summary.ok()) {
        return;
    }
    const auto &value = summary.value_;
    entry.fields_["mode"] = std::string(IRAsset::voxelSetModeToString(value.mode_));
    entry.fields_["frame_count"] = std::to_string(value.frameCount_);
    if (!value.hasBounds_) {
        entry.fields_["bounds"] = "null";
        return;
    }
    const auto &min = value.boundsMin_;
    const auto &max = value.boundsMax_;
    entry.fields_["bounds"] = "min=" + std::to_string(min.x) + ',' + std::to_string(min.y) + ',' +
                              std::to_string(min.z) + ";max=" + std::to_string(max.x) + ',' +
                              std::to_string(max.y) + ',' + std::to_string(max.z);
}

void readPrefabParts(AssetEntry &entry, const std::filesystem::path &prefabPath) {
    const auto text = detail::readText(prefabPath);
    if (!text) {
        return;
    }
    const std::regex idPattern(R"re(\bid\s*=\s*["']([^"']+)["'])re");
    for (std::sregex_iterator match(text->begin(), text->end(), idPattern), end; match != end;
         ++match) {
        entry.parts_.push_back((*match)[1].str());
    }
    entry.fields_["part_count"] = std::to_string(entry.parts_.size());
}

void addFiles(
    AssetIndex &index,
    const std::filesystem::path &directory,
    const std::filesystem::path &toolRoot,
    AssetKind kind,
    const auto &accept
) {
    std::error_code error;
    std::filesystem::recursive_directory_iterator iterator(
        directory,
        std::filesystem::directory_options::skip_permission_denied,
        error
    );
    const std::filesystem::recursive_directory_iterator end;
    while (!error && iterator != end) {
        const auto &file = *iterator;
        if (file.is_symlink(error)) {
            if (file.is_directory(error)) {
                iterator.disable_recursion_pending();
            }
        } else if (file.is_directory(error) && detail::skipDirectory(file.path())) {
            iterator.disable_recursion_pending();
        } else if (file.is_regular_file(error) && accept(file.path())) {
            AssetEntry entry;
            entry.kind_ = kind;
            entry.path_ = detail::relativeString(file.path(), toolRoot);
            entry.mtime_ = detail::modifiedTime(file.path());
            if (kind == AssetKind::VOXEL_SET) {
                readVoxelFields(entry, file.path());
            } else if (kind == AssetKind::PREFAB) {
                readPrefabParts(entry, file.path());
            }
            index.entries_.push_back(std::move(entry));
        }
        iterator.increment(error);
    }
}

bool hasExtension(const std::filesystem::path &path, std::string_view extension) {
    std::string actual = path.extension().string();
    std::transform(actual.begin(), actual.end(), actual.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return actual == extension;
}

} // namespace

AssetIndex CatalogService::assets(std::string_view root) const {
    const auto resolvedRoot = resolve(root, "root");
    AssetIndex index;

    const auto entities = resolvedRoot / "assets" / "voxel" / "entities";
    addFiles(index, entities, m_toolRoot, AssetKind::VOXEL_SET, [](const auto &path) {
        return hasExtension(path, ".vxs");
    });
    addFiles(index, entities, m_toolRoot, AssetKind::PREFAB, [](const auto &path) {
        return path.filename().string().ends_with(".prefab.lua");
    });

    const auto prefabs = resolvedRoot / "assets" / "prefabs";
    addFiles(index, prefabs, m_toolRoot, AssetKind::PREFAB, [](const auto &path) {
        return path.filename().string().ends_with(".prefab.lua");
    });

    const auto creations = resolvedRoot / "creations";
    std::error_code error;
    std::filesystem::recursive_directory_iterator iterator(
        creations,
        std::filesystem::directory_options::skip_permission_denied,
        error
    );
    const std::filesystem::recursive_directory_iterator end;
    while (!error && iterator != end) {
        const auto &entry = *iterator;
        const bool isDirectory = entry.is_directory(error);
        if (entry.is_symlink(error)) {
            if (isDirectory) {
                iterator.disable_recursion_pending();
            }
        } else if (isDirectory && detail::skipDirectory(entry.path())) {
            iterator.disable_recursion_pending();
        } else if (isDirectory && entry.path().filename() == "data") {
            addFiles(index, entry.path(), m_toolRoot, AssetKind::DATA, [](const auto &) {
                return true;
            });
            iterator.disable_recursion_pending();
        } else if (
            isDirectory && entry.path().filename() == "references" &&
            entry.path().parent_path().filename() == "test"
        ) {
            addFiles(index, entry.path(), m_toolRoot, AssetKind::PNG, [](const auto &path) {
                return hasExtension(path, ".png");
            });
            iterator.disable_recursion_pending();
        } else if (
            isDirectory && entry.path().filename() == "screenshots" &&
            entry.path().parent_path().filename() == "save_files"
        ) {
            addFiles(index, entry.path(), m_toolRoot, AssetKind::PNG, [](const auto &path) {
                return hasExtension(path, ".png");
            });
            iterator.disable_recursion_pending();
        }
        iterator.increment(error);
    }

    for (const auto &directory :
         {resolvedRoot / "test" / "references", resolvedRoot / "save_files" / "screenshots"}) {
        addFiles(index, directory, m_toolRoot, AssetKind::PNG, [](const auto &path) {
            return hasExtension(path, ".png");
        });
    }

    std::sort(
        index.entries_.begin(),
        index.entries_.end(),
        [](const auto &left, const auto &right) {
            if (left.kind_ != right.kind_) {
                return left.kind_ < right.kind_;
            }
            return left.path_ < right.path_;
        }
    );
    return index;
}

} // namespace IRCatalog
