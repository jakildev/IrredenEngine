#ifndef IR_LAUNCHER_SESSION_SHOTS_HPP
#define IR_LAUNCHER_SESSION_SHOTS_HPP

// The shot tables of the launcher's scripted GUI sessions. What each session
// proves is in main_lua.cpp, beside its assertions.

#include "session_targets.hpp"

#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_video.hpp>

#include <cstddef>

namespace IRLauncher {

enum class Session {
    NONE,
    CATALOG_TREE,
    DETAILS_BUILD,
    DETAILS_PACKAGE,
    OPTION_HELP,
    RUN_HAND_OFF,
    SETTINGS_ROUNDTRIP,
    ASSET_PREVIEW,
    THUMBNAIL_CHAIN,
    DOCKSPACE_ROUNDTRIP,
    UPDATE_STATUS,
    MULTI_ROOT,
    LAYOUT_CLOSE,
    LAYOUT_REOPEN,
    CHECKOUT_SWITCH,
};

/// The `--gui-session` spellings, in `Session` order.
constexpr const char *kSessionNames[] = {
    "none",
    "catalog_tree",
    "details_build",
    "details_package",
    "option_help",
    "run_hand_off",
    "settings_roundtrip",
    "asset_preview",
    "thumbnail_chain",
    "dockspace_roundtrip",
    "update_status",
    "multi_root",
    "layout_close",
    "layout_reopen",
    "checkout_switch"
};

// Steps name the control they click; the scripts mark each one as they build
// it, and session_targets.hpp finds its live position.

using Event = IRVideo::GuiInputEvent;
using EventType = IRVideo::GuiInputEvent::Type;
using Spot = Target::Spot;

// Visible rows, the first at 0.
constexpr Target kTreeRows[] = {
    {"treeRow0"}, {"treeRow1"}, {"treeRow2"}, {"treeRow3"}, {"treeRow4"}, {"treeRow5"}
};
constexpr Target treeRow(int row) {
    return kTreeRows[row];
}
constexpr Target kFilter{"filter"};
constexpr Target kBuildFirstTarget{"build"};
constexpr Target kBuildRunFirstTarget{"buildRun"};
constexpr Target kRunFirstTarget{"run"};
constexpr Target kPackageFirstTarget{"package"};
constexpr Target kFavourite{"favourite"};
constexpr Target kFixtures{"fixtures"};
constexpr Target kFirstSourceRow{"source0"};
constexpr Target kSettings{"settings"};
constexpr Target kEditorHeader{"editor"};
constexpr Target kEditorItem1{"editor", Spot::DROPDOWN_ITEM, 0};
constexpr Target kEditorItem2{"editor", Spot::DROPDOWN_ITEM, 1};
constexpr Target kSettingsSave{"settingsSave"};
constexpr Target kSettingsRevert{"settingsRevert"};
constexpr Target kSettingsClose{"settingsClose"};

constexpr Step move(int frame, Target at) {
    return {{frame, EventType::MOVE}, at};
}
constexpr Step press(int frame, IRInput::KeyMouseButtons button) {
    return {{frame, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), button}, {}};
}
constexpr Step release(int frame, IRInput::KeyMouseButtons button) {
    return {{frame, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), button}, {}};
}

#define IR_LAUNCHER_CLICK(frame, at)                                                               \
    move(frame, at), press((frame) + 1, IRInput::kMouseButtonLeft),                                \
        release((frame) + 2, IRInput::kMouseButtonLeft)
#define IR_LAUNCHER_DRAG(frame, from, to)                                                          \
    move(frame, from), press((frame) + 1, IRInput::kMouseButtonLeft), move((frame) + 4, to),       \
        release((frame) + 5, IRInput::kMouseButtonLeft)
#define IR_LAUNCHER_KEY(frame, key) press(frame, key), release((frame) + 1, key)

constexpr Target kAwayFromWidgets{"logPanel"};

