#include <irreden/ir_catalog.hpp>

#include <gtest/gtest.h>

#include "../common/multi_root_fixture.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

using IRCatalog::ProjectFileKind;
using IRCatalog::ProjectFileOrigin;

using Listing = std::map<std::string, std::pair<ProjectFileKind, ProjectFileOrigin>>;

void writeText(const std::filesystem::path &path, const std::string &text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path);
    ASSERT_TRUE(output) << path;
    output << text;
}

std::string manifest(const std::string &docs, const std::string &shared) {
    return R"json({"version": 1, "name": "Owner", "docs": [)json" + docs +
           R"json(], "shared": [)json" + shared + R"json(], "targets": [{"name": "IROwner"}]})json";
}

Listing listing(const IRCatalog::ProjectInventory &inventory) {
    Listing result;
    for (const auto &file : inventory.files_) {
        result[file.path_] = {file.kind_, file.origin_};
    }
    return result;
}

std::size_t issuesAbout(const IRCatalog::ProjectInventory &inventory, const std::string &path) {
    std::size_t count = 0;
    for (const auto &issue : inventory.issues_) {
        count += issue.path_ == path ? 1 : 0;
    }
    return count;
}

// A temporary tool root with one creation, `creations/demos/owner`, that holds
// a file of every kind, each directory its walk must stop at, and a sibling
// creation whose data it links.
class InventoryTree {
  public:
    explicit InventoryTree(const std::string &name)
        : m_root(std::filesystem::temp_directory_path() / name) {
        std::error_code error;
        std::filesystem::remove_all(m_root, error);
        const auto owner = m_root / "creations/demos/owner";
        for (const char *path :
             {"README.md",         "main.lua",       "CMakeLists.txt",    "CLAUDE.md",
              "configs/level.lua", "src/app.cpp",    "data/table.json",   "data/blob.bin",
              "unknown.xyz",       ".notes.md",      ".hidden/secret.md", "build/out.md",
              "build-mac/out.md",  "test/t.md",      "tests/t.md",        "save_files/s.md",
              "vendor/v.md",       "generated/g.md", "node_modules/n.md", "nested/inner.md",
              "checkout/inner.md"}) {
            writeText(owner / path, "x");
        }
        writeText(owner / "nested/creation.json", "{}");
        writeText(owner / "checkout/.git", "gitdir: /elsewhere\n");
        writeText(m_root / "creations/demos/other/creation.json", "{}");
        writeText(m_root / "creations/demos/other/data/table.csv", "a,b");
        writeText(m_root / "assets/voxel/entities/crate.vxs", "voxels");
        writeText(m_root / "docs/design/x.md", "doc");
        writeText(m_root / "docs/notes.bin", "binary");
        writeManifest(
            R"("docs/design/x.md", "creations/demos/owner/README.md")",
            R"("assets/voxel/entities/crate.vxs", "creations/demos/other/data/table.csv")"
        );
    }

    ~InventoryTree() {
        std::error_code error;
        std::filesystem::remove_all(m_root, error);
    }

    InventoryTree(const InventoryTree &) = delete;
    InventoryTree &operator=(const InventoryTree &) = delete;

    void writeManifest(const std::string &docs, const std::string &shared) const {
        writeText(m_root / "creations/demos/owner/creation.json", manifest(docs, shared));
    }

    const std::filesystem::path &root() const {
        return m_root;
    }

  private:
    std::filesystem::path m_root;
};

constexpr const char *kOwner = "creations/demos/owner";

