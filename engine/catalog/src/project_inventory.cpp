#include <irreden/ir_catalog.hpp>

#include <irreden/asset/creation_manifest.hpp>
#include <irreden/utility/path_utils.hpp>

#include "catalog_detail.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace IRCatalog {
namespace {

// The launcher project browser's walk limit.
constexpr int kMaxOwnedDepth = 12;

struct ExtensionKind {
    std::string_view extension_;
    ProjectFileKind kind_;
};

constexpr std::array<ExtensionKind, 29> kExtensionKinds{{
    {"md", ProjectFileKind::DOCS},      {"txt", ProjectFileKind::DOCS},
    {"rst", ProjectFileKind::DOCS},     {"lua", ProjectFileKind::SCRIPTS},
    {"json", ProjectFileKind::CONFIG},  {"toml", ProjectFileKind::CONFIG},
    {"ini", ProjectFileKind::CONFIG},   {"yaml", ProjectFileKind::CONFIG},
    {"yml", ProjectFileKind::CONFIG},   {"cpp", ProjectFileKind::SOURCE},
    {"hpp", ProjectFileKind::SOURCE},   {"h", ProjectFileKind::SOURCE},
    {"c", ProjectFileKind::SOURCE},     {"glsl", ProjectFileKind::SOURCE},
    {"metal", ProjectFileKind::SOURCE}, {"py", ProjectFileKind::SOURCE},
    {"cmake", ProjectFileKind::SOURCE}, {"vxs", ProjectFileKind::VOXEL_SET},
    {"png", ProjectFileKind::PNG},      {"wav", ProjectFileKind::DATA},
    {"mp3", ProjectFileKind::DATA},     {"ogg", ProjectFileKind::DATA},
    {"vox", ProjectFileKind::DATA},     {"obj", ProjectFileKind::DATA},
    {"jpg", ProjectFileKind::DATA},     {"jpeg", ProjectFileKind::DATA},
    {"mid", ProjectFileKind::DATA},     {"csv", ProjectFileKind::DATA},
    {"irkv", ProjectFileKind::DATA},
}};

std::optional<ProjectFileKind> extensionKind(std::string_view lowerName) {
    const std::size_t dot = lowerName.rfind('.');
    if (dot == std::string_view::npos || dot + 1 == lowerName.size()) {
        return std::nullopt;
    }
    const std::string_view extension = lowerName.substr(dot + 1);
    for (const unsigned char character : extension) {
        if (!std::isalnum(character)) {
            return std::nullopt;
        }
    }
    for (const auto &entry : kExtensionKinds) {
        if (entry.extension_ == extension) {
            return entry.kind_;
        }
    }
    return std::nullopt;
}

// The launcher's `project.lua` `M.kind`, rule for rule: @p path is
// tool-root-relative, and only its file name is case-folded.
std::optional<ProjectFileKind> launcherKind(std::string_view path) {
    const std::size_t slash = path.rfind('/');
    const std::string name = detail::lowerAscii(
        std::string(slash == std::string_view::npos ? path : path.substr(slash + 1))
    );
    if (name.empty() || name == "claude.md" || name == "agents.md" || name.ends_with(".vxs.json")) {
        return std::nullopt;
    }
    if (name == "cmakelists.txt") {
        return ProjectFileKind::SOURCE;
    }
    if (name.ends_with(".prefab.lua")) {
        return ProjectFileKind::PREFAB;
    }
    if (name == "config.lua" || name == "settings.lua" ||
        (path.ends_with(".lua") && (path.find("/presets/") != std::string_view::npos ||
                                    path.find("/configs/") != std::string_view::npos))) {
        return ProjectFileKind::CONFIG;
    }
    return extensionKind(name);
}

bool hasComponent(const std::filesystem::path &path, std::string_view component) {
    return std::any_of(path.begin(), path.end(), [component](const std::filesystem::path &part) {
        return part == component;
    });
}

// The launcher rule first; a file it leaves unclassified under a `data/`
// directory of @p name is DATA, matching the asset index.
std::optional<ProjectFileKind> classify(std::string_view path, std::string_view name) {
    if (const auto kind = launcherKind(path)) {
        return kind;
    }
    if (hasComponent(std::filesystem::path(std::string(name)).parent_path(), "data")) {
        return ProjectFileKind::DATA;
    }
    return std::nullopt;
}

bool entryExists(const std::filesystem::path &path) {
    std::error_code error;
    return std::filesystem::exists(std::filesystem::symlink_status(path, error));
}

// A directory the owning creation's walk stops at: a nested creation or
// checkout owns itself, and the rest are generated or test trees.
bool isOwnershipBoundary(const std::filesystem::path &directory, std::string_view name, int depth) {
    return name == "build" || name.starts_with("build-") || name == "save_files" ||
           name == "node_modules" || name == "test" || name == "tests" || name == "vendor" ||
           name == "generated" || depth >= kMaxOwnedDepth ||
           entryExists(directory / "creation.json") || entryExists(directory / ".git");
}

const char *originLabel(ProjectFileOrigin origin) {
    switch (origin) {
    case ProjectFileOrigin::OWNED:
        return "an owned file";
    case ProjectFileOrigin::DOC:
        return "a docs entry";
    case ProjectFileOrigin::SHARED:
        return "a shared entry";
    case ProjectFileOrigin::LEGACY_LINK:
        return "a launcher.assets line";
    }
    return "an earlier entry";
}

// The asset index's membership rule for a root-relative `assets/` path:
// voxel sets and prefabs under `assets/voxel/entities/`, prefabs under
// `assets/prefabs/`, outside any directory the index walk skips.
bool isIndexedAssetPath(std::string_view path) {
    const std::filesystem::path relative{std::string(path)};
    const std::filesystem::path parent = relative.parent_path();
    for (const auto &part : parent) {
        if (detail::skipDirectory(part)) {
            return false;
        }
    }
    const std::string name = relative.filename().string();
    const bool prefab = name.ends_with(".prefab.lua");
    if (path.starts_with("assets/voxel/entities/")) {
        return prefab || detail::lowerAscii(relative.extension().string()) == ".vxs";
    }
    return prefab && path.starts_with("assets/prefabs/");
}

std::string_view trimmed(std::string_view line) {
    constexpr std::string_view kSpace = " \t\r\n\f\v";
    const std::size_t first = line.find_first_not_of(kSpace);
    if (first == std::string_view::npos) {
        return {};
    }
    return line.substr(first, line.find_last_not_of(kSpace) - first + 1);
}

std::expected<IRAsset::CreationManifest, IRAsset::ManifestError>
readManifest(const std::filesystem::path &path) {
    const auto text = detail::readText(path);
    if (!text) {
        return std::unexpected(IRAsset::ManifestError{.message_ = "could not read creation.json"});
    }
    return IRAsset::parseCreationManifest(*text);
}

class InventoryBuilder {
  public:
    InventoryBuilder(const std::filesystem::path &toolRoot, const std::filesystem::path &root)
        : m_toolRoot(toolRoot)
        , m_root(root) {}