constexpr Step kTreeFoldEvents[] = {IR_LAUNCHER_CLICK(0, treeRow(1))};
constexpr Step kTreeFilterEvents[] = {
    IR_LAUNCHER_CLICK(0, treeRow(1)),
    IR_LAUNCHER_CLICK(4, kFilter),
    IR_LAUNCHER_KEY(8, IRInput::kKeyButtonB),
    IR_LAUNCHER_KEY(10, IRInput::kKeyButtonE),
    IR_LAUNCHER_KEY(12, IRInput::kKeyButtonT),
    IR_LAUNCHER_KEY(14, IRInput::kKeyButtonA),
};
// Enter drops the filter's focus, Escape (now uncaptured) clears it, and `/`
// focuses it again with the pointer away from every widget.
constexpr Step kTreeSlashFocusEvents[] = {
    move(0, kAwayFromWidgets),
    IR_LAUNCHER_KEY(0, IRInput::kKeyButtonEnter),
    IR_LAUNCHER_KEY(4, IRInput::kKeyButtonEscape),
    IR_LAUNCHER_KEY(8, IRInput::kKeyButtonSlash),
    IR_LAUNCHER_KEY(12, IRInput::kKeyButtonA),
    IR_LAUNCHER_KEY(14, IRInput::kKeyButtonL),
    IR_LAUNCHER_KEY(16, IRInput::kKeyButtonP),
};
constexpr Step kShowFixturesEvents[] = {IR_LAUNCHER_CLICK(0, kFixtures)};
// The `alp` filter still holds, so Alpha is the third row.
constexpr Step kOpenSourceEvents[] = {
    IR_LAUNCHER_CLICK(0, treeRow(2)),
    IR_LAUNCHER_CLICK(6, kFirstSourceRow),
    move(30, kAwayFromWidgets),
};
// option_help: the scripts select the fixture whose target registers both options.
constexpr Target kScaleModeOption{"option:--scale-mode"};
constexpr Target kPlainOption{"option:--plain-count"};
constexpr Target kWindowModeOption{"option:--window-mode"};
constexpr Target kTargetOptionsTab{"optionTab:Target"};
constexpr Target kEngineOptionsTab{"optionTab:Engine"};
constexpr Step kAwayEvents[] = {move(0, kAwayFromWidgets), move(8, kAwayFromWidgets)};
constexpr Step kHoverScaleModeEvents[] = {move(0, kScaleModeOption), move(8, kScaleModeOption)};
constexpr Step kHoverPlainEvents[] = {move(0, kPlainOption), move(8, kPlainOption)};
constexpr Step kHoverWindowModeEvents[] = {
    IR_LAUNCHER_CLICK(0, kEngineOptionsTab),
    move(8, kWindowModeOption),
    move(16, kWindowModeOption),
};
// The old Build key first, then the new one; only the second starts the stub.
constexpr Step kReboundEvents[] = {
    move(0, kAwayFromWidgets),
    IR_LAUNCHER_KEY(6, IRInput::kKeyButtonB),
    IR_LAUNCHER_KEY(14, IRInput::kKeyButtonN),
    move(80, kAwayFromWidgets),
};
constexpr Step kOptionErrorEvents[] = {
    IR_LAUNCHER_CLICK(0, kTargetOptionsTab),
    IR_LAUNCHER_CLICK(8, kPlainOption),
    IR_LAUNCHER_KEY(16, IRInput::kKeyButtonX),
    move(22, kScaleModeOption),
    move(30, kScaleModeOption),
};
constexpr Step kBuildEvents[] = {
    IR_LAUNCHER_CLICK(0, treeRow(2)),
    IR_LAUNCHER_CLICK(6, kBuildFirstTarget),
    move(60, kBuildFirstTarget),
};
constexpr Step kSelectAlphaEvents[] = {IR_LAUNCHER_CLICK(0, treeRow(2))};
constexpr Step kPackageEvents[] = {
    IR_LAUNCHER_CLICK(0, kPackageFirstTarget),
    move(60, kPackageFirstTarget),
};
constexpr Step kSelectBetaEvents[] = {IR_LAUNCHER_CLICK(0, treeRow(4))};
constexpr Step kRunEvents[] = {
    IR_LAUNCHER_CLICK(0, treeRow(4)),
    IR_LAUNCHER_CLICK(6, kRunFirstTarget),
    move(90, kRunFirstTarget),
};
constexpr Step kFavouriteEvents[] = {
    IR_LAUNCHER_CLICK(0, treeRow(2)),
    IR_LAUNCHER_CLICK(6, kFavourite),
};
constexpr Target kAssetVoxelTab{"assetTab:voxel_set"};
constexpr Target kAssetPrefabTab{"assetTab:prefab"};
constexpr Target kAssetPngTab{"assetTab:png"};
constexpr Target kAssetRow0{"assetRow0"};
constexpr Target kAssetRow1{"assetRow1"};
constexpr Step kAssetPreviewEvents[] = {
    IR_LAUNCHER_CLICK(0, kAssetPngTab),
    IR_LAUNCHER_CLICK(8, kAssetRow0),
    IR_LAUNCHER_CLICK(20, kAssetVoxelTab),
    IR_LAUNCHER_CLICK(28, kAssetRow0),
};
constexpr Step kAssetOversizeEvents[] = {IR_LAUNCHER_CLICK(0, kAssetRow1)};
constexpr Step kAssetPrefabEvents[] = {
    IR_LAUNCHER_CLICK(0, kAssetPrefabTab),
    IR_LAUNCHER_CLICK(8, kAssetRow0),
};
constexpr Step kOpenSettingsEvents[] = {IR_LAUNCHER_CLICK(0, kSettings)};
// checkout_switch: every fixture checkout is on its first branch.
constexpr Target kCheckoutPage{"checkoutPage"};
constexpr Target kCheckoutPick{"checkoutPick"};
constexpr Target kCheckoutPickItem4{"checkoutPick", Spot::DROPDOWN_ITEM, 3};
constexpr Target kCheckoutBranch{"checkoutBranch"};
constexpr Target kCheckoutBranchItem2{"checkoutBranch", Spot::DROPDOWN_ITEM, 1};
constexpr Target kCheckoutSwitch{"checkoutSwitch"};
constexpr Step kCheckoutSameEvents[] = {
    IR_LAUNCHER_CLICK(0, kSettings),
    IR_LAUNCHER_CLICK(8, kCheckoutPage),
    IR_LAUNCHER_CLICK(16, kCheckoutSwitch),
    move(24, kAwayFromWidgets),
};
constexpr Step kCheckoutFourthEvents[] = {
    IR_LAUNCHER_CLICK(0, kCheckoutPick),
    IR_LAUNCHER_CLICK(8, kCheckoutPickItem4),
    IR_LAUNCHER_CLICK(16, kCheckoutBranch),
    IR_LAUNCHER_CLICK(24, kCheckoutBranchItem2),
    IR_LAUNCHER_CLICK(32, kCheckoutSwitch),
    move(40, kAwayFromWidgets),
};
constexpr Step kSaveEvents[] = {
    IR_LAUNCHER_CLICK(0, kSettings),
    IR_LAUNCHER_CLICK(6, kEditorHeader),
    IR_LAUNCHER_CLICK(12, kEditorItem2),
    IR_LAUNCHER_CLICK(18, kSettingsSave),
};
constexpr Step kMutateEvents[] = {
    IR_LAUNCHER_CLICK(0, kEditorHeader),
    IR_LAUNCHER_CLICK(6, kEditorItem1),
    IR_LAUNCHER_CLICK(12, kSettingsClose),
    IR_LAUNCHER_CLICK(18, kFavourite),
};
constexpr Step kRevertEvents[] = {
    IR_LAUNCHER_CLICK(0, kSettings),
    IR_LAUNCHER_CLICK(6, kSettingsRevert),
};
constexpr int kCatalogWidth = 200;
constexpr int kCatalogWidthSaved = 230;
constexpr int kCatalogWidthMutated = 250;
constexpr Target kCatalogSplitter{"treePanel", Spot::SPLITTER, kCatalogWidth};
constexpr Target kCatalogSplitterSaved{"treePanel", Spot::SPLITTER, kCatalogWidthSaved};
constexpr Target kCatalogSplitterMutated{"treePanel", Spot::SPLITTER, kCatalogWidthMutated};
constexpr Target kAssetsTitle{"assetsPanel", Spot::TITLE_BAR};
constexpr Target kDetailsDockTarget{"detailsPanel"};
constexpr Step kDockSaveEvents[] = {IR_LAUNCHER_DRAG(0, kCatalogSplitter, kCatalogSplitterSaved)};
constexpr Step kDockDefaultRevertEvents[] = {
    IR_LAUNCHER_DRAG(0, kCatalogSplitter, kCatalogSplitterSaved),
    IR_LAUNCHER_CLICK(10, kSettings),
    IR_LAUNCHER_CLICK(16, kSettingsRevert),
    IR_LAUNCHER_CLICK(22, kSettingsClose),
    move(30, kAwayFromWidgets),
};
constexpr Step kDockPersistEvents[] = {
    IR_LAUNCHER_CLICK(0, kSettings),
    IR_LAUNCHER_CLICK(8, kSettingsSave),
    move(18, kSettingsSave),
};
constexpr Step kDockRevertEvents[] = {
    IR_LAUNCHER_DRAG(0, kCatalogSplitterSaved, kCatalogSplitterMutated),
    IR_LAUNCHER_CLICK(10, kSettingsRevert),
    move(18, kSettingsRevert),
};
constexpr Step kDockSwapEvents[] = {IR_LAUNCHER_DRAG(0, kAssetsTitle, kDetailsDockTarget)};
// multi_root: with both roots configured the tree rows are `.`, its `multi`
// group, Base One, the worktree, its `multi` group, Second One.
constexpr Target kAddFirstWorktree{"worktree0"};
constexpr Target kPickerHeader{"picker"};
constexpr Target kPickerItem2{"picker", Spot::DROPDOWN_ITEM, 1};
constexpr Target kPresetHeader{"preset"};
constexpr Target kPresetItem2{"preset", Spot::DROPDOWN_ITEM, 1};
constexpr Target kPresetItem3{"preset", Spot::DROPDOWN_ITEM, 2};
constexpr int kBaseOneRow = 2;
constexpr int kSecondGroupRow = 4;
constexpr int kSecondOneRow = 5;
constexpr Step kMultiAddEvents[] = {
    IR_LAUNCHER_CLICK(0, kSettings),
    IR_LAUNCHER_CLICK(8, kAddFirstWorktree),
    IR_LAUNCHER_CLICK(16, kSettingsClose),
    move(24, kAwayFromWidgets),
};
constexpr Step kMultiSwitchEvents[] = {
    IR_LAUNCHER_CLICK(0, kPickerHeader),
    IR_LAUNCHER_CLICK(8, kPickerItem2),
    move(16, kAwayFromWidgets),
};
// Each action waits out the previous one: one child at a time.
constexpr Step kMultiActionEvents[] = {
    IR_LAUNCHER_CLICK(0, treeRow(kBaseOneRow)),
    IR_LAUNCHER_CLICK(6, kBuildFirstTarget),
    IR_LAUNCHER_CLICK(60, kRunFirstTarget),
    IR_LAUNCHER_CLICK(120, treeRow(kSecondOneRow)),
    IR_LAUNCHER_CLICK(126, kBuildRunFirstTarget),
    IR_LAUNCHER_CLICK(240, kPackageFirstTarget),
    move(300, kAwayFromWidgets),
};
constexpr Step kMultiSettingsEvents[] = {
    IR_LAUNCHER_CLICK(0, treeRow(kBaseOneRow)),
    IR_LAUNCHER_CLICK(6, kPresetHeader),
    IR_LAUNCHER_CLICK(12, kPresetItem2),
    IR_LAUNCHER_CLICK(20, treeRow(kSecondOneRow)),
    IR_LAUNCHER_CLICK(26, kPresetHeader),
    IR_LAUNCHER_CLICK(32, kPresetItem3),
    IR_LAUNCHER_CLICK(40, kSettings),
    IR_LAUNCHER_CLICK(46, kSettingsSave),
    IR_LAUNCHER_CLICK(52, kSettingsRevert),
    IR_LAUNCHER_CLICK(60, treeRow(kSecondGroupRow)),
    IR_LAUNCHER_CLICK(66, kSettingsSave),
    IR_LAUNCHER_CLICK(72, kSettingsRevert),
    move(80, kAwayFromWidgets),
};
constexpr Step kMultiReselectEvents[] = {
    IR_LAUNCHER_CLICK(0, kSettingsClose),
    IR_LAUNCHER_CLICK(6, treeRow(kSecondGroupRow)),
    IR_LAUNCHER_CLICK(12, treeRow(kSecondOneRow)),
    move(18, kAwayFromWidgets),
};
// Frames for main.lua to read the shot's status file and rebuild the header.
constexpr Step kStatusEvents[] = {move(0, kAwayFromWidgets), move(12, kAwayFromWidgets)};
// The worktree is deleted before this shot's first event (onGuiAssertFrame).
constexpr Step kMultiVanishedEvents[] = {
    IR_LAUNCHER_CLICK(4, kBuildFirstTarget),
    IR_LAUNCHER_CLICK(10, kSettings),
    IR_LAUNCHER_CLICK(16, kSettingsRevert),
    move(24, kAwayFromWidgets),
};

