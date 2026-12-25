#include "gui_shot_assertions.hpp"
#include "pointer_pick_fixtures.hpp"
#include "screen_probe.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/common/sim_clock.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/settings_menu.hpp>
#include <irreden/render/widgets.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>

#include <string>

namespace IRShapeDebug {
namespace {

using IRPrefab::GuiTest::Assertion;
using IRPrefab::GuiTest::predicate;

struct LuaSettingContext {
    const ShapeDebugState &state_;
    bool expected_;
};

// Screen-target pixel under a cursor resting at the hover oracle's row target.
IRMath::ivec2 hoverOraclePixel(const ShapeDebugState &state) {
    const vec2 px =
        IRRender::windowPointsToFramebufferPx(vec2(state.hoverPixel_.hoverEvents_[0].screenPx_));
    return IRMath::ivec2{
        static_cast<int>(IRMath::floor(px.x)),
        static_cast<int>(IRMath::floor(px.y))
    };
}

// A change smaller than this is not a repaint; the idle and hover fills differ
// by 20 or more in every channel.
constexpr int kHoverRepaintMinDelta = 8;

bool hoverIdlePixelPredicate(const void *context, std::string &actual) {
    ShapeDebugState &state = static_cast<const LatchContext *>(context)->state_;
    const IRMath::ivec2 px = hoverOraclePixel(state);
    if (!state.screenProbe_.contains(px)) {
        actual = state.screenProbe_.valid_ ? "target-off-frame" : "no-readback";
        return false;
    }
    state.hoverPixel_.idle_ = state.screenProbe_.at(px);
    state.hoverPixel_.idleSampled_ = true;
    actual = "rgb=" + colorString(state.hoverPixel_.idle_) + " px=" + std::to_string(px.x) + "," +
             std::to_string(px.y);
    return true;
}

bool hoverRowPixelPredicate(const void *context, std::string &actual) {
    const auto &state = *static_cast<const ShapeDebugState *>(context);
    const IRMath::ivec2 px = hoverOraclePixel(state);
    if (!state.screenProbe_.contains(px) || !state.hoverPixel_.idleSampled_) {
        actual = state.screenProbe_.valid_ ? "no-idle-sample" : "no-readback";
        return false;
    }
    const Color hovered = state.screenProbe_.at(px);
    actual = "rgb=" + colorString(hovered) + " idle=" + colorString(state.hoverPixel_.idle_) +
             " px=" + std::to_string(px.x) + "," + std::to_string(px.y);
    return !colorsMatch(hovered, state.hoverPixel_.idle_, kHoverRepaintMinDelta - 1);
}

constexpr bool kExpectVisible = true;
constexpr bool kExpectHidden = false;

bool settingsMenuOpenPredicate(const void *context, std::string &actual) {
    const bool expected = *static_cast<const bool *>(context);
    const bool open = IRPrefab::SettingsMenu::isOpen();
    actual = open ? "open" : "closed";
    return open == expected;
}

// The toggle flag alone cannot distinguish "the menu opened" from "the command
// fired but the system never built anything". Live rows are that evidence, and
// on the closed shot they prove teardown actually destroyed the widgets rather
// than leaving them on the canvas.
bool settingsMenuRowsPredicate(const void *context, std::string &actual) {
    const bool expectRows = *static_cast<const bool *>(context);
    const int rows = IRPrefab::SettingsMenu::liveRowCount();
    actual = std::to_string(rows);
    return expectRows ? rows > 0 : rows == 0;
}

std::string guiRectString(const IRPrefab::GuiRect &rect) {
    return std::to_string(rect.pos_.x) + "," + std::to_string(rect.pos_.y) + "+" +
           std::to_string(rect.size_.x) + "x" + std::to_string(rect.size_.y);
}

bool settingsMenuLayoutPredicate(const void *, std::string &actual) {
    const IRPrefab::GuiRect panel = IRPrefab::SettingsMenu::panelRect();
    bool valid = panel.size_.x > 0 && panel.size_.y > 0;
    actual = "stacked=" + std::to_string(IRPrefab::SettingsMenu::enumRowsStacked() ? 1 : 0) +
             " panel=" + guiRectString(panel);
    const int rowCount = IRPrefab::SettingsMenu::liveRowCount();
    for (int i = 0; i < rowCount; ++i) {
        const IRPrefab::GuiRect control = IRPrefab::SettingsMenu::rowControlRect(i);
        actual += " row" + std::to_string(i) + "-control=" + guiRectString(control);
        valid = IRPrefab::contains(panel, control) && valid;
    }
    for (const int index : {kRotationPivotSettingIndex, kDebugOverlaySettingIndex}) {
        const IRPrefab::GuiRect label = IRPrefab::SettingsMenu::rowLabelRect(index);
        const IRPrefab::GuiRect control = IRPrefab::SettingsMenu::rowControlRect(index);
        actual += " row" + std::to_string(index) + "-label=" + guiRectString(label);
        valid = IRPrefab::contains(panel, label) && !IRPrefab::intersects(label, control) && valid;
    }
    return valid;
}

// Widget-side half of the click: the checkbox latched.
bool pauseCheckboxPredicate(const void *context, std::string &actual) {
    const bool expected = *static_cast<const bool *>(context);
    const EntityId widget = IRPrefab::SettingsMenu::rowWidget(kPauseSettingIndex);
    if (widget == IREntity::kNullEntity) {
        actual = "no-widget";
        return false;
    }
    const bool checked = IRPrefab::Widget::checkboxState(widget);
    actual = checked ? "checked" : "unchecked";
    return checked == expected;
}

// Engine-side half: the registered setter actually ran and stopped the clock.
// This is the assertion that fails if the menu renders and latches but never
// reaches the setting behind it.
bool simPausedPredicate(const void *context, std::string &actual) {
    const bool expected = *static_cast<const bool *>(context);
    const bool paused = IRSim::isPaused();
    actual = paused ? "paused" : "running";
    return paused == expected;
}

const Assertion kMenuOpenAssertions[] = {
    predicate(&settingsMenuOpenPredicate, &kExpectVisible, "menu_open"),
    predicate(&settingsMenuRowsPredicate, &kExpectVisible, "rows_spawned"),
    predicate(&settingsMenuLayoutPredicate, nullptr, "settings_rows_inside_panel"),
};

const Assertion kMenuPauseOnAssertions[] = {
    predicate(&pauseCheckboxPredicate, &kExpectVisible, "checkbox_checked"),
    predicate(&simPausedPredicate, &kExpectVisible, "sim_paused"),
};

const Assertion kMenuPauseOffAssertions[] = {
    predicate(&pauseCheckboxPredicate, &kExpectHidden, "checkbox_unchecked"),
    predicate(&simPausedPredicate, &kExpectHidden, "sim_running"),
};

// The render-side half of a live toggle: the setter did not merely flip a
// global, it re-applied the tint flag onto the shapes the shader reads. Without
// this, `applyTintFlags()` could silently no-op and the capture would look
// unchanged for a reason no assertion names.
bool shapeCheckerboardFlagPredicate(const void *context, std::string &actual) {
    const bool expected = *static_cast<const bool *>(context);
    int flagged = 0;
    int total = 0;
    IREntity::forEachComponent<C_ShapeDescriptor>([&flagged,
                                                   &total](EntityId &, C_ShapeDescriptor &desc) {
        ++total;
        if ((desc.flags_ & IRRender::SHAPE_FLAG_CHECKERBOARD) != 0) {
            ++flagged;
        }
    });
    actual = std::to_string(flagged) + "/" + std::to_string(total) + " flagged";
    return expected ? (total > 0 && flagged == total) : flagged == 0;
}

const Assertion kMenuCheckerboardOnAssertions[] = {
    predicate(&pauseCheckboxPredicate, &kExpectHidden, "pause_still_off"),
    predicate(&shapeCheckerboardFlagPredicate, &kExpectVisible, "shapes_checkerboard_flagged"),
};

bool luaSettingPredicate(const void *context, std::string &actual) {
    const auto &[state, expected] = *static_cast<const LuaSettingContext *>(context);
    const bool value = state.settingsLua_ != nullptr &&
                       state.settingsLua_->lua()["shapeDebugLuaSetting"].get_or(false);
    actual = value ? "enabled" : "disabled";
    return value == expected;
}

const Assertion kMenuClosedAssertions[] = {
    predicate(&settingsMenuOpenPredicate, &kExpectHidden, "menu_closed"),
    predicate(&settingsMenuRowsPredicate, &kExpectHidden, "rows_destroyed"),
};

// --- Enum-row (dropdown) predicates ----------------------------------------
//
// Each of the two ENUM settings is driven by two clicks (expand, then pick an
// item) and asserted on both halves, like the pause checkbox: the dropdown
// latched the index AND the engine-side getter moved.

// Which registered setting's row, and what its dropdown / engine value should
// read there. One struct serves every enum-row assertion so the predicates stay
// parameterized by data rather than duplicated per setting.
struct EnumExpectation {
    int settingIndex_;
    int value_;
};

constexpr EnumExpectation kPivotDropdownOrigin{kRotationPivotSettingIndex, kPivotOrigin};
constexpr EnumExpectation kOverlayDropdownAo{kDebugOverlaySettingIndex, kOverlayAo};
constexpr EnumExpectation kPivotDropdownExpanded{kRotationPivotSettingIndex, 1};
constexpr EnumExpectation kPivotDropdownCollapsed{kRotationPivotSettingIndex, 0};
constexpr EnumExpectation kOverlayDropdownExpanded{kDebugOverlaySettingIndex, 1};

// Widget-side half of an enum click: the dropdown latched the picked index.
bool enumDropdownIndexPredicate(const void *context, std::string &actual) {
    const auto &expected = *static_cast<const EnumExpectation *>(context);
    const EntityId widget = IRPrefab::SettingsMenu::rowWidget(expected.settingIndex_);
    if (widget == IREntity::kNullEntity) {
        actual = "no-widget";
        return false;
    }
    const int index = IRPrefab::Widget::dropdownSelectedIndex(widget);
    actual = "index=" + std::to_string(index);
    return index == expected.value_;
}

// A dropdown only shows its item strip between the two clicks, so this is what
// distinguishes "the expand click landed" from "the row never reacted" — and, on
// the item shot, that picking a row collapsed it again.
bool enumDropdownOpenPredicate(const void *context, std::string &actual) {
    const auto &expected = *static_cast<const EnumExpectation *>(context);
    const EntityId widget = IRPrefab::SettingsMenu::rowWidget(expected.settingIndex_);
    if (widget == IREntity::kNullEntity) {
        actual = "no-widget";
        return false;
    }
    const bool open = IRPrefab::Widget::isDropdownOpen(widget);
    actual = open ? "expanded" : "collapsed";
    return open == (expected.value_ != 0);
}

// Engine-side half: the registered setter reached IRRender. These are the
// assertions that fail if the dropdown latches an index the setting never sees.
bool rotationPivotPredicate(const void *context, std::string &actual) {
    const int expected = *static_cast<const int *>(context);
    const int mode = static_cast<int>(IRRender::getRotationPivotMode());
    actual = "pivot=" + std::to_string(mode);
    return mode == expected;
}

bool debugOverlayPredicate(const void *context, std::string &actual) {
    const int expected = *static_cast<const int *>(context);
    const int mode = static_cast<int>(IRRender::getDebugOverlay());
    actual = "overlay=" + std::to_string(mode);
    return mode == expected;
}

// The QUIT button's only observable is engine-side: the click asked the window
// to close. That click also ends the run, so onHelpOverlayAssertFrame evaluates
// it without waiting for a capture frame.
bool windowCloseRequestedPredicate(const void *context, std::string &actual) {
    const bool expected = *static_cast<const bool *>(context);
    const bool requested = IRWindow::isCloseRequested();
    actual = requested ? "close-requested" : "still-open";
    return requested == expected;
}

const Assertion kMenuPivotBeforeAssertions[] = {
    predicate(&rotationPivotPredicate, &kPivotCameraCenter, "pivot_default"),
    predicate(&enumDropdownOpenPredicate, &kPivotDropdownCollapsed, "pivot_dropdown_collapsed"),
};

const Assertion kMenuPivotExpandAssertions[] = {
    predicate(&enumDropdownOpenPredicate, &kPivotDropdownExpanded, "pivot_dropdown_expanded"),
    // Expanding must not write the setting — otherwise the item click below
    // would be asserting a change that the header click already made.
    predicate(&rotationPivotPredicate, &kPivotCameraCenter, "pivot_unchanged_by_expand"),
};

const Assertion kMenuPivotOriginAssertions[] = {
    predicate(&enumDropdownIndexPredicate, &kPivotDropdownOrigin, "pivot_dropdown_origin"),
    predicate(&rotationPivotPredicate, &kPivotOrigin, "pivot_mode_origin"),
    predicate(&enumDropdownOpenPredicate, &kPivotDropdownCollapsed, "pivot_dropdown_collapsed"),
};

const Assertion kMenuOverlayBeforeAssertions[] = {
    predicate(&debugOverlayPredicate, &kOverlayNone, "overlay_default"),
};

const Assertion kMenuOverlayExpandAssertions[] = {
    predicate(&enumDropdownOpenPredicate, &kOverlayDropdownExpanded, "overlay_dropdown_expanded"),
};

const Assertion kMenuOverlayAoAssertions[] = {
    predicate(&enumDropdownIndexPredicate, &kOverlayDropdownAo, "overlay_dropdown_ao"),
    predicate(&debugOverlayPredicate, &kOverlayAo, "overlay_mode_ao"),
};

// A second open rebuilds every widget from the settings' *current* getters, so
// the pivot dropdown must come back on ORIGIN — the value the earlier click
// wrote, not the CAMERA_CENTER the first open latched.
const Assertion kMenuReopenedAssertions[] = {
    predicate(&settingsMenuOpenPredicate, &kExpectVisible, "menu_reopened"),
    predicate(&settingsMenuRowsPredicate, &kExpectVisible, "rows_respawned"),
    predicate(&enumDropdownIndexPredicate, &kPivotDropdownOrigin, "pivot_reseeded_from_getter"),
};

const Assertion kMenuQuitAssertions[] = {
    predicate(&windowCloseRequestedPredicate, &kExpectVisible, "quit_requested_close"),
};

} // namespace

std::span<const ShotAssertions, kSettingsMenuShotCount>
settingsMenuShotAssertions(ShapeDebugState &state) {
    static const LatchContext latch{state};
    static const LuaSettingContext luaSettingEnabled{state, true};
    static const Assertion hoverIdle[] = {
        predicate(&hoverIdlePixelPredicate, &latch, "row_pixel_idle_sampled"),
    };
    static const Assertion hoverRow[] = {
        predicate(&hoverRowPixelPredicate, &state, "row_pixel_repaints_under_cursor"),
    };
    static const Assertion luaSettingOn[] = {
        predicate(&luaSettingPredicate, &luaSettingEnabled, "lua_setting_toggled"),
    };
    static const ShotAssertions rows[] = {
        shotAssertions(kMenuOpenAssertions),
        shotAssertions(hoverIdle, true),
        shotAssertions(hoverRow, true),
        shotAssertions(kMenuPauseOnAssertions),
        shotAssertions(kMenuPauseOffAssertions),
        shotAssertions(kMenuCheckerboardOnAssertions),
        shotAssertions(luaSettingOn),
        shotAssertions(kMenuPivotBeforeAssertions),
        shotAssertions(kMenuPivotExpandAssertions),
        shotAssertions(kMenuPivotOriginAssertions),
        shotAssertions(kMenuOverlayBeforeAssertions),
        shotAssertions(kMenuOverlayExpandAssertions),
        shotAssertions(kMenuOverlayAoAssertions),
        shotAssertions(kMenuClosedAssertions),
        shotAssertions(kMenuReopenedAssertions),
        shotAssertions(kMenuQuitAssertions),
    };
    return rows;
}

} // namespace IRShapeDebug