TEST(CatalogInventoryTest, OwnedFilesAndLinksWithTheirKinds) {
    const InventoryTree tree("ir_catalog_inventory_owned_test");
    const IRCatalog::CatalogService service(tree.root());
    const auto inventory = service.inventory(".", kOwner);

    const Listing expected{
        {"assets/voxel/entities/crate.vxs",
         {ProjectFileKind::VOXEL_SET, ProjectFileOrigin::SHARED}},
        {"creations/demos/other/data/table.csv",
         {ProjectFileKind::DATA, ProjectFileOrigin::SHARED}},
        {"creations/demos/owner/CMakeLists.txt",
         {ProjectFileKind::SOURCE, ProjectFileOrigin::OWNED}},
        {"creations/demos/owner/README.md", {ProjectFileKind::DOCS, ProjectFileOrigin::OWNED}},
        {"creations/demos/owner/configs/level.lua",
         {ProjectFileKind::CONFIG, ProjectFileOrigin::OWNED}},
        {"creations/demos/owner/creation.json",
         {ProjectFileKind::CONFIG, ProjectFileOrigin::OWNED}},
        {"creations/demos/owner/data/blob.bin", {ProjectFileKind::DATA, ProjectFileOrigin::OWNED}},
        {"creations/demos/owner/data/table.json",
         {ProjectFileKind::CONFIG, ProjectFileOrigin::OWNED}},
        {"creations/demos/owner/main.lua", {ProjectFileKind::SCRIPTS, ProjectFileOrigin::OWNED}},
        {"creations/demos/owner/src/app.cpp", {ProjectFileKind::SOURCE, ProjectFileOrigin::OWNED}},
        {"docs/design/x.md", {ProjectFileKind::DOCS, ProjectFileOrigin::DOC}},
    };
    EXPECT_EQ(listing(inventory), expected);
    EXPECT_TRUE(inventory.issues_.empty()) << inventory.issues_.front().message_;

    std::vector<std::string> paths;
    for (const auto &file : inventory.files_) {
        paths.push_back(file.path_);
    }
    EXPECT_TRUE(std::is_sorted(paths.begin(), paths.end()));

    for (const auto &file : inventory.files_) {
        if (file.path_ == "creations/demos/owner/src/app.cpp") {
            EXPECT_EQ(file.name_, "src/app.cpp");
        } else if (file.path_ == "assets/voxel/entities/crate.vxs") {
            EXPECT_EQ(file.name_, "assets/voxel/entities/crate.vxs");
        }
    }
}

TEST(CatalogInventoryTest, MissingDuplicateOwnedAndUnclassifiedLinksAreIssues) {
    const InventoryTree tree("ir_catalog_inventory_links_test");
    tree.writeManifest(
        R"("docs/design/x.md")",
        R"("assets/voxel/entities/crate.vxs", "assets/missing.vxs",
           "assets/voxel/entities/crate.vxs", "creations/demos/owner/main.lua",
           "docs/design/x.md", "docs/notes.bin")"
    );
    const IRCatalog::CatalogService service(tree.root());
    const auto inventory = service.inventory(".", kOwner);
    const auto files = listing(inventory);

    EXPECT_EQ(files.count("assets/missing.vxs"), 0u);
    EXPECT_EQ(issuesAbout(inventory, "assets/missing.vxs"), 1u);

    ASSERT_EQ(files.count("assets/voxel/entities/crate.vxs"), 1u);
    EXPECT_EQ(files.at("assets/voxel/entities/crate.vxs").second, ProjectFileOrigin::SHARED);
    EXPECT_EQ(issuesAbout(inventory, "assets/voxel/entities/crate.vxs"), 1u);

    ASSERT_EQ(files.count("creations/demos/owner/main.lua"), 1u);
    EXPECT_EQ(files.at("creations/demos/owner/main.lua").second, ProjectFileOrigin::OWNED);
    EXPECT_EQ(issuesAbout(inventory, "creations/demos/owner/main.lua"), 1u);

    ASSERT_EQ(files.count("docs/design/x.md"), 1u);
    EXPECT_EQ(files.at("docs/design/x.md").second, ProjectFileOrigin::DOC);
    EXPECT_EQ(issuesAbout(inventory, "docs/design/x.md"), 1u);

    EXPECT_EQ(files.count("docs/notes.bin"), 0u);
    EXPECT_EQ(issuesAbout(inventory, "docs/notes.bin"), 1u);
    EXPECT_EQ(inventory.issues_.size(), 5u);
}