#undef IR_LAUNCHER_CLICK
#undef IR_LAUNCHER_DRAG
#undef IR_LAUNCHER_KEY

constexpr SessionShot shot(const char *label) {
    return {label, {}};
}
template <std::size_t N> constexpr SessionShot shot(const char *label, const Step (&steps)[N]) {
    return {label, steps};
}

constexpr SessionShot kMainShots[] = {shot("launcher_main")};
constexpr SessionShot kCatalogTreeShots[] = {
    shot("catalog_tree_groups"),
    shot("catalog_tree_fold", kTreeFoldEvents),
    shot("catalog_tree_filter", kTreeFilterEvents),
    shot("catalog_tree_slash_focus", kTreeSlashFocusEvents),
    shot("catalog_tree_show_fixtures", kShowFixturesEvents),
    shot("catalog_tree_open_source", kOpenSourceEvents),
};
constexpr SessionShot kDetailsBuildShots[] = {shot("details_build", kBuildEvents)};
constexpr SessionShot kDetailsPackageShots[] = {
    shot("package_control_shown", kSelectAlphaEvents),
    shot("package_built", kPackageEvents),
    shot("package_control_absent", kSelectBetaEvents),
};
constexpr SessionShot kOptionHelpShots[] = {
    shot("option_help_shortcuts", kAwayEvents),
    shot("option_help_scale_mode", kHoverScaleModeEvents),
    shot("option_help_no_fact", kHoverPlainEvents),
    shot("option_help_pointer_left", kAwayEvents),
    shot("option_help_window_mode", kHoverWindowModeEvents),
    shot("option_help_rebound", kReboundEvents),
    shot("option_help_error", kOptionErrorEvents),
};
constexpr int kOptionHelpReboundShot = 5;
constexpr SessionShot kRunHandOffShots[] = {shot("run_hand_off", kRunEvents)};
constexpr SessionShot kSettingsShots[] = {
    shot("settings_favourite", kFavouriteEvents),
    shot("settings_editor_fallback", kOpenSettingsEvents),
    shot("settings_save", kSaveEvents),
    shot("settings_mutate", kMutateEvents),
    shot("settings_revert", kRevertEvents),
};
constexpr SessionShot kAssetPreviewShots[] = {
    shot("asset_preview_switch", kAssetPreviewEvents),
    shot("asset_preview_oversize", kAssetOversizeEvents),
    shot("asset_preview_prefab", kAssetPrefabEvents),
};
constexpr SessionShot kThumbnailShots[] = {shot("thumbnail_chain")};
constexpr SessionShot kDockspaceShots[] = {
    shot("dockspace_initial"),
    shot("dockspace_default_reverted", kDockDefaultRevertEvents),
    shot("dockspace_resized", kDockSaveEvents),
    shot("dockspace_save_clicked", kDockPersistEvents),
    shot("dockspace_saved"),
    shot("dockspace_reverted", kDockRevertEvents),
    shot("dockspace_swapped", kDockSwapEvents),
};

