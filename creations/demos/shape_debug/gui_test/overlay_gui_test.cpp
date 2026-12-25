#include "gui_shot_assertions.hpp"
#include "gui_shot_tests.hpp"
#include "pointer_pick_fixtures.hpp"
#include "screen_probe.hpp"

#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/common/settings_registry.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/overlay_gui_test_predicates.hpp>
#include <irreden/render/perf_hud.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_scale_setting.hpp>
#include <irreden/render/widgets.hpp>

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>

namespace IRShapeDebug {
namespace {

using IRPrefab::GuiTest::Assertion;
using IRPrefab::GuiTest::helpOverlayTitleRowSpacingPredicate;
using IRPrefab::GuiTest::panelInsideCanvasPredicate;
using IRPrefab::GuiTest::PanelProbe;
using IRPrefab::GuiTest::predicate;

// ---------------------------------------------------------------------------
// Help-overlay + perf-HUD + settings-menu GUI test (--gui-test)
// ---------------------------------------------------------------------------
// Positive-fire coverage for the toggled GUI surfaces: byte-identity with
// them hidden (render-verify) only proves the OFF path is a no-op, so this
// drives the ON paths end to end.
//
// Overlay: inject the toggle key, assert the overlay is visible AND
// actually emitted glyphs AND that its text carries a camera-suite entry with
// its description (which is what proves adoption costs zero per-demo wiring),
// then toggle back and assert it is hidden again.
//
// Menu: open on Escape and assert rows actually materialized, then
// CLICK the "PAUSE SIMULATION" checkbox through the real input path and assert
// BOTH halves — the widget latched checked, and `IRSim` actually stopped. The
// second is the one that proves the registered setter ran; a widget that
// toggles without reaching its setting is exactly the failure a flag-only
// assertion would miss. Then untoggle and close.
//
// Flag-gated: the standing kShots table and every render-verify reference are
// untouched by this run.

// F1 is shape_debug's toggle (IRPrefab::HelpOverlay::kDefaultToggleButton).
// Injected during RENDER, so the binding fires on the following frame's INPUT
// phase; the 3-frame settle window covers that latency.
constexpr IRVideo::GuiInputEvent kHelpOpenEvents[] = {
    {0, IRVideo::GuiInputEvent::Type::PRESS, IRMath::ivec2(0), vec2(0.0f), IRInput::kKeyButtonF1},
    {1, IRVideo::GuiInputEvent::Type::RELEASE, IRMath::ivec2(0), vec2(0.0f), IRInput::kKeyButtonF1},
};

// A second press on the next shot toggles it back off.
constexpr IRVideo::GuiInputEvent kHelpCloseEvents[] = {
    {0, IRVideo::GuiInputEvent::Type::PRESS, IRMath::ivec2(0), vec2(0.0f), IRInput::kKeyButtonF1},
    {1, IRVideo::GuiInputEvent::Type::RELEASE, IRMath::ivec2(0), vec2(0.0f), IRInput::kKeyButtonF1},
};

// F3 toggles the perf HUD (IRPrefab::PerfHud::kDefaultToggleButton); the same
// press-then-release pair, with the same one-frame INPUT latency, opens it on
// one shot and closes it on the next.
constexpr IRVideo::GuiInputEvent kPerfHudToggleEvents[] = {
    {0, IRVideo::GuiInputEvent::Type::PRESS, IRMath::ivec2(0), vec2(0.0f), IRInput::kKeyButtonF3},
    {1, IRVideo::GuiInputEvent::Type::RELEASE, IRMath::ivec2(0), vec2(0.0f), IRInput::kKeyButtonF3},
};

// Escape toggles the settings menu in this demo — the camera suite is
// registered with `{.omit_ = {CLOSE_WINDOW}}`, so it does not quit.
constexpr IRVideo::GuiInputEvent kMenuOpenEvents[] = {
    {0,
     IRVideo::GuiInputEvent::Type::PRESS,
     IRMath::ivec2(0),
     vec2(0.0f),
     IRInput::kKeyButtonEscape},
    {1,
     IRVideo::GuiInputEvent::Type::RELEASE,
     IRMath::ivec2(0),
     vec2(0.0f),
     IRInput::kKeyButtonEscape},
};

constexpr IRVideo::GuiInputEvent kMenuCloseEvents[] = {
    {0,
     IRVideo::GuiInputEvent::Type::PRESS,
     IRMath::ivec2(0),
     vec2(0.0f),
     IRInput::kKeyButtonEscape},
    {1,
     IRVideo::GuiInputEvent::Type::RELEASE,
     IRMath::ivec2(0),
     vec2(0.0f),
     IRInput::kKeyButtonEscape},
};

// The toggled GUI surfaces (help overlay, perf HUD) expose the same three
// observables through their prefab namespaces, so one predicate per observable
// takes the surface's accessor in its context rather than repeating the body
// per surface.
struct VisibleProbe {
    bool (*isVisible)();
    bool expected;
};

bool visibleProbePredicate(const void *context, std::string &actual) {
    const auto &probe = *static_cast<const VisibleProbe *>(context);
    const bool visible = probe.isVisible();
    actual = visible ? "visible" : "hidden";
    return visible == probe.expected;
}

// Glyph commands are batched and uploaded inside the surface's endTick, so the
// count is the only after-the-fact evidence it drew rather than merely flipped
// its flag. Expect > 0 while open, exactly 0 while closed.
struct GlyphCountProbe {
    int (*count)();
    bool expectGlyphs;
};

bool glyphCountProbePredicate(const void *context, std::string &actual) {
    const auto &probe = *static_cast<const GlyphCountProbe *>(context);
    const int count = probe.count();
    actual = std::to_string(count);
    return probe.expectGlyphs ? count > 0 : count == 0;
}

constexpr VisibleProbe kHelpVisibleProbe{&IRPrefab::HelpOverlay::isVisible, true};
constexpr VisibleProbe kHelpHiddenProbe{&IRPrefab::HelpOverlay::isVisible, false};
constexpr GlyphCountProbe kHelpGlyphsProbe{&IRPrefab::HelpOverlay::lastGlyphCommandCount, true};
constexpr GlyphCountProbe kHelpNoGlyphsProbe{&IRPrefab::HelpOverlay::lastGlyphCommandCount, false};
constexpr GlyphCountProbe kHelpNativeGlyphsProbe{
    &IRPrefab::HelpOverlay::lastNativeInstanceCount, true
};

// The overlay wraps a row to the GUI canvas, so on a narrow canvas an entry
// spans lines, its words separated by a newline and a hanging indent.
// Collapsing each whitespace run to one space recovers the row as registered.
std::string collapseWhitespace(const std::string &text) {
    std::string collapsed;
    collapsed.reserve(text.size());
    bool pendingSpace = false;
    for (const char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            pendingSpace = !collapsed.empty();
            continue;
        }
        if (pendingSpace) {
            collapsed += ' ';
            pendingSpace = false;
        }
        collapsed += c;
    }
    return collapsed;
}

// The zero-per-demo-wiring claim: shape_debug never describes the camera keys,
// yet the overlay must render one of them WITH the description the engine's
// command catalog supplies.
bool helpOverlayCameraEntryPredicate(const void *context, std::string &actual) {
    const char *needle = static_cast<const char *>(context);
    const std::string text = collapseWhitespace(IRPrefab::HelpOverlay::builtText());
    const bool found = text.find(needle) != std::string::npos;
    actual = found ? "found" : (text.empty() ? "empty-text" : "missing");
    return found;
}

constexpr PanelProbe kHelpPanelProbe{&IRPrefab::HelpOverlay::panelRect};

// The screen half: the first command row's glyph box maps inside the screen
// target, and text-colored pixels are actually there. An overlay composited at
// the wrong scale or offset keeps every other assertion in this shot green —
// its glyphs are still batched and its panel still fits the canvas.
bool helpOverlayFirstRowOnFramePredicate(const void *context, std::string &actual) {
    const ScreenProbe &probe = static_cast<const ShapeDebugState *>(context)->screenProbe_;
    const IRPrefab::HelpOverlay::GuiRect row =
        IRPrefab::HelpOverlay::textLineRect(IRPrefab::HelpOverlay::firstCommandLine());
    if (!probe.valid_ || row.size_.x <= 0) {
        actual = probe.valid_ ? "no-command-row" : "no-readback";
        return false;
    }
    const vec2 lo = guiTrixelToScreenTargetPx(vec2(row.pos_), probe.size_);
    const vec2 hi = guiTrixelToScreenTargetPx(vec2(row.pos_ + row.size_), probe.size_);
    const IRMath::ivec2 bandLo{
        static_cast<int>(IRMath::floor(lo.x)),
        static_cast<int>(IRMath::floor(lo.y))
    };
    const IRMath::ivec2 bandHi{
        static_cast<int>(IRMath::ceil(hi.x)),
        static_cast<int>(IRMath::ceil(hi.y))
    };
    const bool onFrame = probe.contains(bandLo) && probe.contains(bandHi - IRMath::ivec2(1));
    int textPixels = 0;
    if (onFrame) {
        const Color textColor = IRPrefab::Widget::defaultTheme().textIdle_;
        for (int y = bandLo.y; y < bandHi.y; ++y) {
            for (int x = bandLo.x; x < bandHi.x; ++x) {
                if (colorsMatch(
                        probe.at(IRMath::ivec2(x, y)),
                        textColor,
                        kScreenProbeColorTolerance
                    )) {
                    ++textPixels;
                }
            }
        }
    }
    actual = "text_px=" + std::to_string(textPixels) + " band=" + std::to_string(bandLo.x) + "," +
             std::to_string(bandLo.y) + "+" + std::to_string(bandHi.x - bandLo.x) + "x" +
             std::to_string(bandHi.y - bandLo.y) + " target=" + std::to_string(probe.size_.x) +
             "x" + std::to_string(probe.size_.y) + (onFrame ? "" : " off-frame");
    return onFrame && textPixels > 0;
}

constexpr char kCameraSuiteEntry[] = "CAMERA UP - PAN THE CAMERA UP WHILE HELD";

const Assertion kHelpClosedAssertions[] = {
    predicate(&visibleProbePredicate, &kHelpHiddenProbe, "overlay_hidden"),
    predicate(&glyphCountProbePredicate, &kHelpNoGlyphsProbe, "no_glyphs_batched"),
};

// --- Perf-HUD predicates -------------------------------------------------

constexpr VisibleProbe kPerfHudVisibleProbe{&IRPrefab::PerfHud::isVisible, true};
constexpr VisibleProbe kPerfHudHiddenProbe{&IRPrefab::PerfHud::isVisible, false};
constexpr GlyphCountProbe kPerfHudGlyphsProbe{&IRPrefab::PerfHud::lastGlyphCommandCount, true};
constexpr GlyphCountProbe kPerfHudNoGlyphsProbe{&IRPrefab::PerfHud::lastGlyphCommandCount, false};
constexpr PanelProbe kPerfHudPanelProbe{&IRPrefab::PerfHud::panelRect};

// Both lines were formatted: FPS leads the first, MS and DROP sit on the
// second. The numbers themselves depend on the host, so only the labels are
// pinned.
bool perfHudLinesPredicate(const void *, std::string &actual) {
    const std::string text = IRPrefab::PerfHud::builtText();
    actual = collapseWhitespace(text);
    return text.rfind("FPS", 0) == 0 && text.find("\nMS") != std::string::npos &&
           text.find("DROP") != std::string::npos;
}

const Assertion kPerfHudOpenAssertions[] = {
    predicate(&visibleProbePredicate, &kPerfHudVisibleProbe, "perf_hud_visible"),
    predicate(&glyphCountProbePredicate, &kPerfHudGlyphsProbe, "perf_hud_glyphs_batched"),
    predicate(&perfHudLinesPredicate, nullptr, "perf_hud_lines_formatted"),
    predicate(&panelInsideCanvasPredicate, &kPerfHudPanelProbe, "perf_hud_bounds_inside_canvas"),
};

const Assertion kPerfHudClosedAssertions[] = {
    predicate(&visibleProbePredicate, &kPerfHudHiddenProbe, "perf_hud_hidden"),
    predicate(&glyphCountProbePredicate, &kPerfHudNoGlyphsProbe, "perf_hud_no_glyphs_batched"),
};

// Drives the TEXT SCALE row's setter, the one the settings menu applies.
void setTextScaleThroughSettings(int scale) {
    for (const auto &entry : IRPrefab::Settings::registry().settings_) {
        if (entry.name_ == IRPrefab::Text::kTextScaleSettingName) {
            entry.set_(static_cast<float>(scale));
            return;
        }
    }
    IR_ASSERT(false, "main registers the text scale setting after the demo settings");
}

constexpr int kNativeWidgetFirstShotIndex = kPresentedPickDestroyedShotIndex + 5;
constexpr int kHelpOpenShotIndex = kNativeWidgetFirstShotIndex - 4;
constexpr int kPerfHudClosedShotIndex = kNativeWidgetFirstShotIndex - 1;
constexpr int kNativeHiddenShotIndex = kNativeWidgetFirstShotIndex + 2;
constexpr int kNativeTextScaleOneShotIndex = kNativeWidgetFirstShotIndex + 4;
// First shot that opens the menu; from here on every live frame re-aims the
// click targets.
constexpr int kMenuOpenShotIndex =
    kNativeWidgetFirstShotIndex + static_cast<int>(kNativeWidgetShotCount);
constexpr std::size_t kNumHelpOverlayGuiShots = kMenuOpenShotIndex + kSettingsMenuShotCount;

// The QUIT click ends the run: `applyEdits()` calls `IRWindow::closeWindow()`
// during that click's INPUT phase, and `World::gameLoop()` tests
// `shouldClose()` at the top of the next iteration — so this shot gets exactly
// one more RENDER tick and never reaches its post-settle capture frame.
// Evaluating on `isCaptureFrame` like every other shot would emit nothing at
// all, which reads as a silent pass. Evaluate the moment the close is observed
// instead, through the same `GuiTest::evaluate` emitter the capture path uses —
// gui-verify.py parses one format, and a second emitter is one drift away from
// being unparseable.
constexpr int kMenuQuitShotIndex = static_cast<int>(kNumHelpOverlayGuiShots) - 1;

IRVideo::AutoScreenshotShot overlayPose(const char *label) {
    return {4.0f, vec2(0.0f), 0.0f, label};
}

// The pivot trio runs panned off-origin at a non-cardinal yaw: ORIGIN and
// CAMERA_CENTER only differ once the camera is away from the world origin AND
// rotating, so at the standard zoom4/pan0/yaw0 framing the two modes render
// identically and the "visible effect" pair would be vacuous. Same pose as the
// standing `zoom4_pan16_yaw45_pivot` render-verify shot, for the same reason.
IRVideo::AutoScreenshotShot pivotPose(const char *label) {
    return {4.0f, vec2(16, 16), IRMath::kQuarterPi, label};
}

// The camera centred on the shot's voxel (`cameraIso` is the negated world iso
// of the screen centre).
IRVideo::AutoScreenshotShot hoverParityPose(vec3 voxelWorld, const char *label) {
    return {kHoverParityZoom, -IRMath::pos3DtoPos2DIso(voxelWorld), 0.0f, label};
}

std::span<const IRVideo::GuiTestShot, kNumHelpOverlayGuiShots>
overlayShotTable(ShapeDebugState &state) {
    static const IRVideo::GuiTestShot shots[] = {
        // Hover parity block first: no overlay or menu is up, so the fixture voxel
        // is the only hoverable content under the cursor.
        {hoverParityPose(kHoverParityVoxelWorld, "hover_parity_above_diagonal"),
         state.hoverParity_.shots_[0].events_,
         1},
        {hoverParityPose(kHoverParityVoxelWorld, "hover_parity_below_diagonal"),
         state.hoverParity_.shots_[1].events_,
         1},
        {hoverParityPose(kHoverParityStackedVoxelWorld, "hover_parity_row_above_occupied"),
         state.hoverParity_.shots_[2].events_,
         1},
        {hoverParityPose(kHoverParityVoxelWorld, "presented_pick_current_30_frames"), nullptr, 0},
        {hoverParityPose(kHoverParityVoxelWorld, "presented_pick_stale_same_batch"),
         state.presentedPick_.staleEvents_,
         4},
        {{kHoverParityZoom,
          -IRMath::pos3DtoPos2DIso(kHoverParityVoxelWorld),
          kEventCursorYaw,
          "presented_pick_rotated_same_batch",
          nullptr,
          0,
          IRVideo::CullAction::NONE,
          kHoverParityVoxelWorld,
          true},
         state.presentedPick_.staleEvents_,
         4},
        {{kHoverParityZoom,
          -IRMath::pos3DtoPos2DIso(kCoveredVoxelWorld),
          kEventCursorYaw,
          "presented_pick_rotated_front_sdf_highlight",
          nullptr,
          0,
          IRVideo::CullAction::NONE,
          kCoveredVoxelWorld,
          true},
         state.presentedPick_.staleEvents_,
         4},
        {hoverParityPose(kHoverParityVoxelWorld, "presented_pick_background_same_batch"),
         state.presentedPick_.staleEvents_,
         4},
        {hoverParityPose(kHoverParityVoxelWorld, "presented_pick_delayed_press"),
         state.presentedPick_.delayedPressEvents_,
         4},
        {hoverParityPose(kHoverParityVoxelWorld, "presented_pick_cardinal_after_rotation"),
         nullptr,
         0},
        {hoverParityPose(kHoverParityVoxelWorld, "drag_pan_tracks_cursor"),
         state.dragPan_.events_,
         4},
        {hoverParityPose(kHoverParityVoxelWorld, "presented_pick_destroyed_entity"),
         state.presentedPick_.destroyedEvents_,
         1},
        {overlayPose("help_overlay_open"), kHelpOpenEvents, 2},
        {overlayPose("help_overlay_closed"), kHelpCloseEvents, 2},
        {overlayPose("perf_hud_open"), kPerfHudToggleEvents, 2},
        {overlayPose("perf_hud_closed"), kPerfHudToggleEvents, 2},
        // Native widget text: the theme names the built-in font for these six.
        {overlayPose("native_dropdown_closed"), nullptr, 0},
        {overlayPose("native_dropdown_open"), state.nativeWidgets_.openClick_.events_, 3},
        {overlayPose("native_hidden_widget"), state.nativeWidgets_.closeClick_.events_, 3},
        {overlayPose("native_caret_offset"), state.nativeWidgets_.typeEvents_, 9},
        // The TEXT SCALE setting at 1, then at 2.
        {overlayPose("native_text_scale_one"), nullptr, 0},
        {overlayPose("native_text_scale_two"), nullptr, 0},
        {overlayPose("settings_menu_open"), kMenuOpenEvents, 2},
        {overlayPose("settings_menu_hover_idle"), state.hoverPixel_.awayEvents_, 1},
        {overlayPose("settings_menu_hover_row"), state.hoverPixel_.hoverEvents_, 1},
        {overlayPose("settings_menu_pause_on"), state.pauseOnClick_.events_, 3},
        {overlayPose("settings_menu_pause_off"), state.pauseOffClick_.events_, 3},
        {overlayPose("settings_menu_checkerboard_on"), state.checkerboardOnClick_.events_, 3},
        {overlayPose("settings_menu_lua_setting_on"), state.luaSettingOnClick_.events_, 3},
        // Pivot A/B: `_before` is the CAMERA_CENTER reference at the pose the
        // `_origin` capture repeats, both with the dropdown collapsed, so the only
        // difference between the two frames is the mode the click wrote.
        {pivotPose("settings_menu_pivot_before"), nullptr, 0},
        {pivotPose("settings_menu_pivot_expand"), state.pivotExpandClick_.events_, 3},
        {pivotPose("settings_menu_pivot_origin"), state.pivotItemClick_.events_, 3},
        // Debug-overlay A/B, same shape, back at the standard framing.
        {overlayPose("settings_menu_overlay_before"), nullptr, 0},
        {overlayPose("settings_menu_overlay_expand"), state.overlayExpandClick_.events_, 3},
        {overlayPose("settings_menu_overlay_ao"), state.overlayItemClick_.events_, 3},
        {overlayPose("settings_menu_closed"), kMenuCloseEvents, 2},
        // Reopened so the QUIT click below has a live panel to hit; its assertions
        // also cover the re-seed contract — a second open rebuilds every widget from
        // the settings' current getters, not from the values the first open latched.
        {overlayPose("settings_menu_reopened"), kMenuOpenEvents, 2},
        {overlayPose("settings_menu_quit"), state.quitClick_.events_, 3},
    };
    return shots;
}

const ShotAssertions &overlayShotAssertions(ShapeDebugState &state, int shotIndex) {
    static const Assertion helpOpen[] = {
        predicate(&visibleProbePredicate, &kHelpVisibleProbe, "overlay_visible"),
        predicate(&glyphCountProbePredicate, &kHelpGlyphsProbe, "glyphs_batched"),
        predicate(&glyphCountProbePredicate, &kHelpNativeGlyphsProbe, "native_glyph_instances"),
        predicate(&helpOverlayCameraEntryPredicate, kCameraSuiteEntry, "camera_entry_described"),
        predicate(&panelInsideCanvasPredicate, &kHelpPanelProbe, "overlay_bounds_inside_canvas"),
        predicate(&helpOverlayTitleRowSpacingPredicate, nullptr, "title_uses_body_row_spacing"),
        predicate(&helpOverlayFirstRowOnFramePredicate, &state, "first_command_row_on_frame"),
    };
    static const ShotAssertions rows[] = {
        shotAssertions(state.hoverParity_.shots_[0].assertions_),
        shotAssertions(state.hoverParity_.shots_[1].assertions_),
        shotAssertions(state.hoverParity_.shots_[2].assertions_),
        shotAssertions(state.presentedPick_.currentAssertions_),
        shotAssertions(state.presentedPick_.staleAssertions_),
        shotAssertions(state.presentedPick_.staleAssertions_),
        shotAssertions(state.presentedPick_.staleAssertions_),
        shotAssertions(state.presentedPick_.staleAssertions_),
        shotAssertions(state.presentedPick_.delayedPressAssertions_),
        shotAssertions(state.presentedPick_.currentAssertions_),
        shotAssertions(state.dragPan_.assertions_),
        shotAssertions(state.presentedPick_.destroyedAssertions_),
        shotAssertions(helpOpen, true),
        shotAssertions(kHelpClosedAssertions),
        shotAssertions(kPerfHudOpenAssertions),
        shotAssertions(kPerfHudClosedAssertions),
    };
    static_assert(
        std::size(rows) == kNativeWidgetFirstShotIndex,
        "every --gui-test shot needs an assertion row — a shot without one would "
        "capture silently and prove nothing"
    );
    if (shotIndex < kNativeWidgetFirstShotIndex) {
        return rows[shotIndex];
    }
    if (shotIndex < kMenuOpenShotIndex) {
        return nativeWidgetShotAssertions(state)[shotIndex - kNativeWidgetFirstShotIndex];
    }
    return settingsMenuShotAssertions(state)[shotIndex - kMenuOpenShotIndex];
}

} // namespace