    void addOwned(const std::filesystem::path &creationDirectory) {
        std::error_code error;
        std::filesystem::recursive_directory_iterator iterator(
            creationDirectory,
            std::filesystem::directory_options::skip_permission_denied,
            error
        );
        const std::filesystem::recursive_directory_iterator end;
        for (; !error && iterator != end; iterator.increment(error)) {
            const auto &entry = *iterator;
            const std::string name = entry.path().filename().string();
            std::error_code entryError;
            if (name.starts_with('.') || entry.is_symlink(entryError)) {
                iterator.disable_recursion_pending();
            } else if (entry.is_directory(entryError)) {
                if (isOwnershipBoundary(entry.path(), name, iterator.depth())) {
                    iterator.disable_recursion_pending();
                }
            } else if (entry.is_regular_file(entryError)) {
                ProjectFile file;
                file.path_ = detail::relativeString(entry.path(), m_toolRoot);
                file.name_ = entry.path().lexically_relative(creationDirectory).generic_string();
                if (const auto kind = classify(file.path_, file.name_)) {
                    file.kind_ = *kind;
                    std::string path = file.path_;
                    m_files.emplace(std::move(path), std::move(file));
                }
            }
        }
    }

    /// Lists @p entry, resolved inside the root, under @p origin; @p key names
    /// it in issues. Returns the listed path, or nullopt when it was refused
    /// or already listed.
    std::optional<std::string>
    addLink(std::string_view entry, ProjectFileOrigin origin, const std::string &key) {
        if (const auto reason = IRUtility::containedPathRejection(entry)) {
            addIssue(std::string(entry), key + ": " + std::string(*reason));
            return std::nullopt;
        }
        const std::string lexical = lexicalPath(entry);
        const auto resolved = IRUtility::resolveContainedPath(m_root, entry);
        if (!resolved) {
            addIssue(lexical, key + " leaves its worktree root");
            return std::nullopt;
        }
        const std::filesystem::path rootRelative = resolved->lexically_relative(m_root);
        std::error_code error;
        if (hasComponent(rootRelative, ".claude") ||
            !std::filesystem::is_regular_file(*resolved, error)) {
            addIssue(lexical, key + " names no file in this worktree root");
            return std::nullopt;
        }

        ProjectFile file;
        file.path_ = detail::relativeString(*resolved, m_toolRoot);
        file.name_ = rootRelative.generic_string();
        file.origin_ = origin;
        const auto kind = classify(file.path_, file.name_);
        if (!kind) {
            addIssue(file.path_, key + " is not a project file type");
            return std::nullopt;
        }
        file.kind_ = *kind;

        const auto found = m_files.find(file.path_);
        if (found != m_files.end()) {
            const bool docInOwnedTree = origin == ProjectFileOrigin::DOC &&
                                        found->second.origin_ == ProjectFileOrigin::OWNED;
            if (!docInOwnedTree) {
                addIssue(file.path_, key + " duplicates " + originLabel(found->second.origin_));
            }
            return std::nullopt;
        }
        std::string path = file.path_;
        m_files.emplace(path, std::move(file));
        return path;
    }