constexpr SessionShot kLayoutCloseShots[] = {
    shot("layout_close_initial"),
    shot("layout_close_unsaved_favourite", kFavouriteEvents),
    shot("layout_close_dragged", kDockSaveEvents),
};
constexpr SessionShot kLayoutReopenShots[] = {shot("layout_reopen_restored")};

constexpr SessionShot kUpdateStatusShots[] = {
    shot("update_status_skipped", kStatusEvents),
    shot("update_status_failed", kStatusEvents),
    shot("update_status_ready", kStatusEvents),
    shot("update_status_current", kStatusEvents),
};

constexpr SessionShot kCheckoutSwitchShots[] = {
    shot("checkout_same_branch", kCheckoutSameEvents),
    shot("checkout_fourth_switch", kCheckoutFourthEvents),
};

constexpr SessionShot kMultiRootShots[] = {
    shot("multi_root_discovered"),
    shot("multi_root_added", kMultiAddEvents),
    shot("multi_root_switched", kMultiSwitchEvents),
    shot("multi_root_actions", kMultiActionEvents),
    shot("multi_root_settings", kMultiSettingsEvents),
    shot("multi_root_reselected", kMultiReselectEvents),
    shot("multi_root_vanished", kMultiVanishedEvents),
};
constexpr int kMultiRootVanishedShot = 6;

} // namespace IRLauncher

#endif /* IR_LAUNCHER_SESSION_SHOTS_HPP */