std::span<const IRVideo::GuiTestShot> helpOverlayGuiShots(ShapeDebugState &state) {
    const auto shots = overlayShotTable(state);
    IR_ASSERT(
        shots[kHelpDragPanShotIndex].inputs_ == state.dragPan_.events_,
        "kHelpDragPanShotIndex must name the drag-pan shot — its aim hook keys on it"
    );
    IR_ASSERT(
        shots[kNativeWidgetFirstShotIndex].inputs_ == nullptr &&
            shots[kNativeHiddenShotIndex].inputs_ == state.nativeWidgets_.closeClick_.events_,
        "the native widget indices must name the native block"
    );
    const auto firstMenuOpen = std::find_if(shots.begin(), shots.end(), [](const auto &shot) {
        return shot.inputs_ == kMenuOpenEvents;
    });
    IR_ASSERT(
        firstMenuOpen - shots.begin() == kMenuOpenShotIndex,
        "kMenuOpenShotIndex must name the FIRST shot that opens the settings menu — "
        "the click-target fill gate keys on it"
    );
    IR_ASSERT(
        shots[kMenuQuitShotIndex].inputs_ == state.quitClick_.events_,
        "the QUIT shot ends the run — a shot appended after it would never execute"
    );
    return shots;
}

void onHelpOverlayAssertFrame(ShapeDebugState &state, int shotIndex, bool isCaptureFrame) {
    onHoverParityAssertFrame(state, shotIndex);
    onPresentedPickAssertFrame(state, shotIndex);
    onDragPanAssertFrame(state, shotIndex, kHelpDragPanShotIndex);
    const bool nativeShot =
        shotIndex >= kNativeWidgetFirstShotIndex && shotIndex < kMenuOpenShotIndex;
    const bool nativeOverlayShot =
        shotIndex >= kHelpOpenShotIndex && shotIndex <= kPerfHudClosedShotIndex;
    setNativeWidgetFixtureActive(state, nativeShot);
    if (nativeOverlayShot) {
        auto &theme = IRPrefab::Widget::defaultTheme();
        theme.font_ = IRPrefab::Text::builtinFont();
        theme.sizePx_ = kNativeWidgetSizePx;
    }
    if (shotIndex == kNativeTextScaleOneShotIndex - 1) {
        state.nativeWidgets_.textScaleBefore_ = IRPrefab::Text::textScaleSetting();
    } else if (shotIndex == kNativeTextScaleOneShotIndex) {
        setTextScaleThroughSettings(kTextScaleOne);
    } else if (shotIndex == kNativeTextScaleOneShotIndex + 1) {
        setTextScaleThroughSettings(kTextScaleTwo);
    } else if (shotIndex == kNativeTextScaleOneShotIndex + 2) {
        setTextScaleThroughSettings(state.nativeWidgets_.textScaleBefore_);
    }
    if (nativeShot) {
        IRPrefab::Widget::setVisible(
            state.nativeWidgets_.hiddenLabel_,
            shotIndex != kNativeHiddenShotIndex
        );
        aimNativeWidgetFixture(state);
    }
    // Every live frame from the first menu shot on: the panel centers itself and
    // a dropdown's item strip exists only while expanded, so the targets have to
    // be resolved continuously rather than once at first open.
    if (shotIndex >= kMenuOpenShotIndex) {
        fillClickTargets(state);
    }
    const ShotAssertions &shot = overlayShotAssertions(state, shotIndex);
    const char *label = overlayShotTable(state)[shotIndex].render_.label_;
    state.screenProbe_.wanted_ = shot.readsScreen_;
    IRPrefab::GuiTest::onFrame(
        state.helpOverlayLatch_,
        shotIndex,
        isCaptureFrame,
        label,
        shot.assertions_,
        shot.count_
    );
    if (shotIndex == kMenuQuitShotIndex && !state.quitAssertionsEmitted_ &&
        IRWindow::isCloseRequested()) {
        IRPrefab::GuiTest::evaluate(
            state.helpOverlayLatch_,
            shotIndex,
            label,
            shot.assertions_,
            shot.count_
        );
        state.quitAssertionsEmitted_ = true;
    }
}

} // namespace IRShapeDebug