TEST(CatalogInventoryTest, SymlinksAreNeverWalkedAndEscapingLinksAreIssues) {
    const InventoryTree tree("ir_catalog_inventory_symlink_test");
    const auto outside = tree.root().parent_path() / "ir_catalog_inventory_symlink_outside";
    std::error_code error;
    std::filesystem::remove_all(outside, error);
    writeText(outside / "outside.vxs", "outside");
    writeText(tree.root() / "assets/voxel/entities/real.vxs", "voxels");
    const auto owner = tree.root() / kOwner;
    std::filesystem::create_symlink("README.md", owner / "linked.md", error);
    if (error) {
        GTEST_SKIP() << "host cannot create file symlinks: " << error.message();
    }
    std::filesystem::create_directory_symlink(
        tree.root() / "creations/demos/other",
        owner / "linkdir",
        error
    );
    ASSERT_FALSE(error);
    std::filesystem::create_symlink(
        outside / "outside.vxs",
        tree.root() / "assets/escape.vxs",
        error
    );
    ASSERT_FALSE(error);
    std::filesystem::create_symlink(
        "voxel/entities/real.vxs",
        tree.root() / "assets/alias.vxs",
        error
    );
    ASSERT_FALSE(error);
    tree.writeManifest(R"("docs/design/x.md")", R"("assets/escape.vxs", "assets/alias.vxs")");

    const IRCatalog::CatalogService service(tree.root());
    const auto inventory = service.inventory(".", kOwner);
    const auto files = listing(inventory);

    EXPECT_EQ(files.count("creations/demos/owner/linked.md"), 0u);
    EXPECT_EQ(files.count("creations/demos/owner/linkdir/data/table.csv"), 0u);
    EXPECT_EQ(files.count("assets/escape.vxs"), 0u);
    EXPECT_EQ(issuesAbout(inventory, "assets/escape.vxs"), 1u);
    ASSERT_EQ(files.count("assets/voxel/entities/real.vxs"), 1u);
    EXPECT_EQ(files.at("assets/voxel/entities/real.vxs").second, ProjectFileOrigin::SHARED);
    EXPECT_EQ(inventory.issues_.size(), 1u);

    std::filesystem::remove_all(outside, error);
}

TEST(CatalogInventoryTest, LinksResolveInsideTheCreationsOwnWorktree) {
    const IRTest::MultiRootFixture fixture("ir_catalog_inventory_roots_test");
    const auto second = fixture.second();
    writeText(second / "assets/wt.vxs", "worktree");
    writeText(fixture.base() / "assets/base_only.vxs", "base");
    writeText(
        second / "creations/same/creation.json",
        manifest(R"("docs/root.md")", R"("assets/wt.vxs", "assets/base_only.vxs")")
    );
    writeText(
        fixture.base() / "creations/same/creation.json",
        manifest(R"("docs/root.md")", R"(".claude/worktrees/second/assets/wt.vxs")")
    );
    const IRCatalog::CatalogService service(fixture.base());

    const auto worktree =
        service.inventory(".claude/worktrees/second", ".claude/worktrees/second/creations/same");
    const auto worktreeFiles = listing(worktree);
    EXPECT_EQ(worktreeFiles.count(".claude/worktrees/second/docs/root.md"), 1u);
    EXPECT_EQ(worktreeFiles.count(".claude/worktrees/second/assets/wt.vxs"), 1u);
    EXPECT_EQ(worktreeFiles.count("assets/base_only.vxs"), 0u);
    EXPECT_EQ(issuesAbout(worktree, ".claude/worktrees/second/assets/base_only.vxs"), 1u);
    for (const auto &file : worktree.files_) {
        if (file.path_ == ".claude/worktrees/second/assets/wt.vxs") {
            EXPECT_EQ(file.name_, "assets/wt.vxs");
        }
    }

    const auto base = service.inventory(".", "creations/same");
    const auto baseFiles = listing(base);
    EXPECT_EQ(baseFiles.count("docs/root.md"), 1u);
    EXPECT_EQ(baseFiles.count(".claude/worktrees/second/assets/wt.vxs"), 0u);
    EXPECT_EQ(issuesAbout(base, ".claude/worktrees/second/assets/wt.vxs"), 1u);
}

