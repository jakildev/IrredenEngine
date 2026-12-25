#ifndef SHAPE_DEBUG_GUI_TEST_GUI_SHOT_ASSERTIONS_H
#define SHAPE_DEBUG_GUI_TEST_GUI_SHOT_ASSERTIONS_H

#include "../shape_debug_state.hpp"

#include <irreden/render/gui_test_assertions.hpp>

#include <cstddef>
#include <span>

namespace IRShapeDebug {

// One GUI shot's assertions.
struct ShotAssertions {
    const IRPrefab::GuiTest::Assertion *assertions_;
    int count_;
    // The shot's assertions read ShapeDebugState::screenProbe_, so the
    // RENDER-tail readback runs while it is live.
    bool readsScreen_ = false;
};

template <std::size_t N>
constexpr ShotAssertions
shotAssertions(const IRPrefab::GuiTest::Assertion (&table)[N], bool readsScreen = false) {
    return ShotAssertions{table, static_cast<int>(N), readsScreen};
}

// Context of a predicate that latches a reading into the state for a later
// shot's assertion to compare against. A read-only predicate takes the state
// itself as its context.
struct LatchContext {
    ShapeDebugState &state_;
};

// The TEXT SCALE setting the two text-scale shots drive and assert.
constexpr int kTextScaleOne = 1;
constexpr int kTextScaleTwo = 2;

// Consecutive blocks of the --gui-test shot table, one row per shot in shot
// order. The extents are part of the types, so a block that gains a shot
// without its assertion row does not compile.
constexpr std::size_t kNativeWidgetShotCount = 6;
constexpr std::size_t kSettingsMenuShotCount = 16;

// The assertions keep a pointer to the `state` of the first call, which must
// outlive the game loop.
std::span<const ShotAssertions, kNativeWidgetShotCount>
nativeWidgetShotAssertions(ShapeDebugState &state);
std::span<const ShotAssertions, kSettingsMenuShotCount>
settingsMenuShotAssertions(ShapeDebugState &state);

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_GUI_TEST_GUI_SHOT_ASSERTIONS_H
