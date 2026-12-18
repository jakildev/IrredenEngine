#ifndef IR_CATALOG_PROJECT_INVENTORY_H
#define IR_CATALOG_PROJECT_INVENTORY_H

#include <cstdint>
#include <string>
#include <vector>

namespace IRCatalog {

/// The launcher's file buckets. Lua names: `docs`, `scripts`, `config`,
/// `source`, `voxel_set`, `prefab`, `png`, `data`.
enum class ProjectFileKind : std::uint8_t {
    DOCS = 0,
    SCRIPTS,
    CONFIG,
    SOURCE,
    VOXEL_SET,
    PREFAB,
    PNG,
    DATA,
};

/// Why a file belongs to the inventory, in precedence order: a file reached
/// two ways is listed once under the earliest origin.
enum class ProjectFileOrigin : std::uint8_t {
    OWNED = 0,   ///< under the creation's directory, inside its boundary
    DOC,         ///< a `creation.json` `docs` entry outside the owned set
    SHARED,      ///< a `creation.json` `shared` entry
    LEGACY_LINK, ///< a line of the deprecated `launcher.assets` sidecar
};

struct ProjectFile {
    /// Tool-root-relative, `/`-separated.
    std::string path_;
    /// Creation-relative for an OWNED file, root-relative for a linked one.
    std::string name_;
    ProjectFileKind kind_ = ProjectFileKind::DATA;
    ProjectFileOrigin origin_ = ProjectFileOrigin::OWNED;
};

/// A link that was refused or needs the author's attention. `path_` is
/// tool-root-relative when the entry could be placed under the root, else
/// the entry as written.
struct InventoryIssue {
    std::string path_;
    std::string message_;
};

/// Files sorted by `path_`; issues in manifest order (docs, shared, then the
/// legacy sidecar).
struct ProjectInventory {
    std::vector<ProjectFile> files_;
    std::vector<InventoryIssue> issues_;
};

} // namespace IRCatalog

#endif // IR_CATALOG_PROJECT_INVENTORY_H
