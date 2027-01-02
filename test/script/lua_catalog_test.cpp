#include <irreden/script/lua_script.hpp>

#include <gtest/gtest.h>

#include "test_paths.hpp"

#include "../common/scoped_temp_dir.hpp"

#include "../common/multi_root_fixture.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

const std::filesystem::path kFixtureRoot = std::filesystem::path(IR_CATALOG_FIXTURE_ROOT) / "root";

void expectLuaError(
    IRScript::LuaScript &script, const std::string &source, const std::string &message
) {
    try {
        script.lua().safe_script(source);
        FAIL() << "expected Lua error containing: " << message;
    } catch (const sol::error &error) {
        EXPECT_NE(std::string(error.what()).find(message), std::string::npos) << error.what();
    }
}

TEST(LuaCatalogTest, MirrorsCatalogAndAssetFields) {
    IRScript::LuaScript script;
    script.bindLuaCatalog(kFixtureRoot);

    const auto result = script.lua().safe_script(R"lua(
        local catalog = IRCatalog.scan{}
        assert(#catalog.creations == 3)
        local valid, invalid, unsorted
        for _, creation in ipairs(catalog.creations) do
            if creation.manifest and creation.manifest.name == "Fixture creation" then
                valid = creation
            elseif creation.error then
                invalid = creation
            else
                unsorted = creation
            end
        end
        assert(valid and invalid and unsorted)
        assert(valid.root == ".")
        assert(valid.dir == "creations/demos/valid")
        assert(valid.manifest.version == 1)
        assert(valid.manifest.name == "Fixture creation")
        assert(valid.manifest.description == "Catalog fixture")
        assert(valid.manifest.group == "tests/catalog")
        assert(valid.manifest.tags[1] == "fixture")
        assert(valid.manifest.kind == "test")
        assert(valid.manifest.tags[2] == "catalog")
        assert(valid.manifest.thumbnail == "creations/demos/valid/thumbnail.png")
        assert(valid.manifest.docs[1] == "docs/design/x.md")
        assert(#valid.manifest.shared == 1)
        assert(valid.manifest.shared[1] == "assets/voxel/entities/crate.vxs")
        assert(valid.manifest.targets[1].name == "IRFixtureBuilt")
        assert(valid.manifest.targets[1].display == "Built fixture")
        assert(valid.manifest.targets[1].description == "Has a fake executable")
        assert(valid.manifest.targets[1].presets[1].name == "Interactive")
        assert(valid.manifest.targets[1].presets[1].args[1] == "--fixture")
        assert(valid.manifest.targets[2].name == "IRFixtureMissing")
        assert(valid.manifest.targets[2].display == "Missing fixture")
        assert(valid.manifest.targets[2].description == "")
        assert(#valid.manifest.targets[2].presets == 0)
        assert(valid.manifest.targets[1].package == false)
        assert(valid.targets[1].name == "IRFixtureBuilt")
        assert(valid.targets[1].display == "Built fixture")
        assert(valid.targets[1].built == true)
        assert(valid.targets[1].exePath == "build/creations/demos/valid/IRFixtureBuilt.exe")
        assert(valid.targets[1].mtime > 0)
        assert(valid.targets[1].lastRun.verdict == "CLEAN")
        assert(valid.targets[1].lastRun.exe == "IRFixtureBuilt")
        assert(valid.targets[1].lastRun.exit == 0)
        assert(valid.targets[1].lastRun.signal == nil)
        assert(valid.targets[1].lastRun.argv[1] == "IRFixtureBuilt")
        assert(valid.targets[1].lastRun.argv[2] == "--fixture")
        assert(valid.targets[1].lastRun.at == "2026-10-17T12:00:00Z")
        assert(valid.targets[1].packagePath == "")
        assert(valid.targets[2].name == "IRFixtureMissing")
        assert(valid.targets[2].display == "Missing fixture")
        assert(valid.targets[2].built == false)
        assert(valid.targets[2].rebuildSuggested == false)
        assert(valid.targets[2].exePath == "")
        assert(valid.targets[2].mtime == 0)
        assert(valid.targets[2].lastRun == nil)

        assert(invalid.root == ".")
        assert(invalid.dir == "creations/demos/invalid")
        assert(invalid.manifest == nil)
        assert(invalid.error.line == 5)
        assert(invalid.error.column == 14)
        assert(invalid.error.path == "targets[0].name")
        assert(type(invalid.error.message) == "string" and #invalid.error.message > 0)
        assert(#invalid.targets == 0)

        assert(unsorted.root == ".")
        assert(unsorted.dir == "creations/demos/unsorted")
        assert(unsorted.manifest == nil)
        assert(unsorted.error == nil)
        assert(#unsorted.targets == 0)

        local assets = IRCatalog.assets{}
        local voxel, prefab, png, data
        for _, asset in ipairs(assets.entries) do
            if asset.kind == "voxel_set" then
                voxel = asset
            elseif asset.kind == "prefab" then
                prefab = asset
            elseif asset.kind == "png" then
                png = asset
            elseif asset.kind == "data" then
                data = asset
            end
        end
        assert(voxel and prefab and png and data)
        assert(voxel.path == "assets/voxel/entities/crate.vxs")
        assert(voxel.mtime > 0)
        assert(voxel.fields.mode == "DENSE")
        assert(voxel.fields.frame_count == "6")
        assert(voxel.fields.bounds == "min=0,1,2;max=3,4,5")
        assert(#voxel.parts == 0)
        assert(prefab.path == "assets/voxel/entities/composite.prefab.lua")
        assert(prefab.mtime > 0)
        assert(prefab.fields.part_count == "2")
        assert(prefab.parts[1] == "stem" and prefab.parts[2] == "crown")
        assert(png.path == "test/references/fixture.png")
        assert(png.mtime > 0 and next(png.fields) == nil and #png.parts == 0)
        assert(data.path == "creations/demos/valid/data/readme.txt")
        assert(data.mtime > 0 and next(data.fields) == nil and #data.parts == 0)
    )lua");
    ASSERT_TRUE(result.valid()) << sol::error(result).what();
}

TEST(LuaCatalogTest, MirrorsPackageFlagAndArchivePath) {
    const IRTest::ScopedTempDir tempDir("lua-catalog-package");
    const auto base = tempDir.path();
    std::error_code error;
    std::filesystem::create_directories(base / "creations/demos/packaged", error);
    ASSERT_FALSE(error);
    std::filesystem::create_directories(base / "build", error);
    ASSERT_FALSE(error);
    std::ofstream(base / "creations/demos/packaged/creation.json") << R"json({
  "version": 1,
  "name": "Packaged",
  "targets": [{"name": "IRPack", "package": true}, {"name": "IRPlain"}]
})json";
    std::ofstream(base / "build/IRPack-linux-x86_64.zip") << "zip";
    std::ofstream(base / "build/IRPlain-linux-x86_64.zip") << "zip";

    IRScript::LuaScript script;
    script.bindLuaCatalog(base);
    const auto result = script.lua().safe_script(R"lua(
        local creation = IRCatalog.scan{}.creations[1]
        assert(creation.dir == "creations/demos/packaged")
        assert(creation.manifest.targets[1].package == true)
        assert(creation.manifest.targets[2].package == false)
        assert(creation.targets[1].packagePath == "build/IRPack-linux-x86_64.zip")
        assert(creation.targets[2].packagePath == "")
    )lua");
    EXPECT_TRUE(result.valid()) << sol::error(result).what();

}

TEST(LuaCatalogTest, MirrorsTierAndSourceWithTargetOverrides) {
    const IRTest::ScopedTempDir tempDir("lua-catalog-tier");
    const auto base = tempDir.path();
    std::error_code error;
    std::filesystem::create_directories(base / "creations/demos/tiered", error);
    ASSERT_FALSE(error);
    std::filesystem::create_directories(base / "creations/demos/plain", error);
    ASSERT_FALSE(error);
    std::ofstream(base / "creations/demos/tiered/creation.json") << R"json({
  "version": 1,
  "name": "Tiered",
  "tier": "showcase",
  "source": [{"path": "creations/demos/tiered/main.cpp", "note": "Entry point"}],
  "targets": [
    {"name": "IRInherits"},
    {"name": "IROverrides", "tier": "fixture",
     "source": [{"path": "creations/demos/tiered/probe.cpp", "note": "Probe"}]}
  ]
})json";
    std::ofstream(base / "creations/demos/plain/creation.json") << R"json({
  "version": 1,
  "name": "Plain",
  "targets": [{"name": "IRPlain"}]
})json";

    IRScript::LuaScript script;
    script.bindLuaCatalog(base);
    const auto result = script.lua().safe_script(R"lua(
        local byName = {}
        for _, creation in ipairs(IRCatalog.scan{}.creations) do
            byName[creation.manifest.name] = creation.manifest
        end
        local tiered = byName.Tiered
        assert(tiered.tier == "showcase")
        assert(#tiered.source == 1)
        assert(tiered.source[1].path == "creations/demos/tiered/main.cpp")
        assert(tiered.source[1].note == "Entry point")
        assert(tiered.targets[1].tier == "showcase")
        assert(tiered.targets[1].source[1].path == "creations/demos/tiered/main.cpp")
        assert(tiered.targets[2].tier == "fixture")
        assert(#tiered.targets[2].source == 1)
        assert(tiered.targets[2].source[1].path == "creations/demos/tiered/probe.cpp")
        assert(tiered.targets[2].source[1].note == "Probe")
        local plain = byName.Plain
        assert(plain.tier == "" and plain.targets[1].tier == "")
        assert(#plain.source == 0 and #plain.targets[1].source == 0)
    )lua");
    EXPECT_TRUE(result.valid()) << sol::error(result).what();
}

TEST(LuaCatalogTest, MirrorsLaunchDescriptorStatusAndOptions) {
    const IRTest::ScopedTempDir tempDir("lua-catalog-descriptor");
    const auto base = tempDir.path();
    std::error_code error;
    std::filesystem::create_directories(base / "creations/demos/described", error);
    ASSERT_FALSE(error);
    std::filesystem::create_directories(base / "build", error);
    ASSERT_FALSE(error);
    std::ofstream(base / "creations/demos/described/creation.json") << R"json({
  "version": 1,
  "name": "Described",
  "targets": [{"name": "IRDescribed"}, {"name": "IRUnbuilt"}]
})json";
    const auto executable = base / "build/IRDescribed.exe";
    std::ofstream(executable) << "exe";
    std::filesystem::permissions(
        executable,
        std::filesystem::perms::owner_exec,
        std::filesystem::perm_options::add,
        error
    );
    ASSERT_FALSE(error);
    const auto descriptor = base / "build/IRDescribed.irargs.json";
    std::ofstream(descriptor) << R"json({"format":"irargs","version":1,"description":"",
"options":[
{"name":"--help","alias":"-h","type":"flag","scope":"builtin","help":"Help","default":false},
{"name":"--zoom","alias":null,"type":"float","scope":"target","help":"Zoom","default":1.5},
{"name":"--auto-screenshot","alias":null,"type":"optional_int","scope":"engine","help":"Shot","bareDefault":10},
{"name":"--sweep","alias":null,"type":"float_list","scope":"target","help":"Sweep","count":2,"default":[0,0]},
{"name":"--window-mode","alias":null,"type":"enum","scope":"engine","help":"Mode","default":"normal","choices":["normal","hidden"]},
{"name":"--auto-profile","alias":null,"type":"flag","scope":"target","help":"Profile","default":false,"shadows":true}
],"positionals":[]})json";
    std::filesystem::last_write_time(
        descriptor,
        std::filesystem::last_write_time(executable) + std::chrono::seconds(5)
    );

    IRScript::LuaScript script;
    script.bindLuaCatalog(base);
    const auto result = script.lua().safe_script(R"lua(
        local targets = IRCatalog.scan{}.creations[1].targets
        local described = targets[1].launchOptions
        assert(described.status == "fresh")
        local options = described.options
        assert(#options == 6)
        assert(options[1].name == "--help" and options[1].alias == "-h")
        assert(options[1].scope == "builtin" and options[1].type == "flag")
        assert(options[1].default == false)
        assert(options[2].alias == nil and options[2].default == 1.5)
        assert(options[3].type == "optional_int" and options[3].bareDefault == 10)
        assert(options[3].default == nil)
        assert(options[4].count == 2 and #options[4].default == 2)
        assert(options[5].default == "normal" and options[5].choices[2] == "hidden")
        assert(options[6].shadows == true and options[5].shadows == nil)
        assert(targets[2].launchOptions.status == "missing")
        assert(targets[2].launchOptions.options == nil)
    )lua");
    EXPECT_TRUE(result.valid()) << sol::error(result).what();

}

TEST(LuaCatalogTest, MirrorsRootsAndScanRoots) {
    const IRTest::MultiRootFixture fixture("ir_lua_catalog_roots_test");
    IRScript::LuaScript script;
    script.bindLuaCatalog(fixture.base());
    const auto result = script.lua().safe_script(R"lua(
        local roots = IRCatalog.roots()
        assert(#roots == 2 and roots[1] == "." and roots[2] == ".claude/worktrees/second")
        local catalog = IRCatalog.scanRoots{ roots = roots }
        assert(#catalog.creations == 2)
        local base, second = catalog.creations[1], catalog.creations[2]
        assert(base.root == "." and base.dir == "creations/same")
        assert(second.root == ".claude/worktrees/second")
        assert(second.dir == ".claude/worktrees/second/creations/same")
        assert(second.manifest.docs[1] == ".claude/worktrees/second/docs/root.md")
        assert(base.targets[1].name == second.targets[1].name)
        assert(base.targets[1].lastRun.verdict == "CLEAN")
        assert(second.targets[1].lastRun.verdict == "CRASH")
        assert(second.targets[1].exePath == ".claude/worktrees/second/build/IRSameTarget.exe")
    )lua");
    EXPECT_TRUE(result.valid()) << sol::error(result).what();

    expectLuaError(script, "IRCatalog.scanRoots{}", "roots must be a table of strings");
    expectLuaError(script, "IRCatalog.scanRoots{ roots = { 1 } }", "roots must be a table");
    expectLuaError(
        script,
        "IRCatalog.scanRoots{ roots = { 'creations/same' } }",
        "is not a worktree root id"
    );
}

TEST(LuaCatalogTest, RefusesEscapingPathsBeforeScanning) {
    const IRTest::ScopedTempDir tempDir("lua-catalog-path");
    const auto base = tempDir.path();
    const auto root = base / "root";
    const auto sibling = base / "root2";
    const auto outside = base / "outside";
    std::error_code error;
    std::filesystem::create_directories(root, error);
    ASSERT_FALSE(error);
    std::filesystem::create_directories(sibling, error);
    ASSERT_FALSE(error);
    std::filesystem::create_directories(outside, error);
    ASSERT_FALSE(error);
    std::filesystem::create_directory_symlink(outside, root / "escape", error);
    if (error) {
        const std::string message = error.message();
        GTEST_SKIP() << "host cannot create directory symlinks: " << message;
    }
    std::filesystem::create_directory_symlink(sibling, root / "sibling", error);
    ASSERT_FALSE(error);

    IRScript::LuaScript script;
    script.bindLuaCatalog(root);

    script.lua()["absoluteRoot"] = root.string();
    expectLuaError(
        script,
        "return IRCatalog.scan{root = absoluteRoot}",
        "catalog root must stay under the tool root"
    );
    expectLuaError(
        script,
        "return IRCatalog.scan{buildDir = absoluteRoot}",
        "catalog buildDir must stay under the tool root"
    );
    expectLuaError(script, "return IRCatalog.scan{root = '../root'}", "catalog root must stay");
    expectLuaError(
        script,
        "return IRCatalog.scan{buildDir = '../x'}",
        "catalog buildDir must stay"
    );
    expectLuaError(script, "return IRCatalog.scan{root = 'escape'}", "catalog root must stay");
    expectLuaError(script, "return IRCatalog.scan{root = 'sibling'}", "catalog root must stay");

}

TEST(LuaCatalogTest, MirrorsProjectInventory) {
    IRScript::LuaScript script;
    script.bindLuaCatalog(kFixtureRoot);
    const auto result = script.lua().safe_script(R"lua(
        local inventory = IRCatalog.inventory{ dir = "creations/demos/valid" }
        local kinds = { docs = true, scripts = true, config = true, source = true,
            voxel_set = true, prefab = true, png = true, data = true }
        local byPath = {}
        for _, file in ipairs(inventory.files) do
            assert(kinds[file.kind], file.kind)
            byPath[file.path] = file
        end
        assert(#inventory.files == 5)
        assert(#inventory.issues == 0)
        local shared = byPath["assets/voxel/entities/crate.vxs"]
        assert(shared.kind == "voxel_set" and shared.origin == "shared" and shared.linked == true)
        assert(shared.name == "assets/voxel/entities/crate.vxs")
        local doc = byPath["docs/design/x.md"]
        assert(doc.kind == "docs" and doc.origin == "doc" and doc.linked == true)
        local manifest = byPath["creations/demos/valid/creation.json"]
        assert(manifest.kind == "config" and manifest.origin == "owned" and manifest.linked == false)
        assert(manifest.name == "creation.json")
        assert(byPath["creations/demos/valid/thumbnail.png"].kind == "png")
        assert(byPath["creations/demos/valid/data/readme.txt"].kind == "docs")
        assert(byPath["creations/demos/valid/test/references/reference.png"] == nil)

        local same = IRCatalog.inventory{ root = ".", dir = "creations/demos/valid" }
        assert(#same.files == #inventory.files)
    )lua");
    ASSERT_TRUE(result.valid()) << sol::error(result).what();

    expectLuaError(script, "IRCatalog.inventory{}", "expects { dir = <creation dir> }");
    expectLuaError(
        script,
        "IRCatalog.inventory{ dir = 'creations/demos/unsorted' }",
        "is not a creation under root"
    );
    expectLuaError(
        script,
        "IRCatalog.inventory{ root = 'creations', dir = 'creations/demos/valid' }",
        "is not a worktree root id"
    );
}

TEST(LuaCatalogTest, UnboundStateHasNoCatalogTable) {
    IRScript::LuaScript script;
    const auto result = script.lua().safe_script("return IRCatalog == nil");
    ASSERT_TRUE(result.valid()) << sol::error(result).what();
    EXPECT_TRUE(result.get<bool>());
}

} // namespace
