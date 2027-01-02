// IRLauncher — browses, builds and runs the creations of the checkout it was
// built from and of the worktrees configured beside it. `main.lua` builds the
// whole UI from the engine's IRGui, IRCatalog, IREngine.spawnTool / handOff
// and IRSave surfaces; this file only composes the pipelines, fixes the tool
// root, binds the launcher-local `IRLauncher` table and, under
// `--gui-session <name>`, the `IRTest` report table plus the scripted shot
// table that session asserts against.
//
// The tool root (the base) is IR_LAUNCHER_ROOT, set once before any script
// runs. Nothing on the command line moves it: `--catalog-root` changes only
// the source of a read-only catalog scan, whose rows still run in the base.
// Process work runs in the active root, which only `IRLauncher.selectRoot`
// changes, and only to a root fresh discovery reports under the base. The one
// exception is the multi_root and run_freshness sessions, whose base is a tree
// each generates under the run directory, chosen by the compiled session enum
// alone.
//
// The checkout_follow session generates its base under the same rule.
//
// `--supervised` is passed only by `ir-launcher`, which reads
// kUpdateRequestedExit from this process as "update me and relaunch".
// It names the file in which it reports the update that runs behind this window
// in kSupervisorStatusEnv; main.lua polls that file (scripts/update_status.lua).
// `--update-failed` is the banner without a status file. It also names its
// report on the nested checkouts and the file a branch switch is asked for in
// (scripts/checkouts.lua); this process never runs git.
//
// Sessions (python3 scripts/gui-verify.py IRLauncher -- --gui-session <name>
// --catalog-root creations/launcher/test/fixture_root):
//   * catalog_tree — the default tree with the perf fixture, a
//     fold, a filter that narrows the tree to one creation, `/` focusing the
//     filter with no click, the fixtures button, and a source row opening in
//     the stub editor.
//   * details_build — Build on the fixture's stub target streams the stub
//     tool's three lines into the log and reports exit 0; the project
//     browser previews the one file that creation owns.
//   * details_package — the package-enabled stub target shows one PACKAGE
//     control and no archive; PACKAGE builds `IRLauncherStubPackage` through
//     the stub, and the rescan finds and shows the archive it wrote. A target
//     without `package` shows no control.
//   * run_hand_off — Run hands off to IRLuaWidgetsDemo's screenshot take
//     (built in <root>/build first) and shows its CLEAN verdict. The fixture
//     root has no engine sources, so the demo is never marked Rebuild.
//   * settings_roundtrip — with only a stub `code` on PATH, opening settings
//     falls back from the missing `cursor` to `code`; the editor entry and a
//     favourite then survive a save, a local change and a revert from disk.
//   * asset_preview — voxel and PNG previews replace each other without
//     leaking entities, while oversize assets stay guarded.
//   * thumbnail_chain — generated thumbnail data flows through the launcher
//     fixture without losing its asset association.
//   * dockspace_roundtrip — splitter resize, persistence, revert and panel
//     docking reflow every zone while a live voxel preview remains attached.
//   * layout_close, then layout_reopen in a second process — a dragged splitter
//     survives a close without a Save, and an unsaved favourite does not. Any
//     scripted run between the two clears the store they share.
//   * update_status — the supervisor's skipped, failed, ready and current
//     status files: the first two name the installed revision and say it is
//     behind, ready turns Update into Restart, current shows no row.
//   * checkout_switch — over a committed report of four checkouts, the header
//     names each with its branch and one click opens its branches, newest
//     first; a checkout with local changes offers no switch and says why;
//     Switch asks for exactly the row chosen and Default for origin's default
//     branch, which is past the listed ones; Settings still leads to the page.
//   * checkout_overflow — over a committed report of 45 checkouts, more than the
//     header's rows hold, the first and the last page name their checkouts and
//     branches, and a click on a name there opens that checkout's branches.
//   * checkout_follow (no --catalog-root) — over a generated base with one
//     nested checkout, a report of a new revision replaces that checkout's
//     creation in the tree, and Build and Run then act on the new one.
//   * multi_root (no --catalog-root) — over a generated base and worktree
//     `.claude/worktrees/second`: discovery skips the invalid candidates, the
//     settings panel adds the worktree, the root groups and the picker
//     appear, a picker switch changes the active root and its asset index in
//     the same process, Build / Run / Package run in each creation's own
//     checkout, the project browser previews the worktree's own linked doc,
//     root-qualified presets and roots survive a save and revert,
//     and once the worktree is deleted its stale selection launches nothing.
//   * run_freshness (no --catalog-root) — over a generated base with fixed file
//     times: Run on a current target calls only the run tool, Run on an
//     out-of-date one builds once and then runs with the chosen arguments,
//     Enter on one whose build fails runs nothing, and a run the loader
//     stopped names the library in the result label.

#include "session_shots.hpp"
#include "session_targets.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_platform.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/input/systems/system_hitbox_mouse_test_gui.hpp>
#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/voxel/components/component_voxel_set_lua.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/layout.hpp>
#include <irreden/render/components/component_window_sized_gui.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/systems/system_sync_viewport_subjects.hpp>
#include <irreden/render/systems/system_viewport_to_framebuffer.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_layout_compute.hpp>
#include <irreden/render/systems/system_widget_apply_checkbox.hpp>
#include <irreden/render/systems/system_widget_render_checkbox.hpp>
#include <irreden/render/systems/system_widget_apply_dropdown.hpp>
#include <irreden/render/systems/system_widget_apply_text_input.hpp>
#include <irreden/render/systems/system_widget_input.hpp>
#include <irreden/render/systems/system_widget_input_panel_drag.hpp>
#include <irreden/render/systems/system_widget_input_splitter.hpp>
#include <irreden/render/systems/system_widget_lua_dispatch.hpp>
#include <irreden/render/systems/system_widget_render_button.hpp>
#include <irreden/render/systems/system_widget_render_dropdown.hpp>
#include <irreden/render/systems/system_widget_render_label.hpp>
#include <irreden/render/systems/system_widget_render_image.hpp>
#include <irreden/render/systems/system_widget_render_panel.hpp>
#include <irreden/render/systems/system_widget_render_dock_preview.hpp>
#include <irreden/render/systems/system_widget_render_splitter.hpp>
#include <irreden/render/systems/system_widget_render_text_input.hpp>
#include <irreden/script/lua_bindings_default.hpp>
#include <irreden/script/lua_catalog_bindings.hpp>
#include <irreden/script/lua_widget_bindings.hpp>
#include <irreden/utility/file_utils.hpp>
#include <irreden/utility/path_utils.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <list>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <fmt/chrono.h>
#include <fmt/format.h>

