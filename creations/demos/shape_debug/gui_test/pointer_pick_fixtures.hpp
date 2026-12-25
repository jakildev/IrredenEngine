#ifndef SHAPE_DEBUG_GUI_TEST_POINTER_PICK_FIXTURES_H
#define SHAPE_DEBUG_GUI_TEST_POINTER_PICK_FIXTURES_H

#include "../shape_debug_state.hpp"

#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>

namespace IRShapeDebug {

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

// Indices into registerDemoSettings()'s registration order.
constexpr int kRotationPivotSettingIndex = 0;
constexpr int kDebugOverlaySettingIndex = 1;
constexpr int kCheckerboardSettingIndex = 3;
constexpr int kPauseSettingIndex = 4;
constexpr int kLuaSettingIndex = 5;

// Enum-row values the two dropdown shots drive to. Both start at the engine
// default and move off it, so each assertion is a positive fire rather than a
// tautology over a value that was already there.
constexpr int kPivotCameraCenter = static_cast<int>(IRRender::RotationPivotMode::CAMERA_CENTER);
constexpr int kPivotOrigin = static_cast<int>(IRRender::RotationPivotMode::ORIGIN);
constexpr int kOverlayNone = static_cast<int>(IRRender::DebugOverlayMode::NONE);
constexpr int kOverlayAo = static_cast<int>(IRRender::DebugOverlayMode::AO);

constexpr int kNativeWidgetSizePx = 12;
constexpr Color kNativeCoveredLabelColor{20, 255, 80, 255};
constexpr const char *kNativeHiddenLabelText = "HIDDEN WIDGET";

constexpr int kPresentedPickCurrentShotIndex = kNumHoverParityShots;
constexpr int kPresentedPickStaleShotIndex = kPresentedPickCurrentShotIndex + 1;
constexpr int kEventCursorRotatedShotIndex = kPresentedPickStaleShotIndex + 1;
constexpr int kEventCursorFrontSdfShotIndex = kEventCursorRotatedShotIndex + 1;
constexpr int kEventCursorBackgroundShotIndex = kEventCursorFrontSdfShotIndex + 1;
constexpr int kEventCursorDelayedPressShotIndex = kEventCursorBackgroundShotIndex + 1;
constexpr int kPresentedPickAfterRotationShotIndex = kEventCursorDelayedPressShotIndex + 1;
constexpr int kHelpDragPanShotIndex = kPresentedPickAfterRotationShotIndex + 1;
constexpr int kPresentedPickDestroyedShotIndex = kHelpDragPanShotIndex + 1;

constexpr float kEventCursorYaw = 0.35f;
constexpr vec3 kCoveredVoxelWorld = kHoverParityVoxelWorld - vec3(8.0f, 0.0f, 0.0f);

constexpr int kDragPanStableFrames = 2;
constexpr int kContinuousDragPanShotIndex = kNumHoverParityShots;

// The cube of single-voxel entities and, one offset away, its voxel-set twin.
constexpr int kVoxelEntityCubeSize = 6;
constexpr vec3 kVoxelEntityCubeOrigin{-2.8125f, -2.8125f, -6.0625f};
constexpr vec3 kVoxelEntityCubeTwinOffset{9.0f, -9.0f, 0.0f};
constexpr Color kVoxelEntityCubeColor{200, 170, 180, 255};

constexpr vec3 kRotationPickAim = kHoverParityVoxelWorld + vec3(0.0f, 0.0f, -0.5f);

// The --late-camera-write-test yaw before the first late write, unless --yaw
// sets one.
constexpr float kLateCameraBaseYaw = 0.5f;

IREntity::EntityId createCornerVoxel(vec3 world, Color color);

void initNativeWidgetFixture(ShapeDebugState &state);
void setNativeWidgetFixtureActive(ShapeDebugState &state, bool active);
void aimNativeWidgetFixture(ShapeDebugState &state);
void fillClickTargets(ShapeDebugState &state);

// bindEventCursorPickProbe and initHoverParityFixture keep a pointer to `state`
// in Lua callbacks and assertion contexts, so it must outlive the game loop.
void bindEventCursorPickProbe(ShapeDebugState &state, IRScript::LuaScript &lua);
void initHoverParityFixture(ShapeDebugState &state);
void onHoverParityAssertFrame(ShapeDebugState &state, int shotIndex);
void onPresentedPickAssertFrame(ShapeDebugState &state, int shotIndex);
void onDragPanAssertFrame(ShapeDebugState &state, int shotIndex, int dragPanShotIndex);
void destroyPresentedPickFixtureOnUpdate(ShapeDebugState &state);

void initRotationPickFixture(ShapeDebugState &state);
void onRotationPickGuiFrame(ShapeDebugState &state, int index, bool capture);
void tickRotationPickSweep(ShapeDebugState &state);

void writeLateCamera(ShapeDebugState &state);
void probeLateCamera(ShapeDebugState &state);
bool lateCameraWritePassed(const ShapeDebugState &state);
void keepFullOverflowLaneForGuiCycler();

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_GUI_TEST_POINTER_PICK_FIXTURES_H