TEST(CatalogInventoryTest, RefusesBadRootsAndDirectories) {
    const IRTest::MultiRootFixture fixture("ir_catalog_inventory_refusal_test");
    writeText(fixture.base() / "creations/plain/main.cpp", "int main() {}");
    const IRCatalog::CatalogService service(fixture.base());
    EXPECT_NO_THROW(service.inventory(".", "creations/same"));
    const std::vector<std::pair<std::string, std::string>> refused{
        {"creations/same", "creations/same"},
        {"..", "creations/same"},
        {".claude/worktrees/missing", "creations/same"},
        {".", ".claude/worktrees/second/creations/same"},
        {".claude/worktrees/second", "creations/same"},
        {".", "../creations/same"},
        {".", "creations"},
        {".", "creations/plain"},
        {".", "creations/absent"},
        {".", "docs"},
    };
    for (const auto &[root, dir] : refused) {
        EXPECT_THROW(service.inventory(root, dir), std::invalid_argument) << root << " " << dir;
    }
}

TEST(CatalogInventoryTest, LegacySidecarLinksIndexedAssetsWithAMigrationIssue) {
    const InventoryTree tree("ir_catalog_inventory_legacy_test");
    writeText(tree.root() / "assets/voxel/entities/sub/hero.prefab.lua", "return {}");
    writeText(tree.root() / "assets/prefabs/tree.prefab.lua", "return {}");
    writeText(tree.root() / "assets/foo.png", "png");
    tree.writeManifest(R"("docs/design/x.md")", "");
    writeText(
        tree.root() / kOwner / "launcher.assets",
        "# shared assets\n"
        "\n"
        "assets/voxel/entities/crate.vxs\n"
        "  assets/voxel/entities/sub/hero.prefab.lua  \r\n"
        "assets/prefabs/tree.prefab.lua\n"
        "assets/foo.png\n"
        "creations/demos/other/data/table.csv\n"
    );

    const IRCatalog::CatalogService service(tree.root());
    const auto inventory = service.inventory(".", kOwner);
    const auto files = listing(inventory);

    for (const char *path :
         {"assets/voxel/entities/crate.vxs",
          "assets/voxel/entities/sub/hero.prefab.lua",
          "assets/prefabs/tree.prefab.lua"}) {
        ASSERT_EQ(files.count(path), 1u) << path;
        EXPECT_EQ(files.at(path).second, ProjectFileOrigin::LEGACY_LINK) << path;
        ASSERT_EQ(issuesAbout(inventory, path), 1u) << path;
    }
    EXPECT_EQ(files.at("assets/voxel/entities/crate.vxs").first, ProjectFileKind::VOXEL_SET);
    EXPECT_EQ(files.at("assets/prefabs/tree.prefab.lua").first, ProjectFileKind::PREFAB);
    EXPECT_EQ(files.count("assets/foo.png"), 0u);
    EXPECT_EQ(issuesAbout(inventory, "assets/foo.png"), 1u);
    EXPECT_EQ(files.count("creations/demos/other/data/table.csv"), 0u);
    EXPECT_EQ(issuesAbout(inventory, "creations/demos/other/data/table.csv"), 1u);
    EXPECT_EQ(inventory.issues_.size(), 5u);
    for (const auto &issue : inventory.issues_) {
        if (issue.path_ == "assets/prefabs/tree.prefab.lua") {
            EXPECT_NE(issue.message_.find("shared"), std::string::npos) << issue.message_;
        }
    }
}

TEST(CatalogInventoryTest, UnparsableManifestKeepsOwnedFilesAndReportsIt) {
    const InventoryTree tree("ir_catalog_inventory_bad_manifest_test");
    writeText(tree.root() / kOwner / "creation.json", R"({"version": 1, "shared": "x"})");
    const IRCatalog::CatalogService service(tree.root());
    const auto inventory = service.inventory(".", kOwner);
    EXPECT_EQ(listing(inventory).count("creations/demos/owner/main.lua"), 1u);
    EXPECT_EQ(issuesAbout(inventory, "creations/demos/owner/creation.json"), 1u);
}

} // namespace