namespace IRLauncher {

/// The exit code `ir-launcher` treats as an update request. Kept apart from
/// 0, 1, 2, ir-run's 75 and 76, and the signal range from 128 up.
constexpr int kUpdateRequestedExit = 86;
/// The exit code it treats as "switch a nested checkout", given a request file.
constexpr int kCheckoutSwitchExit = 87;

namespace {

IRSystem::SystemId g_dispatchId = IRSystem::kNullSystemId;
int g_exitCode = 0;
int g_autoWarmupFrames = 0;
Session g_session = Session::NONE;
// The update_status session's shot, which picks its status fixture.
int g_updateStatusShot = 0;

// Values main.lua reports through IRTest.report, read by the shot assertions.
std::unordered_map<std::string, std::string> g_reports;

Session parseSession(const std::string &name) {
    return static_cast<Session>(std::ranges::find(kSessionNames, name) - std::begin(kSessionNames));
}

void setEnvVar(const char *name, const char *value) {
#if defined(_WIN32)
    _putenv_s(name, value != nullptr ? value : "");
#else
    if (value != nullptr) {
        setenv(name, value, 1);
    } else {
        unsetenv(name);
    }
#endif
}

std::filesystem::path stubDir(const char *name) {
    return std::filesystem::path{IR_LAUNCHER_ROOT} / "creations" / "launcher" / "test" / name;
}

// The details_build session's seam: the tool table's `ir-build` resolves
// beside IR_RUN_WRAPPER first, then on PATH, so dropping the first and
// putting the fixed stub directory under the tool root ahead of the second
// makes Build run the stub. Selected by the session, never by a Lua value.
void useStubBuildTool() {
#if defined(_WIN32)
    constexpr char kPathSeparator = ';';
#else
    constexpr char kPathSeparator = ':';
#endif
    const std::string path = IRUtility::envString("PATH");
    const std::string augmented = stubDir("stub_bin").string() + kPathSeparator + path;
    setEnvVar("PATH", augmented.c_str());
    setEnvVar("IR_RUN_WRAPPER", nullptr);
}

// The details_package session's seam, beside useStubBuildTool: the stub
// writes its archive into the tool root's real build tree, where it outlives
// the run, so a leftover would satisfy the session's discovered-path check
// with nothing written. Selected by the session, never by a Lua value.
void removeStubArchives() {
    std::error_code error;
    std::filesystem::directory_iterator iterator(
        std::filesystem::path{IR_LAUNCHER_ROOT} / "build",
        error
    );
    const std::filesystem::directory_iterator end;
    while (!error && iterator != end) {
        const std::string name = iterator->path().filename().string();
        std::error_code entryError;
        if (name.starts_with("IRLauncherStub-") && name.ends_with(".zip") &&
            iterator->is_regular_file(entryError)) {
            std::filesystem::remove(iterator->path(), entryError);
        }
        iterator.increment(error);
    }
}

// The multi_root session's base: the committed inputs under
// test/multi_root copied to a fresh tree in the run directory, its worktree
// given the regular-file `.git` marker git itself writes (git drops a nested
// `.git` from a commit), invalid candidates beside it, and a built stub
// target in each build tree. Created before any script runs, so the first
// scan sees it; the tool root is set to it, never to a Lua value.
std::filesystem::path g_multiRootBase;
#define IR_LAUNCHER_SECOND ".claude/worktrees/second"
constexpr const char *kSecondRoot = IR_LAUNCHER_SECOND;

std::filesystem::path writeStubExecutable(
    const std::filesystem::path &buildDir, const std::string &target = "IRLauncherStub"
) {
    std::filesystem::create_directories(buildDir);
    const std::filesystem::path executable =
        buildDir / (IRPlatform::kIsWindows ? target + ".exe" : target);
    std::ofstream(executable) << "stub\n";
    std::filesystem::permissions(
        executable,
        std::filesystem::perms::owner_exec,
        std::filesystem::perm_options::add
    );
    return executable;
}

std::filesystem::path createMultiRootTree() {
    const std::filesystem::path inputs = stubDir("multi_root");
    const std::filesystem::path base = std::filesystem::current_path() / "multi_root_session";
    std::filesystem::remove_all(base);
    const std::filesystem::path second = base / kSecondRoot;
    std::filesystem::create_directories(second.parent_path());
    const auto recursive = std::filesystem::copy_options::recursive;
    std::filesystem::copy(inputs / "base", base, recursive);
    std::filesystem::copy(inputs / "second", second, recursive);
    std::ofstream(second / ".git")
        << "gitdir: " << (base / ".git" / "worktrees" / "second").string() << "\n";
    // A worktree-shaped directory without the marker never becomes a root.
    std::filesystem::copy(inputs / "second", second.parent_path() / "nomarker", recursive);
    std::error_code linkError;
    std::filesystem::create_directory_symlink(second, second.parent_path() / "link", linkError);
    writeStubExecutable(base / "build");
    writeStubExecutable(second / "build");
    return std::filesystem::weakly_canonical(base);
}

// The multi_root and run_freshness sessions' tool seam: IR_RUN_WRAPPER names
// the committed stub ir-run, so `handOff` runs it and the fixed `ir-build`
// resolves to the stub beside it, the same two binaries for every root.
void useStubRunTools() {
    setEnvVar("IR_RUN_WRAPPER", stubDir("stub_bin").append("ir-run").string().c_str());
}

// The file the run_freshness session's stub tools append their calls to.
std::filesystem::path g_toolLog;

// That session's base: the committed manifests, plus one build input and one
// stub executable per creation with their times set around each other.
std::filesystem::path createRunFreshnessTree() {
    using std::chrono::hours;
    const std::filesystem::path base = std::filesystem::current_path() / "run_freshness_session";
    std::filesystem::remove_all(base);
    std::filesystem::copy(stubDir("run_freshness"), base, std::filesystem::copy_options::recursive);
    const auto now = std::filesystem::file_time_type::clock::now();
    const auto addTarget = [&](const char *directory, const char *target, bool stale) {
        const auto input = base / "creations" / directory / "CMakeLists.txt";
        std::ofstream(input) << "# build input\n";
        std::filesystem::last_write_time(input, now - hours{1});
        const auto executable = writeStubExecutable(base / "build", target);
        std::filesystem::last_write_time(executable, stale ? now - hours{2} : now);
    };
    addTarget("broken", "IRFreshBroken", true);
    addTarget("current", "IRFreshCurrent", false);
    addTarget("loader", "IRFreshLoader", false);
    addTarget("stale", "IRFreshStale", true);
    g_toolLog = base / "tool_calls.log";
    setEnvVar("IR_LAUNCHER_TOOL_LOG", g_toolLog.string().c_str());
    return std::filesystem::weakly_canonical(base);
}

// The settings_roundtrip and catalog_tree sessions' seam: PATH becomes a fixed
// directory under the tool root holding only a `code` stub, so `cursor` is
// missing and `code` is found on every host. Neither session runs another tool,
// so nothing else needs PATH; the dynamic loaders do not search it.
void useStubEditors() {
    setEnvVar("PATH", stubDir("stub_editors").string().c_str());
}

// The checkout_follow session's nested checkout as the supervisor leaves it on
// @p branch: the creation that branch holds, then the report that says so.
void putNestedCheckoutOn(const std::filesystem::path &base, const std::string &branch) {
    const std::filesystem::path inputs = stubDir("checkout_follow");
    const auto overwrite = std::filesystem::copy_options::overwrite_existing;
    const std::filesystem::path nested = base / "creations" / "inner";
    std::filesystem::remove_all(nested);
    std::filesystem::create_directories(nested / ".git");
    std::filesystem::copy(inputs / branch, nested, std::filesystem::copy_options::recursive);
    std::filesystem::create_directories(base / "build-launcher");
    std::filesystem::copy_file(
        inputs / (branch + ".checkouts"),
        base / "build-launcher" / "checkouts",
        overwrite
    );
}

// That session's base. Its Build and Run use the multi_root session's stub
// tools.
std::filesystem::path createNestedCheckoutTree() {
    useStubRunTools();
    const std::filesystem::path base = std::filesystem::current_path() / "checkout_follow_session";
    std::filesystem::remove_all(base);
    writeStubExecutable(base / "build");
    putNestedCheckoutOn(base, "main");
    return std::filesystem::weakly_canonical(base);
}

// Set by `ir-launcher`. A creation this launcher runs inherits it, so it counts
// only with --supervised.
constexpr const char *kSupervisorStatusEnv = "IR_SUPERVISOR_STATUS";
constexpr const char *kSupervisorCheckoutsEnv = "IR_SUPERVISOR_CHECKOUTS";
constexpr const char *kSupervisorRequestEnv = "IR_SUPERVISOR_REQUEST";

// The status file the launcher polls or, with @p checkouts, the report on the
// nested checkouts; nothing without a supervisor. The update_status,
// checkout_switch, checkout_overflow and checkout_follow sessions read fixtures
// instead, selected by the session, never by a Lua value.
std::optional<std::string> readSupervisorFile(const std::filesystem::path &root, bool checkouts) {
    constexpr const char *kFixtures[] = {"skipped", "failed", "ready", "current"};
    std::string path;
    if (IREngine::args().getFlag("--supervised")) {
        path = IRUtility::envString(checkouts ? kSupervisorCheckoutsEnv : kSupervisorStatusEnv);
    }
    if (checkouts && g_session == Session::CHECKOUT_SWITCH) {
        path = "creations/launcher/test/checkouts/fixture.checkouts";
    } else if (checkouts && g_session == Session::CHECKOUT_OVERFLOW) {
        path = "creations/launcher/test/checkouts/overflow.checkouts";
    } else if (checkouts && g_session == Session::CHECKOUT_FOLLOW) {
        path = "build-launcher/checkouts";
    } else if (!checkouts && g_session == Session::UPDATE_STATUS) {
        path = fmt::format(
            "creations/launcher/test/update_status/{}.status",
            kFixtures[g_updateStatusShot]
        );
    }
    if (path.empty()) {
        return std::nullopt;
    }
    const auto file = IRUtility::resolveContainedPath(root, path);
    return file ? IRUtility::readFile(*file) : std::nullopt;
}

std::string formatTime(double seconds) {
    if (!(seconds > 0.0)) {
        return "?";
    }
    const std::chrono::sys_seconds point{std::chrono::seconds{static_cast<long long>(seconds)}};
    return fmt::format("{:%Y-%m-%d %H:%M} UTC", point);
}

// The run directory relative to the tool root, or nothing when it lies
// outside: the editor tool only opens root-relative paths.
std::optional<std::string> runDirectoryUnderRoot(const std::filesystem::path &root) {
    std::error_code error;
    const std::filesystem::path runDir =
        std::filesystem::weakly_canonical(std::filesystem::current_path(), error);
    if (error) {
        return std::nullopt;
    }
    const std::filesystem::path relative = std::filesystem::relative(runDir, root, error);
    if (error || relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
        return std::nullopt;
    }
    return relative.generic_string();
}

// What main.lua reported under `key_`: equal to `expected_`, or containing
// it when `contains_` is set.
struct ReportCheck {
    const char *key_;
    const char *expected_;
    bool contains_ = false;
};

bool matchReport(
    const char *key, const std::string &expected, bool contains, bool slashes, std::string &actual
) {
    const auto found = g_reports.find(key);
    std::string value = found == g_reports.end() ? std::string{} : found->second;
    if (slashes) {
        std::replace(value.begin(), value.end(), '\\', '/');
    }
    actual = found == g_reports.end() ? std::string{"<none>"} : value;
    for (char &c : actual) {
        if (c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    if (found == g_reports.end()) {
        return false;
    }
    if (!contains) {
        return value == expected;
    }
    const bool present = value.find(expected) != std::string::npos;
    actual = present ? expected : std::string{"missing '"} + expected + "'";
    return present;
}

bool reportMatches(const void *context, std::string &actual) {
    const auto &check = *static_cast<const ReportCheck *>(context);
    return matchReport(check.key_, check.expected_, check.contains_, false, actual);
}

// A ReportCheck whose expected text names the multi_root session's generated
// base as `{base}`; both sides compare with `/` separators.
bool rootedReportMatches(const void *context, std::string &actual) {
    const auto &check = *static_cast<const ReportCheck *>(context);
    std::string expected = check.expected_;
    const std::string base = IREngine::toolRoot()->generic_string();
    for (std::size_t at = expected.find("{base}"); at != std::string::npos;
         at = expected.find("{base}", at + base.size())) {
        expected.replace(at, 6, base);
    }
    return matchReport(check.key_, expected, check.contains_, true, actual);
}

// Two reports that must hold the same value.
struct ReportPair {
    const char *left_;
    const char *right_;
};

bool reportsEqual(const void *context, std::string &actual) {
    const auto &pair = *static_cast<const ReportPair *>(context);
    const auto left = g_reports.find(pair.left_);
    const auto right = g_reports.find(pair.right_);
    if (left == g_reports.end() || right == g_reports.end()) {
        actual = "<none>";
        return false;
    }
    actual = left->second == right->second ? "equal" : left->second + " != " + right->second;
    return left->second == right->second;
}

// The catalog widths the splitter passed through. A drag lands within one GUI
// unit of its target, and a width that comes back comes back exactly.
bool widthsMatch(const void *context, std::string &actual) {
    const auto &check = *static_cast<const ReportCheck *>(context);
    const auto found = g_reports.find(check.key_);
    actual = found == g_reports.end() ? std::string{"<none>"} : found->second;
    std::istringstream wanted{check.expected_};
    std::istringstream seen{actual};
    std::unordered_map<std::string, std::string> landed;
    std::string want;
    std::string got;
    while (std::getline(wanted, want, '|')) {
        if (!std::getline(seen, got, '|') || !IRArgs::isIntegerToken(got) ||
            IRMath::abs(std::stoi(want) - std::stoi(got)) > 1 ||
            landed.try_emplace(want, got).first->second != got) {
            return false;
        }
    }
    return !std::getline(seen, got, '|');
}

// No package archive in the base build tree: PACKAGE ran in the worktree.
bool baseHasNoArchive(const void *, std::string &actual) {
    std::error_code error;
    const bool present = std::filesystem::exists(
        g_multiRootBase / "build" / "IRLauncherStub-fixture-test.zip",
        error
    );
    actual = present ? "present" : "absent";
    return !present;
}

// Every call the stub tools recorded so far, in order, joined with `|`.
bool toolCallsMatch(const void *context, std::string &actual) {
    std::ifstream calls(g_toolLog);
    std::string line;
    actual.clear();
    while (std::getline(calls, line)) {
        actual += (actual.empty() ? "" : "|") + line;
    }
    return actual == *static_cast<const std::string *>(context);
}

#define IR_LAUNCHER_FAVOURITE "creations/launcher/test/fixture_root/creations/alpha"

// The fixture tree, every group open: groups sort by name, Unsorted trails.
const ReportCheck kTreeAll{
    "tree",
    "G:fixture|G:one|C:Alpha|G:two|C:Beta|G:perf|C:Benchmark|G:z_thumbnails|"
    "C:Thumbnail Manifest|C:Thumbnail None|C:Thumbnail Reference|C:Thumbnail Screenshot|"
    "G:UNSORTED|C:broken (INVALID)|C:gamma (NO MANIFEST)"
};
const ReportCheck kTreeFolded{
    "tree",
    "G:fixture|G:one|G:two|C:Beta|G:perf|C:Benchmark|G:z_thumbnails|"
    "C:Thumbnail Manifest|C:Thumbnail None|C:Thumbnail Reference|C:Thumbnail Screenshot|"
    "G:UNSORTED|C:broken (INVALID)|C:gamma (NO MANIFEST)"
};
const ReportCheck kTreeFiltered{"tree", "G:fixture|G:two|C:Beta"};
const ReportCheck kOneCreation{"treeCreations", "1"};
const ReportCheck kFixturesHidden{"hiddenFixtures", "1"};
const ReportCheck kFixturesShown{"hiddenFixtures", "0"};
const ReportCheck kSourceOpened{"log", "OPEN creations/launcher/main.lua started", true};
const ReportCheck kTreeSlashFiltered{"tree", "G:fixture|G:one|C:Alpha"};
const ReportCheck kSlashNotTyped{"filter", "alp"};
const ReportCheck kStubLines[] = {
    {"log", "IR_LAUNCHER_STUB line 1 --target IRLauncherStub", true},
    {"log", "IR_LAUNCHER_STUB line 2 --target IRLauncherStub", true},
    {"log", "IR_LAUNCHER_STUB line 3 --target IRLauncherStub", true},
};
const ReportCheck kBuildExit{"buildExit", "IRLauncherStub=0"};
const ReportCheck kBuildExitLogged{"log", "BUILD IRLauncherStub exit 0", true};
const ReportCheck kOwnedFilePreviewed{"assetPath", IR_LAUNCHER_FAVOURITE "/creation.json"};
const ReportCheck kOnePackageControl{"packageControls", "1"};
const ReportCheck kNoPackageControl{"packageControls", "0"};
const ReportCheck kNoArchiveYet{"packagePaths", "IRLauncherStub="};
const ReportCheck kPackageStubLines[] = {
    {"log", "IR_LAUNCHER_STUB line 1 --target IRLauncherStubPackage", true},
    {"log", "IR_LAUNCHER_STUB line 2 --target IRLauncherStubPackage", true},
    {"log", "IR_LAUNCHER_STUB line 3 --target IRLauncherStubPackage", true},
};
const ReportCheck kPackageArgc{"log", "IR_LAUNCHER_STUB argc 2", true};
const ReportCheck kPackageExit{"packageExit", "IRLauncherStub=0"};
const ReportCheck kPackageExitLogged{"log", "PACKAGE IRLauncherStub exit 0", true};
const ReportCheck kArchiveDiscovered{
    "packagePaths", "IRLauncherStub=build/IRLauncherStub-fixture-test.zip"
};
const ReportCheck kArchiveLogged{
    "log", "PACKAGE IRLauncherStub archive build/IRLauncherStub-fixture-test.zip", true
};
const ReportCheck kRunVerdict{"verdict", "CLEAN"};
const ReportCheck kVerdictShown{"lastRun", "verdict CLEAN", true};
const ReportCheck kFavouriteAdded{"settings", "|" IR_LAUNCHER_FAVOURITE};
const ReportCheck kFavouritesGroup{"tree", "G:FAVOURITES|C:Alpha|", true};
const ReportCheck kSaved{"settings", "code|" IR_LAUNCHER_FAVOURITE};
const ReportCheck kChangedLocally{"settings", "cursor|"};
const ReportCheck kAssetSequence{"assetSequence", "voxel_set|png|voxel_set"};
const ReportCheck kAssetCountRestored{"assetCountRestored", "true"};
const ReportCheck kAssetSubjectMatches{"assetSubjectMatches", "true"};
const ReportCheck kAssetPngOnly{"assetPngOnly", "true"};
const ReportCheck kAssetOversize{"assetOversize", "true"};
const ReportCheck kAssetPrefabKind{"assetKind", "prefab"};
const ReportCheck kAssetHasEntity{"assetHasEntity", "true"};
const ReportCheck kAssetHasViewport{"assetHasViewport", "true"};
const ReportCheck kThumbnailChain{
    "thumbnailChain", "manifest.png|reference.png|recent.png|missing-thumbnail.png", true
};
// The second fixture composites half-transparent grey over the launcher's idle surface.
const ReportCheck kThumbnailProbes{
    "thumbnailProbes", "230,140,40,255|82,90,99,255|56,71,77,255|120,124,132,255"
};
const ReportCheck kDockInitial{"layoutWidths", "200"};
const ReportCheck kDockDefaultReverted{"layoutWidths", "200|230|200"};
const ReportCheck kDockSaved{"layoutWidths", "200|230|200|230"};
const ReportCheck kDockReverted{"layoutWidths", "200|230|200|230|250|230"};
const ReportCheck kDockDragged{"layoutWidths", "200|230"};
const ReportCheck kDockReopened{"layoutWidths", "230"};
const ReportCheck kDockRestored{"layoutRestored", "true"};
const ReportPair kDockSwapped{"layoutPanelXs", "layoutSwappedXs"};
const ReportCheck kDockContained{"layoutContained", "true"};
const ReportPair kDockPreviewRect{"layoutPreviewRect", "layoutPreviewSlot"};
const ReportCheck kStatusSkipped{"updateRow", "1111111 is behind. Not updated"};
const ReportCheck kStatusSkippedReason{"log", "UPDATE skipped: checkout has local changes", true};
const ReportCheck kStatusFailed{"updateRow", "1111111 is behind. Update failed"};
const ReportCheck kStatusFailedLog{"updateLog", "build-launcher/update.log"};
const ReportCheck kStatusReady{"updateRow", "1111111 is behind. A newer copy is ready"};
const ReportCheck kStatusNoRow{"updateRow", "none"};
const ReportCheck kStatusNoLog{"updateLog", "none"};
const ReportCheck kUpdateButton{"updateButton", "Update"};
const ReportCheck kRestartButton{"updateButton", "Restart"};
const ReportCheck kCheckoutStrip{
    "checkoutStrip",
    "fixture_nested: main|fixture_second: topic (origin)|fixture_third: main|fixture_fourth: main"
};
const ReportCheck kCheckoutSkipLogged{"log", "CHECKOUT fixture_nested: Not updated: ", true};
const ReportCheck kCheckoutNestedOpened{"checkouts", "4:fixture_nested:main:3"};
const ReportCheck kCheckoutNestedOrder{
    "checkoutBranches",
    "feature/demo 2h |release 3d held by a worktree, uses origin|main 5w default"
};
const ReportCheck kCheckoutDirtySelected{"checkoutSelected", "feature/demo"};
const ReportCheck kCheckoutDirtyReason{
    "checkoutRemarks", "Unavailable: the checkout has local changes|"
};
const ReportCheck kCheckoutDirtyButtons{"checkoutButtons", "off|off"};
const ReportCheck kCheckoutNoRequest{"checkoutRequest", "none"};
const ReportCheck kCheckoutFourthOpened{"checkouts", "4:fixture_fourth:main:3"};
const ReportCheck kCheckoutHeldReason{
    "checkoutRemarks", "Unavailable: another worktree holds it and origin has no copy|"
};
const ReportCheck kCheckoutHeldButtons{"checkoutButtons", "off|off"};
const ReportCheck kCheckoutRequested{"checkoutRequest", "fixture_fourth|feature/fourth"};
const ReportCheck kCheckoutSwitchLogged{"log", "fixture_fourth: switching to feature/fourth", true};
const ReportCheck kCheckoutDefaultPast{
    "checkoutBranches", "topic 1h held by a worktree, uses origin"
};
const ReportCheck kCheckoutDefaultRequested{"checkoutRequest", "fixture_second|trunk"};
const ReportCheck kCheckoutSettingsPage{"checkouts", "4:fixture_third:main:2"};

const ReportCheck kOverflowFirstPage{"checkoutStrip", "many_01: topic_01|many_02: topic_02|", true};
const ReportCheck kOverflowFirstOpened{"checkouts", "45:many_01:topic_01:2"};
const ReportCheck kOverflowLastPage{"checkoutStrip", "|many_44: topic_44|many_45: topic_45", true};
const ReportCheck kOverflowLastOpened{"checkouts", "45:many_45:topic_45:2"};

const ReportCheck kFollowMainTree{"tree", "G:nested|C:Main Creation"};
const ReportCheck kFollowMainStrip{"checkoutStrip", "inner: main"};
const ReportCheck kFollowTopicTree{"tree", "G:nested|C:Topic Creation"};
const ReportCheck kFollowTopicStrip{"checkoutStrip", "inner: topic (origin)"};
const ReportCheck kFollowBuild{"log", "IR_LAUNCHER_STUB line 1 --target IRLauncherStub", true};
const ReportCheck kFollowBuildRoot{"log", "IR_LAUNCHER_STUB cwd {base} build {base}/build", true};
const ReportCheck kFollowRun{"lastRuns", ".:IRLauncherStub={base}/build/IRLauncherStub"};

#undef IR_LAUNCHER_FAVOURITE

#define IR_LAUNCHER_BOTH_TREE "G:.|G:multi|C:Base One|G:" IR_LAUNCHER_SECOND "|G:multi"

const ReportCheck kMultiDiscovered{"discoveredRoots", ".|" IR_LAUNCHER_SECOND};
const ReportCheck kMultiBaseOnly{"configuredRoots", "."};
const ReportCheck kMultiBothRoots{"configuredRoots", ".|" IR_LAUNCHER_SECOND};
const ReportCheck kMultiNoPicker{"picker", "none"};
const ReportCheck kMultiPicker{"picker", ".|" IR_LAUNCHER_SECOND};
const ReportCheck kMultiBaseTree{"tree", "G:multi|C:Base One"};
const ReportCheck kMultiBothTree{"tree", IR_LAUNCHER_BOTH_TREE "|C:Second One"};
const ReportCheck kMultiFoldedTree{"tree", IR_LAUNCHER_BOTH_TREE};
const ReportCheck kMultiMigration{"legacyMigration", "creations/one|IRLauncherStub=2|legacy=0"};
const ReportCheck kMultiBaseActive{"activeRoot", "."};
const ReportCheck kMultiSecondActive{"activeRoot", IR_LAUNCHER_SECOND};
const ReportCheck kMultiSecondAssets{
    "assetIndex",
    IR_LAUNCHER_SECOND "/creations/one/save_files/screenshots/second_sentinel.png",
    true
};
const ReportPair kMultiSameSession{"sessionStart", "sessionAtSwitch"};
const ReportCheck kMultiSwitchLogged{"log", "ROOT " IR_LAUNCHER_SECOND " active", true};
const ReportCheck kMultiNoLaunches{"launches", "0"};
const ReportCheck kMultiBaseBuild{"log", "IR_LAUNCHER_STUB cwd {base} build {base}/build", true};
const ReportCheck kMultiSecondBuild{
    "log",
    "IR_LAUNCHER_STUB cwd {base}/" IR_LAUNCHER_SECOND " build {base}/" IR_LAUNCHER_SECOND "/build",
    true
};
const ReportCheck kMultiPackageBuilt{
    "log", "IR_LAUNCHER_STUB line 1 --target IRLauncherStubPackage", true
};
const ReportCheck kMultiLastRuns{
    "lastRuns",
    ".:IRLauncherStub={base}/build/IRLauncherStub|" IR_LAUNCHER_SECOND
    ":IRLauncherStub={base}/" IR_LAUNCHER_SECOND "/build/IRLauncherStub"
};
const ReportCheck kMultiSecondArchive{
    "packagePaths", "IRLauncherStub=" IR_LAUNCHER_SECOND "/build/IRLauncherStub-fixture-test.zip"
};
const ReportCheck kMultiSecondDetails{"detailsRoot", IR_LAUNCHER_SECOND};
const ReportCheck kMultiSecondDocs{"detailsDocs", IR_LAUNCHER_SECOND "/docs/root.md"};
const ReportCheck kMultiSecondDocPreviewed{"assetPath", IR_LAUNCHER_SECOND "/docs/root.md"};
const ReportCheck kMultiFiveLaunches{"launches", "5"};
const ReportCheck kMultiPresets{
    "presets", IR_LAUNCHER_SECOND "/creations/one|IRLauncherStub=3,creations/one|IRLauncherStub=2"
};
const ReportCheck kMultiCollapsed{"collapsed", IR_LAUNCHER_SECOND ">multi"};
const ReportCheck kMultiStaleRefused{
    "log", "BUILD IRLauncherStub: root " IR_LAUNCHER_SECOND " is unavailable", true
};
const ReportCheck kMultiBaseDiscovered{"discoveredRoots", "."};

#undef IR_LAUNCHER_BOTH_TREE
#undef IR_LAUNCHER_SECOND

const ReportCheck kFreshMarks{
    "rebuilds", "IRFreshBroken=true|IRFreshCurrent=false|IRFreshLoader=false|IRFreshStale=true"
};
const std::string kFreshNoCalls;
const std::string kFreshCurrentCalls = "run IRFreshCurrent";
const std::string kFreshStaleCalls =
    kFreshCurrentCalls + "|build --target IRFreshStale|run IRFreshStale [--second] [two words]";
const std::string kFreshBrokenCalls = kFreshStaleCalls + "|build --target IRFreshBroken";
const std::string kFreshLoaderCalls = kFreshBrokenCalls + "|run IRFreshLoader";
const ReportCheck kFreshStaleLogged{"log", "RUN IRFreshStale: out of date, building first", true};
const ReportCheck kFreshRunCancelled{"log", "RUN IRFreshBroken cancelled: the build failed", true};
const ReportCheck kFreshMissingLibrary{
    "lastRun", "IRFreshLoader missing library libfmtd.10.dylib, verdict CRASH exit 134"
};
const ReportCheck kFreshMissingLibraryShown{
    "lastRunShown", "missing library libfmtd.10.dylib", true
};

using IRPrefab::GuiTest::Assertion;
using IRPrefab::GuiTest::predicate;
using ShotAssertions = std::vector<Assertion>;

const ShotAssertions kCatalogTreeAssertions[] = {
    {predicate(&reportMatches, &kTreeAll, "tree_groups"),
     predicate(&reportMatches, &kFixturesHidden, "fixtures_hidden_by_default")},
    {predicate(&reportMatches, &kTreeFolded, "tree_fold")},
    {predicate(&reportMatches, &kTreeFiltered, "tree_filter"),
     predicate(&reportMatches, &kOneCreation, "filter_narrows_to_one")},
    {predicate(&reportMatches, &kSlashNotTyped, "slash_focuses_filter"),
     predicate(&reportMatches, &kTreeSlashFiltered, "slash_filter_narrows"),
     predicate(&reportMatches, &kOneCreation, "slash_filter_narrows_to_one")},
    {predicate(&reportMatches, &kFixturesShown, "fixtures_button_shows_them")},
    {predicate(&reportMatches, &kSourceOpened, "source_row_opens_editor")},
};
const ShotAssertions kDetailsBuildAssertions[] = {
    {predicate(&reportMatches, &kStubLines[0], "stub_line_1"),
     predicate(&reportMatches, &kStubLines[1], "stub_line_2"),
     predicate(&reportMatches, &kStubLines[2], "stub_line_3"),
     predicate(&reportMatches, &kBuildExit, "build_exit"),
     predicate(&reportMatches, &kBuildExitLogged, "exit_logged"),
     predicate(&reportMatches, &kOwnedFilePreviewed, "owned_file_previewed")},
};
const ShotAssertions kDetailsPackageAssertions[] = {
    {predicate(&reportMatches, &kOnePackageControl, "package_control_shown"),
     predicate(&reportMatches, &kNoArchiveYet, "no_archive_before_package")},
    {predicate(&reportMatches, &kPackageStubLines[0], "package_stub_line_1"),
     predicate(&reportMatches, &kPackageStubLines[1], "package_stub_line_2"),
     predicate(&reportMatches, &kPackageStubLines[2], "package_stub_line_3"),
     predicate(&reportMatches, &kPackageArgc, "package_stub_argc"),
     predicate(&reportMatches, &kPackageExit, "package_exit"),
     predicate(&reportMatches, &kPackageExitLogged, "package_exit_logged"),
     predicate(&reportMatches, &kArchiveDiscovered, "archive_discovered"),
     predicate(&reportMatches, &kArchiveLogged, "archive_logged"),
     predicate(&reportMatches, &kOnePackageControl, "package_control_kept")},
    {predicate(&reportMatches, &kNoPackageControl, "package_control_absent")},
};
const ShotAssertions kRunHandOffAssertions[] = {
    {predicate(&reportMatches, &kRunVerdict, "run_verdict"),
     predicate(&reportMatches, &kVerdictShown, "verdict_shown")},
};
const ShotAssertions kSettingsAssertions[] = {
    {predicate(&reportMatches, &kFavouriteAdded, "favourite_added"),
     predicate(&reportMatches, &kFavouritesGroup, "favourites_group")},
    {predicate(&reportMatches, &kSaved, "editor_falls_back_to_found")},
    {predicate(&reportMatches, &kSaved, "saved")},
    {predicate(&reportMatches, &kChangedLocally, "changed_locally")},
    {predicate(&reportMatches, &kSaved, "reverted_from_disk"),
     predicate(&reportMatches, &kFavouritesGroup, "favourite_restored")},
};
const ShotAssertions kAssetPreviewAssertions[] = {
    {predicate(&reportMatches, &kAssetSequence, "switch_sequence"),
     predicate(&reportMatches, &kAssetCountRestored, "entity_count_restored"),
     predicate(&reportMatches, &kAssetSubjectMatches, "viewport_names_loaded_entity"),
     predicate(&reportMatches, &kAssetPngOnly, "png_has_image_without_viewport")},
    {predicate(&reportMatches, &kAssetOversize, "oversize_label")},
    {predicate(&reportMatches, &kAssetPrefabKind, "prefab_selected"),
     predicate(&reportMatches, &kAssetHasEntity, "prefab_entity"),
     predicate(&reportMatches, &kAssetHasViewport, "prefab_viewport")},
};
const ShotAssertions kThumbnailAssertions[] = {
    {predicate(&reportMatches, &kThumbnailChain, "thumbnail_fallback_chain"),
     predicate(&reportMatches, &kThumbnailProbes, "thumbnail_probe_colours")},
};
const ShotAssertions kDockspaceAssertions[] = {
    {predicate(&reportMatches, &kDockInitial, "initial_catalog_width")},
    {predicate(&widthsMatch, &kDockDefaultReverted, "default_splitter_reverted")},
    {predicate(&widthsMatch, &kDockSaved, "splitter_saved")},
    {predicate(&widthsMatch, &kDockSaved, "save_keeps_width")},
    {predicate(&reportMatches, &kDockRestored, "layout_serialized_on_save")},
    {predicate(&widthsMatch, &kDockReverted, "splitter_reverted"),
     predicate(&reportMatches, &kDockRestored, "disk_value_restored")},
    {predicate(&reportsEqual, &kDockSwapped, "panels_swapped"),
     predicate(&reportMatches, &kDockContained, "zone_widgets_contained"),
     predicate(&reportsEqual, &kDockPreviewRect, "viewport_follows_assets_panel"),
     predicate(&reportMatches, &kAssetSubjectMatches, "viewport_subject_survived")},
};

const ShotAssertions kLayoutCloseAssertions[] = {
    {predicate(&reportMatches, &kDockInitial, "initial_catalog_width")},
    {predicate(&reportMatches, &kFavouriteAdded, "favourite_added")},
    {predicate(&reportMatches, &kDockDragged, "splitter_dragged")},
};
const ShotAssertions kLayoutReopenAssertions[] = {
    {predicate(&reportMatches, &kDockReopened, "splitter_kept_across_close"),
     predicate(&reportMatches, &kDockRestored, "layout_restored"),
     predicate(&reportMatches, &kTreeAll, "unsaved_favourite_not_kept")},
};

const ShotAssertions kUpdateStatusAssertions[] = {
    {predicate(&reportMatches, &kStatusSkipped, "skipped_names_the_copy_behind"),
     predicate(&reportMatches, &kStatusSkippedReason, "skipped_reason_logged"),
     predicate(&reportMatches, &kStatusNoLog, "skipped_offers_no_log"),
     predicate(&reportMatches, &kUpdateButton, "skipped_keeps_update")},
    {predicate(&reportMatches, &kStatusFailed, "failed_names_the_copy_behind"),
     predicate(&reportMatches, &kStatusFailedLog, "failed_offers_the_log"),
     predicate(&reportMatches, &kUpdateButton, "failed_keeps_update")},
    {predicate(&reportMatches, &kStatusReady, "ready_says_so"),
     predicate(&reportMatches, &kStatusNoLog, "ready_offers_no_log"),
     predicate(&reportMatches, &kRestartButton, "ready_offers_restart")},
    {predicate(&reportMatches, &kStatusNoRow, "current_shows_no_row"),
     predicate(&reportMatches, &kUpdateButton, "current_restores_update")},
};

const ShotAssertions kCheckoutSwitchAssertions[] = {
    {predicate(&reportMatches, &kCheckoutStrip, "header_names_each_checkout_and_branch"),
     predicate(&reportMatches, &kCheckoutSkipLogged, "skip_logged")},
    {predicate(&reportMatches, &kCheckoutNestedOpened, "one_click_opens_the_branches"),
     predicate(&reportMatches, &kCheckoutNestedOrder, "newest_first_with_ages_and_default")},
    {predicate(&reportMatches, &kCheckoutDirtySelected, "row_chosen"),
     predicate(&reportMatches, &kCheckoutDirtyReason, "local_changes_say_why"),
     predicate(&reportMatches, &kCheckoutDirtyButtons, "local_changes_turn_both_off"),
     predicate(&reportMatches, &kCheckoutNoRequest, "refused_choice_asks_for_nothing")},
    {predicate(&reportMatches, &kCheckoutFourthOpened, "header_moves_the_open_page"),
     predicate(&reportMatches, &kCheckoutHeldReason, "held_local_branch_says_why"),
     predicate(&reportMatches, &kCheckoutHeldButtons, "held_local_branch_turns_switch_off")},
    {predicate(&reportMatches, &kCheckoutRequested, "switch_names_fourth_checkout_and_branch"),
     predicate(&reportMatches, &kCheckoutSwitchLogged, "switch_logged")},
    {predicate(&reportMatches, &kCheckoutDefaultPast, "default_is_past_the_listed_branches"),
     predicate(&reportMatches, &kCheckoutDefaultRequested, "default_names_origins_branch")},
    {predicate(&reportMatches, &kCheckoutSettingsPage, "settings_leads_to_the_page_and_picker")},
};

const ShotAssertions kCheckoutOverflowAssertions[] = {
    {predicate(&reportMatches, &kOverflowFirstPage, "first_page_names_checkouts_and_branches")},
    {predicate(&reportMatches, &kOverflowLastPage, "back_from_the_first_names_the_last"),
     predicate(&reportMatches, &kOverflowLastOpened, "one_click_opens_from_the_last_page")},
    {predicate(&reportMatches, &kOverflowFirstPage, "next_from_the_last_names_the_first"),
     predicate(&reportMatches, &kOverflowFirstOpened, "one_click_opens_from_the_first_page")},
};

const ShotAssertions kCheckoutFollowAssertions[] = {
    {predicate(&reportMatches, &kFollowMainTree, "main_creation_listed"),
     predicate(&reportMatches, &kFollowMainStrip, "header_on_main")},
    {predicate(&reportMatches, &kFollowTopicTree, "topic_creation_replaces_it"),
     predicate(&reportMatches, &kFollowTopicStrip, "header_on_origins_topic")},
    {predicate(&reportMatches, &kFollowBuild, "build_names_the_new_target"),
     predicate(&rootedReportMatches, &kFollowBuildRoot, "build_in_the_checkouts_root"),
     predicate(&rootedReportMatches, &kFollowRun, "run_uses_the_new_target")},
};

const ShotAssertions kMultiRootAssertions[] = {
    {predicate(&reportMatches, &kMultiDiscovered, "invalid_candidates_skipped"),
     predicate(&reportMatches, &kMultiBaseOnly, "base_only_configured"),
     predicate(&reportMatches, &kMultiNoPicker, "no_picker_with_one_root"),
     predicate(&reportMatches, &kMultiBaseTree, "single_root_tree_has_no_root_tier"),
     predicate(&reportMatches, &kMultiMigration, "legacy_preset_migrates_exact_base_name"),
     predicate(&reportMatches, &kMultiBaseActive, "base_active")},
    {predicate(&reportMatches, &kMultiBothRoots, "worktree_added"),
     predicate(&reportMatches, &kMultiPicker, "picker_lists_roots"),
     predicate(&reportMatches, &kMultiBothTree, "root_groups_list_both"),
     predicate(&reportMatches, &kMultiBaseActive, "add_keeps_active_root")},
    {predicate(&reportMatches, &kMultiSecondActive, "picker_switched_root"),
     predicate(&reportMatches, &kMultiSecondAssets, "switched_asset_index"),
     predicate(&reportsEqual, &kMultiSameSession, "no_restart"),
     predicate(&reportMatches, &kMultiSwitchLogged, "switch_logged"),
     predicate(&reportMatches, &kMultiNoLaunches, "switch_launches_nothing")},
    {predicate(&rootedReportMatches, &kMultiBaseBuild, "base_build_in_base"),
     predicate(&rootedReportMatches, &kMultiSecondBuild, "second_build_in_second"),
     predicate(&reportMatches, &kMultiPackageBuilt, "package_built"),
     predicate(&rootedReportMatches, &kMultiLastRuns, "runs_use_own_build_dir"),
     predicate(&reportMatches, &kMultiSecondArchive, "archive_in_second_tree"),
     predicate(&baseHasNoArchive, nullptr, "no_archive_in_base_tree"),
     predicate(&reportMatches, &kMultiSecondDetails, "details_show_root"),
     predicate(&reportMatches, &kMultiSecondDocs, "docs_from_second_root"),
     predicate(&reportMatches, &kMultiSecondDocPreviewed, "linked_doc_previewed"),
     predicate(&reportMatches, &kMultiFiveLaunches, "five_launches")},
    {predicate(&reportMatches, &kMultiPresets, "presets_keyed_by_creation"),
     predicate(&reportMatches, &kMultiBothRoots, "roots_reloaded"),
     predicate(&reportMatches, &kMultiSecondActive, "active_root_reloaded"),
     predicate(&reportMatches, &kMultiCollapsed, "collapse_keyed_by_root"),
     predicate(&reportMatches, &kMultiFoldedTree, "fold_reloaded")},
    {predicate(&reportMatches, &kMultiSecondDetails, "second_reselected")},
    {predicate(&reportMatches, &kMultiStaleRefused, "stale_selection_refused"),
     predicate(&reportMatches, &kMultiFiveLaunches, "vanished_root_launches_nothing"),
     predicate(&reportMatches, &kMultiBaseDiscovered, "vanished_root_undiscovered"),
     predicate(&reportMatches, &kMultiBaseOnly, "vanished_root_dropped"),
     predicate(&reportMatches, &kMultiBaseActive, "base_active_after_reload"),
     predicate(&reportMatches, &kMultiNoPicker, "picker_gone"),
     predicate(&reportMatches, &kMultiBaseTree, "single_root_tree_again")},
};

const ShotAssertions kRunFreshnessAssertions[] = {
    {predicate(&reportMatches, &kFreshMarks, "catalog_marks"),
     predicate(&toolCallsMatch, &kFreshNoCalls, "nothing_called_yet")},
    {predicate(&toolCallsMatch, &kFreshCurrentCalls, "current_runs_without_a_build")},
    {predicate(&reportMatches, &kFreshStaleLogged, "stale_run_says_why_it_builds"),
     predicate(&toolCallsMatch, &kFreshStaleCalls, "stale_builds_once_then_runs_once"),
     predicate(&reportMatches, &kFreshMarks, "still_marked_after_the_build")},
    {predicate(&toolCallsMatch, &kFreshBrokenCalls, "failed_build_runs_nothing"),
     predicate(&reportMatches, &kFreshRunCancelled, "cancelled_run_logged")},
    {predicate(&toolCallsMatch, &kFreshLoaderCalls, "loader_stop_ran_once"),
     predicate(&reportMatches, &kFreshMissingLibrary, "cause_before_the_verdict"),
     predicate(&reportMatches, &kFreshMissingLibraryShown, "result_label_shows_the_library")},
};

const ShotAssertions kMainAssertions[] = {{}};

/// One session's shots and what each of them asserts, row for row.
struct SessionTable {
    std::span<const SessionShot> shots_;
    std::span<const ShotAssertions> assertions_;

    template <std::size_t N>
    SessionTable(const SessionShot (&shots)[N], const ShotAssertions (&assertions)[N])
        : shots_{shots}
        , assertions_{assertions} {}
};

// In `Session` order.
const SessionTable kSessionTables[] = {
    {kMainShots, kMainAssertions},
    {kCatalogTreeShots, kCatalogTreeAssertions},
    {kDetailsBuildShots, kDetailsBuildAssertions},
    {kDetailsPackageShots, kDetailsPackageAssertions},
    {kRunHandOffShots, kRunHandOffAssertions},
    {kSettingsShots, kSettingsAssertions},
    {kAssetPreviewShots, kAssetPreviewAssertions},
    {kThumbnailShots, kThumbnailAssertions},
    {kDockspaceShots, kDockspaceAssertions},
    {kUpdateStatusShots, kUpdateStatusAssertions},
    {kMultiRootShots, kMultiRootAssertions},
    {kCheckoutFollowShots, kCheckoutFollowAssertions},
    {kCheckoutOverflowShots, kCheckoutOverflowAssertions},
    {kLayoutCloseShots, kLayoutCloseAssertions},
    {kLayoutReopenShots, kLayoutReopenAssertions},
    {kCheckoutSwitchShots, kCheckoutSwitchAssertions},
    {kRunFreshnessShots, kRunFreshnessAssertions},
};
static_assert(std::size(kSessionTables) == std::size(kSessionNames));

IRPrefab::GuiTest::LatchState g_assertLatch;
SessionScript g_script;
int g_enteredShot = -1;

void onGuiAssertFrame(int shotIndex, bool isCaptureFrame) {
    if (g_session == Session::CHECKOUT_FOLLOW && shotIndex == kCheckoutFollowMovedShot &&
        g_enteredShot != shotIndex) {
        putNestedCheckoutOn(*IREngine::toolRoot(), "topic");
    }
    g_enteredShot = shotIndex;
    if (g_session == Session::MULTI_ROOT && shotIndex == kMultiRootVanishedShot) {
        std::error_code error;
        std::filesystem::remove_all(g_multiRootBase / kSecondRoot, error);
    }
    g_script.aim(shotIndex);
    const SessionTable &table = kSessionTables[static_cast<std::size_t>(g_session)];
    if (g_session == Session::UPDATE_STATUS) {
        g_updateStatusShot = shotIndex;
    }
    const ShotAssertions &shot = table.assertions_[static_cast<std::size_t>(shotIndex)];
    IRPrefab::GuiTest::onFrame(
        g_assertLatch,
        shotIndex,
        isCaptureFrame,
        table.shots_[static_cast<std::size_t>(shotIndex)].label_,
        shot.data(),
        static_cast<int>(shot.size())
    );
}

// A fresh parser contains only common options. The launcher's own flags
// (catalog root, scripted sessions, etc.) must never leak into another target.
void bindEngineOptions(sol::state &lua, sol::table launcher) {
    sol::table types = lua.create_table();
    types["FLAG"] = static_cast<int>(IRArgs::Type::FLAG);
    types["INT"] = static_cast<int>(IRArgs::Type::INT);
    types["FLOAT"] = static_cast<int>(IRArgs::Type::FLOAT);
    types["STRING"] = static_cast<int>(IRArgs::Type::STRING);
    types["OPTIONAL_INT"] = static_cast<int>(IRArgs::Type::OPTIONAL_INT);
    types["FLOAT_LIST"] = static_cast<int>(IRArgs::Type::FLOAT_LIST);
    types["ENUM"] = static_cast<int>(IRArgs::Type::ENUM);
    launcher["OptionType"] = types;
    sol::table options = lua.create_table();
    int index = 1;
    IRArgs::Parser{}.forEachOption([&](const IRArgs::Parser::OptionView &opt) {
        if (opt.scope_ == IRArgs::Scope::BUILTIN) {
            return;
        }
        sol::table row = lua.create_table();
        row["name"] = opt.name_;
        row["type"] = static_cast<int>(opt.type_);
        row["help"] = opt.help_;
        if (opt.type_ == IRArgs::Type::ENUM) {
            row["choices"] = sol::as_table(opt.enumValues_);
        } else if (opt.type_ == IRArgs::Type::OPTIONAL_INT) {
            row["bare"] = opt.optionalIntDefault_;
        } else if (opt.type_ == IRArgs::Type::FLOAT_LIST) {
            row["count"] = opt.listCount_;
        }
        options[index++] = row;
    });
    launcher["engineOptions"] = options;
}

} // namespace

} // namespace IRLauncher

void registerLuaBindings();
void initSystems();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: launcher");
    IREngine::args().flag("--supervised", "Run under ir-launcher, which applies update requests");
    IREngine::args().string(
        "--update-failed",
        "Root-relative log of a failed update; shows the update-failed banner",
        ""
    );
    IREngine::args().string(
        "--catalog-root",
        "Root-relative directory whose creations/ the catalog lists",
        "."
    );
    IREngine::args().enumValue(
        "--gui-session",
        "Scripted GUI session for gui-verify",
        IRLauncher::kSessionNames,
        "none"
    );
    IREngine::args().flag(
        IRPrefab::GuiAudit::kLayoutCheckFlag,
        IRPrefab::GuiAudit::kLayoutCheckFlagHelp
    );
    registerLuaBindings();
    IREngine::init(argc, argv, "config.lua");
    IRLauncher::g_assertLatch.layoutCheck_ =
        IREngine::args().getFlag(IRPrefab::GuiAudit::kLayoutCheckFlag);
    IREntity::setComponent(
        IRRender::getCanvas("gui"),
        IRComponents::C_WindowSizedGui{.viewportOnly_ = true, .rectangularDisplay_ = true}
    );
    auto &theme = IRPrefab::Widget::defaultTheme();
    theme.borderThickness_ = 1;
    theme.panelBackground_ = IRMath::Color{22, 31, 43, 208};
    theme.panelTitleBackground_ = IRMath::Color{32, 47, 62, 255};
    theme.backgroundIdle_ = IRMath::Color{36, 52, 69, 255};
    theme.backgroundHover_ = IRMath::Color{41, 85, 98, 255};
    theme.backgroundPressed_ = IRMath::Color{25, 101, 104, 255};
    theme.borderIdle_ = IRMath::Color{69, 87, 105, 255};
    theme.borderHover_ = IRMath::Color{108, 218, 207, 255};
    theme.textIdle_ = IRMath::Color{231, 239, 247, 255};
    theme.listRowSelected_ = IRMath::Color{28, 94, 101, 255};
    theme.borderFocused_ = theme.borderHover_;
    theme.focusRing_ = theme.borderFocused_;
    theme.listRowHover_ = theme.backgroundHover_;
    IRLauncher::g_autoWarmupFrames = IREngine::args().autoScreenshotWarmupFrames();
    if (IRLauncher::g_session == IRLauncher::Session::DETAILS_BUILD) {
        IRLauncher::useStubBuildTool();
    } else if (IRLauncher::g_session == IRLauncher::Session::DETAILS_PACKAGE) {
        IRLauncher::useStubBuildTool();
        IRLauncher::removeStubArchives();
    } else if (
        IRLauncher::g_session == IRLauncher::Session::SETTINGS_ROUNDTRIP ||
        IRLauncher::g_session == IRLauncher::Session::CATALOG_TREE ||
        IRLauncher::g_session == IRLauncher::Session::CHECKOUT_SWITCH ||
        IRLauncher::g_session == IRLauncher::Session::CHECKOUT_OVERFLOW
    ) {
        IRLauncher::useStubEditors();
    } else if (
        IRLauncher::g_session == IRLauncher::Session::MULTI_ROOT ||
        IRLauncher::g_session == IRLauncher::Session::RUN_FRESHNESS
    ) {
        IRLauncher::useStubRunTools();
    }
    initSystems();
    IREngine::runScript("main.lua");
    IREngine::gameLoop();
    return IRLauncher::g_exitCode;
}

void registerLuaBindings() {
    IREngine::registerLuaBindings([](IRScript::LuaScript &script) {
        const auto &args = IREngine::args();
        IRLauncher::g_session = IRLauncher::parseSession(args.getEnum("--gui-session"));
        if (IRLauncher::g_session == IRLauncher::Session::CHECKOUT_FOLLOW) {
            IREngine::setToolRoot(IRLauncher::createNestedCheckoutTree());
        } else if (IRLauncher::g_session == IRLauncher::Session::MULTI_ROOT) {
            IRLauncher::g_multiRootBase = IRLauncher::createMultiRootTree();
            IREngine::setToolRoot(IRLauncher::g_multiRootBase);
        } else if (IRLauncher::g_session == IRLauncher::Session::RUN_FRESHNESS) {
            IREngine::setToolRoot(IRLauncher::createRunFreshnessTree());
        } else {
            IREngine::setToolRoot(IR_LAUNCHER_ROOT);
        }
        const std::filesystem::path root = *IREngine::toolRoot();

        script.bindLuaDrivenEcs();
        // Rebinds IRGui with image paths confined to the tool root, replacing
        // the run-directory base bindLuaDrivenEcs() installs.
        IRScript::detail::bindWidgets(script, root);
        IRScript::registerStandardBindings(script);
        script
            .registerTypesFromTraits<IRComponents::C_LocalTransform, IRComponents::C_VoxelSetNew>();
        script.registerCreateEntityFunction<
            IRComponents::C_LocalTransform,
            IRComponents::C_VoxelSetNew>("createPreviewEntity");
        script.bindLuaCommands();
        script.bindLuaViewport();
        script.bindLuaFiles();
        script.bindLuaCatalog(root);
        script.bindLuaSave(std::filesystem::current_path() / "save_files");
        IRLauncher::g_dispatchId = script.registerPrefabSystem<IRSystem::WIDGET_LUA_DISPATCH>();

        sol::state &lua = script.lua();
        sol::table launcher = lua.create_named_table("IRLauncher");
        IRLauncher::bindEngineOptions(lua, launcher);
        launcher["isInteger"] = &IRArgs::isIntegerToken;
        launcher["isFloat"] = &IRArgs::isFloatToken;
        launcher["setFieldBorder"] = [](lua_Integer id, sol::object color) {
            auto *widget = IRScript::detail::requireWidget<IRComponents::C_Widget>(
                id,
                "IRLauncher.setFieldBorder",
                "live widget"
            );
            widget->borderOverride_ = color.valid() && color.get_type() != sol::type::lua_nil
                                          ? IRScript::colorFromLua(color)
                                          : IRMath::Color{0, 0, 0, 0};
        };

        launcher["setPanelTitle"] = [](lua_Integer id, std::string title) {
            IRScript::detail::requireWidget<IRComponents::C_WidgetPanel>(
                id,
                "IRLauncher.setPanelTitle",
                "panel"
            )
                ->title_ = std::move(title);
        };

        // The worker owns only paths and catalog data. Conversion and widget
        // creation stay on the Lua thread, including on a failed scan.
        auto scan = std::make_shared<std::future<IRCatalog::Catalog>>();
        launcher["startupSeconds"] = [start = std::chrono::steady_clock::now()]() {
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        };
        launcher["now"] = []() {
            return std::chrono::duration<double>(
                       std::chrono::system_clock::now().time_since_epoch()
            )
                .count();
        };
        launcher["startCatalogScan"] = [root, scan](sol::table roots) {
            auto ids = IRScript::detail::stringList(roots, "IRLauncher.startCatalogScan");
            *scan = std::async(std::launch::async, [root, ids = std::move(ids)] {
                return IRCatalog::CatalogService(root).scanRoots(ids);
            });
        };
        launcher["pollCatalogScan"] = [scan, &script]() -> sol::optional<sol::table> {
            if (!scan->valid() ||
                scan->wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) {
                return sol::nullopt;
            }
            return IRScript::detail::catalogToLua(
                sol::state_view{script.lua().lua_state()},
                scan->get()
            );
        };
        launcher["scripted"] = []() { return IREngine::args().autoScreenshotWarmupFrames() > 0; };
        launcher["catalogRoot"] = []() { return IREngine::args().getString("--catalog-root"); };
        launcher["updateFailedLog"] = []() -> sol::optional<std::string> {
            std::string log = IREngine::args().getString("--update-failed");
            return log.empty() ? sol::nullopt : sol::optional<std::string>{std::move(log)};
        };
        launcher["supervisorFile"] = [root](bool checkouts) -> sol::optional<std::string> {
            auto text = IRLauncher::readSupervisorFile(root, checkouts);
            return text ? sol::optional<std::string>{std::move(*text)} : sol::nullopt;
        };
        launcher["runDir"] = []() -> sol::optional<std::string> {
            const auto runDir = IRLauncher::runDirectoryUnderRoot(*IREngine::toolRoot());
            return runDir ? sol::optional<std::string>{*runDir} : sol::nullopt;
        };
        launcher["childWindowMode"] = []() {
            return std::string{IRWindow::windowModeName(IRWindow::getWindow().getWindowMode())};
        };
        launcher["pointer"] = []() {
            const auto pos = IRPrefab::Layout::mousePositionInGuiTrixels();
            return std::make_tuple(pos.x, pos.y);
        };
        // The bottom pane is a drawer. Its title extends the narrow splitter
        // hit area without starting a floating panel or losing the grab offset.
        launcher["dragActivity"] = [anchor = -1](int leaf) mutable {
            auto &layout = IRPrefab::Layout::getLayout();
            auto &node = layout.nodes_.at(leaf);
            const auto &input = IREntity::singleton<IRComponents::C_WidgetInputFrame>();
            const int y = static_cast<int>(input.mouseGuiTrixel_.y);
            if (IRPrefab::Layout::getDraggedPanelNodeIdx() == leaf) {
                IRPrefab::Layout::cancelPanelDrag();
                anchor = node.size_.y + y;
            }
            if (!input.mouseLeftDown_) {
                anchor = -1;
            } else if (anchor >= 0) {
                node.spec_.value_ = static_cast<float>(
                    IRMath::clamp(anchor - y, node.spec_.minPx_, node.spec_.maxPx_)
                );
            }
        };
        // Gives the dock tree the canvas below the header, @p top GUI units tall.
        launcher["fitWindow"] = [](int top) {
            const IRMath::ivec2 pixels = IRRender::getRenderManager().getGameResolution();
            const int width = pixels.x / 2;
            const int height = pixels.y;
            IRPrefab::Layout::setRoot(
                IRPrefab::Layout::getLayout().root_,
                {0, top},
                {width, IRMath::max(1, height - top)},
                true
            );
            IRPrefab::Layout::compute();
            return std::make_tuple(width, height);
        };
        launcher["formatTime"] = &IRLauncher::formatTime;
        launcher["preset"] = []() { return std::string{IR_LAUNCHER_PRESET}; };
        launcher["session"] = []() { return IREngine::args().getEnum("--gui-session"); };
        // Makes a root fresh discovery reports the active root, or returns why
        // not; the stored or clicked id is never trusted on its own.
        launcher["selectRoot"] = [root](const std::string &id) -> sol::optional<std::string> {
            const auto roots = IRUtility::discoverWorktreeRoots(root);
            if (std::ranges::find(roots, id) == roots.end()) {
                return "'" + id + "' is not a discovered worktree root";
            }
            const auto selected = IREngine::selectToolRoot(id);
            return selected ? sol::nullopt : sol::optional<std::string>{selected.error()};
        };
        // `editor` / `open-folder` for the launcher's own files under the base
        // (its log, the update log); never a build, and the active root is
        // neither read nor moved.
        launcher["spawnBaseTool"] = [](const sol::table &table) {
            IREngine::ToolSpawnRequest request;
            request.scope_ = IREngine::ToolScope::BASE;
            bool hasTool = false;
            for (const auto &[key, value] : table) {
                if (key.get_type() != sol::type::string || value.get_type() != sol::type::string) {
                    throw sol::error{"IRLauncher.spawnBaseTool: keys and values must be strings"};
                }
                const std::string name = key.as<std::string>();
                const std::string text = value.as<std::string>();
                if (name == "tool" && (text == "editor" || text == "open-folder")) {
                    request.tool_ = text == "editor" ? IREngine::ToolName::EDITOR
                                                     : IREngine::ToolName::OPEN_FOLDER;
                    hasTool = true;
                } else if (name == "path") {
                    request.path_ = text;
                } else if (name == "editor") {
                    request.editor_ = text;
                } else {
                    throw sol::error{
                        "IRLauncher.spawnBaseTool: unknown key or tool '" + text + "'"
                    };
                }
            }
            if (!hasTool) {
                throw sol::error{"IRLauncher.spawnBaseTool: tool must be editor or open-folder"};
            }
            auto handle = IREngine::spawnTool(request);
            if (!handle.has_value()) {
                throw sol::error{"IRLauncher.spawnBaseTool: " + handle.error()};
            }
            return std::move(*handle);
        };
        // Only text previews and parser declarations need file contents. Never
        // execute a project's scripts or start its executable to inspect it.
        launcher["readProjectText"] =
            [root](const std::string &path) -> sol::optional<std::string> {
            const auto file = IRUtility::resolveContainedPath(root, path);
            std::error_code error;
            if (!file || !std::filesystem::is_regular_file(*file, error)) {
                return sol::nullopt;
            }
            std::ifstream stream(*file, std::ios::binary);
            if (!stream) {
                return sol::nullopt;
            }
            std::string text(512 * 1024, '\0');
            stream.read(text.data(), static_cast<std::streamsize>(text.size()));
            text.resize(static_cast<std::size_t>(stream.gcount()));
            return text.find('\0') == std::string::npos
                       ? sol::optional<std::string>{std::move(text)}
                       : sol::nullopt;
        };
        launcher["assetPath"] = [root](const std::string &path) {
            const auto resolved = IRUtility::resolveContainedPath(root, path);
            if (!resolved) {
                throw std::invalid_argument{"IRLauncher.assetPath: path leaves the tool root"};
            }
            return resolved->string();
        };
        // A failed save never holds the window open. A timed run shares the
        // interactive store but not the user's canvas, so it saves nothing.
        IRWindow::setCloseGuard([&script, &args]() {
            sol::protected_function onClose = script.lua()["IRLauncher"]["onClose"];
            if (onClose.valid() && args.exitAfterFrames() <= 0 && args.autoProfileFrames() <= 0) {
                if (const auto result = onClose(); !result.valid()) {
                    IR_LOG_ERROR("IRLauncher.onClose: {}", result.get<sol::error>().what());
                }
            }
            return true;
        });
        if (args.getFlag("--supervised") ||
            IRLauncher::g_session == IRLauncher::Session::UPDATE_STATUS) {
            launcher["requestUpdate"] = []() {
                IRLauncher::g_exitCode = IRLauncher::kUpdateRequestedExit;
                IRWindow::closeWindow();
            };
        }
        // Writes the request `ir-launcher` reads when this process exits with
        // kCheckoutSwitchExit and closes the window. The supervisor checks both
        // names against its own lists. Returns why it could not, or "".
        if (args.getFlag("--supervised")) {
            launcher["requestCheckoutSwitch"] =
                [root](const std::string &id, const std::string &to) {
                    const auto file = IRUtility::resolveContainedPath(
                        root,
                        IRUtility::envString(IRLauncher::kSupervisorRequestEnv)
                    );
                    std::string error = "the supervisor named no request file";
                    if (file && !std::filesystem::is_directory(*file)) {
                        error = IRUtility::writeFileAtomic(
                            *file,
                            fmt::format("checkout={}\nbranch={}\n", id, to)
                        );
                    }
                    if (error.empty()) {
                        IRLauncher::g_exitCode = IRLauncher::kCheckoutSwitchExit;
                        IRWindow::closeWindow();
                    }
                    return error;
                };
        }

        if (IRLauncher::g_session != IRLauncher::Session::NONE) {
            sol::table test = lua.create_named_table("IRTest");
            test["report"] = [](const std::string &key, const std::string &value) {
                IRLauncher::g_reports[key] = value;
            };
            test["mark"] = [](std::string name, lua_Integer id) {
                IRLauncher::g_script.mark(std::move(name), static_cast<IREntity::EntityId>(id));
            };
            test["entityCount"] = []() {
                return static_cast<lua_Integer>(IREntity::getLiveEntityCount());
            };
            test["imageProbe"] = [](lua_Integer id) {
                const auto color =
                    IRPrefab::GuiTest::imageCenterColor(static_cast<IREntity::EntityId>(id));
                if (!color) {
                    throw std::invalid_argument{"IRTest.imageProbe: id is not a decoded image"};
                }
                return fmt::format(
                    "{},{},{},{}",
                    color->red_,
                    color->green_,
                    color->blue_,
                    color->alpha_
                );
            };
        }
    });
}

void initSystems() {
    std::list<IRSystem::SystemId> inputPipeline = {
        IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST_GUI>(),
    };
    using Kind = IRComponents::WidgetKind;
    auto widgetInputSystems = IRPrefab::Widget::inputSystems(
        {Kind::BUTTON, Kind::CHECKBOX, Kind::DROPDOWN, Kind::TEXT_INPUT}
    );
    widgetInputSystems.insert(std::next(widgetInputSystems.begin()), IRLauncher::g_dispatchId);
    widgetInputSystems.insert(
        widgetInputSystems.end(),
        {IRSystem::System<IRSystem::WIDGET_INPUT_SPLITTER>::create(),
         IRSystem::System<IRSystem::WIDGET_INPUT_PANEL_DRAG>::create()}
    );
    inputPipeline.splice(inputPipeline.end(), widgetInputSystems);
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);
    IRSystem::registerPipeline(
        IRTime::Events::UPDATE,
        IRPrefab::Pipeline::voxelUpdate(
            {.omit_ = {
                 IRSystem::LOD_UPDATE,
                 IRSystem::REBUILD_GRID_VOXELS,
                 IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
             }}
        )
    );

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::SYNC_VIEWPORT_SUBJECTS>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::unlitWorld());
    auto widgetRenderSystems = IRPrefab::Widget::renderSystems(
        {Kind::PANEL,
         Kind::LABEL,
         Kind::BUTTON,
         Kind::TEXT_INPUT,
         Kind::CHECKBOX,
         Kind::IMAGE,
         Kind::DROPDOWN}
    );
    widgetRenderSystems.insert(
        std::next(widgetRenderSystems.begin()),
        IRSystem::createSystem<IRSystem::LAYOUT_COMPUTE>()
    );
    // The dropdown renderer is the list's last entry, so an open strip covers the splitters.
    const auto last = std::prev(widgetRenderSystems.end());
    widgetRenderSystems.insert(last, IRSystem::System<IRSystem::WIDGET_RENDER_SPLITTER>::create());
    renderPipeline.splice(renderPipeline.end(), widgetRenderSystems);
    renderPipeline.push_back(IRSystem::System<IRSystem::WIDGET_RENDER_DOCK_PREVIEW>::create());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.omit_ = {IRSystem::FRAMEBUFFER_TO_SCREEN, IRSystem::GUI_CANVAS_TO_SCREEN}}
        )
    );
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::VIEWPORT_TO_FRAMEBUFFER>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()},
             .omit_ = {IRSystem::TRIXEL_TO_FRAMEBUFFER}}
        )
    );

    if (IRLauncher::g_autoWarmupFrames > 0) {
        const auto session = static_cast<std::size_t>(IRLauncher::g_session);
        IRLauncher::g_script.load(IRLauncher::kSessionTables[session].shots_);
        const std::span<const IRVideo::GuiTestShot> shots = IRLauncher::g_script.shots();
        IRVideo::GuiTestConfig config{};
        config.warmupFrames_ = IRLauncher::g_autoWarmupFrames;
        config.settleFrames_ = 3;
        config.shots_ = shots.data();
        config.numShots_ = static_cast<int>(shots.size());
        config.onAssertFrame_ = &IRLauncher::onGuiAssertFrame;
        renderPipeline.push_back(IRVideo::createGuiTestSystem(config));
    }

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}