    void addLegacyLinks(std::string_view text) {
        std::size_t lineNumber = 0;
        std::size_t start = 0;
        while (start <= text.size()) {
            std::size_t stop = text.find('\n', start);
            if (stop == std::string_view::npos) {
                stop = text.size();
            }
            ++lineNumber;
            addLegacyLine(trimmed(text.substr(start, stop - start)), lineNumber);
            start = stop + 1;
        }
    }

    void addIssue(std::string path, std::string message) {
        m_issues.push_back({std::move(path), std::move(message)});
    }

    ProjectInventory finish() && {
        ProjectInventory inventory;
        inventory.files_.reserve(m_files.size());
        for (auto &[path, file] : m_files) {
            inventory.files_.push_back(std::move(file));
        }
        inventory.issues_ = std::move(m_issues);
        return inventory;
    }

  private:
    std::string lexicalPath(std::string_view entry) const {
        return (m_root / std::filesystem::path(std::string(entry)))
            .lexically_normal()
            .lexically_relative(m_toolRoot)
            .generic_string();
    }

    // The launcher accepted a sidecar line only when it named an indexed
    // asset, so a refused line stays refused here.
    void addLegacyLine(std::string_view line, std::size_t lineNumber) {
        if (line.empty() || line.front() == '#') {
            return;
        }
        const std::string key = "launcher.assets line " + std::to_string(lineNumber);
        const bool indexed =
            line.starts_with("assets/") && line.find("..") == std::string_view::npos &&
            line.find_first_of(":\\") == std::string_view::npos && isIndexedAssetPath(line);
        const auto resolved =
            indexed ? IRUtility::resolveContainedPath(m_root, line) : std::nullopt;
        if (!resolved ||
            *resolved != (m_root / std::filesystem::path(std::string(line))).lexically_normal()) {
            addIssue(std::string(line), key + " names no indexed asset under assets/");
            return;
        }
        if (const auto path = addLink(line, ProjectFileOrigin::LEGACY_LINK, key)) {
            addIssue(*path, key + " is deprecated: move this path to creation.json \"shared\"");
        }
    }

    const std::filesystem::path &m_toolRoot;
    const std::filesystem::path &m_root;
    std::map<std::string, ProjectFile> m_files;
    std::vector<InventoryIssue> m_issues;
};

} // namespace

ProjectInventory CatalogService::inventory(std::string_view root, std::string_view dir) const {
    if (!IRUtility::isWorktreeRootId(root)) {
        throw std::invalid_argument(
            "catalog root '" + std::string(root) + "' is not a worktree root id"
        );
    }
    const auto resolvedRoot = IRUtility::resolveWorktreeRoot(m_toolRoot, root);
    if (!resolvedRoot) {
        throw std::invalid_argument(
            "catalog root '" + std::string(root) + "' is not a live worktree root"
        );
    }
    const auto creations = IRUtility::resolveContainedPath(*resolvedRoot, "creations");
    const auto directory = IRUtility::resolveContainedPath(m_toolRoot, dir);
    std::error_code error;
    if (!creations || !directory || *directory == *creations ||
        !IRUtility::isWithinDirectory(*creations, *directory) ||
        hasComponent(directory->lexically_relative(*creations), ".claude") ||
        !std::filesystem::is_regular_file(*directory / "creation.json", error)) {
        throw std::invalid_argument(
            "catalog dir '" + std::string(dir) + "' is not a creation under root '" +
            std::string(root) + "'"
        );
    }

    InventoryBuilder builder(m_toolRoot, *resolvedRoot);
    builder.addOwned(*directory);

    const auto manifestPath = *directory / "creation.json";
    const auto manifest = readManifest(manifestPath);
    if (manifest) {
        for (std::size_t index = 0; index < manifest->docs_.size(); ++index) {
            builder.addLink(
                manifest->docs_[index],
                ProjectFileOrigin::DOC,
                "docs[" + std::to_string(index) + "]"
            );
        }
        for (std::size_t index = 0; index < manifest->shared_.size(); ++index) {
            builder.addLink(
                manifest->shared_[index],
                ProjectFileOrigin::SHARED,
                "shared[" + std::to_string(index) + "]"
            );
        }
    } else {
        const auto &failure = manifest.error();
        builder.addIssue(
            detail::relativeString(manifestPath, m_toolRoot),
            "creation.json links were not read: " +
                (failure.path_.empty() ? failure.message_ : failure.path_ + ": " + failure.message_)
        );
    }

    const auto legacy = IRUtility::resolveContainedPath(*directory, "launcher.assets");
    if (legacy && std::filesystem::is_regular_file(*legacy, error)) {
        if (const auto legacyText = detail::readText(*legacy)) {
            builder.addLegacyLinks(*legacyText);
        }
    }
    return std::move(builder).finish();
}

} // namespace IRCatalog
