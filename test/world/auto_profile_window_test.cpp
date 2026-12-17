#include <irreden/world/auto_profile_window.hpp>
#include <gtest/gtest.h>

namespace {

using IREngine::AutoProfileWindow;

TEST(AutoProfileWindowTest, DefaultWindowClosesOnItsNthRenderedFrame) {
    AutoProfileWindow window(3);
    EXPECT_FALSE(window.onRenderedFrame().shouldClose());
    EXPECT_FALSE(window.onRenderedFrame().shouldClose());
    EXPECT_TRUE(window.onRenderedFrame().profileComplete_);
}

TEST(AutoProfileWindowTest, HeldWindowDoesNotCloseAfterFourWindows) {
    AutoProfileWindow window(3);
    EXPECT_TRUE(window.hold());
    for (int frame = 0; frame < 12; ++frame) {
        EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    }
}

TEST(AutoProfileWindowTest, RestartEndsTheHoldOnTheNextFrame) {
    AutoProfileWindow window(3);
    EXPECT_TRUE(window.hold());
    for (int frame = 0; frame < 4; ++frame) {
        EXPECT_EQ(window.beginFrame(), 0u);
        EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    }

    EXPECT_EQ(window.beginFrame(), 0u);
    EXPECT_TRUE(window.requestRestart());
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);

    EXPECT_EQ(window.beginFrame(), 6u);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_TRUE(window.onRenderedFrame().profileComplete_);
}

// A RENDER-stage request comes from a frame that is already partly recorded,
// so that frame counts toward neither the old window nor the new one.
TEST(AutoProfileWindowTest, TheRequestingFrameCountsTowardNoWindow) {
    AutoProfileWindow window(2);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_TRUE(window.requestRestart());
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);

    EXPECT_EQ(window.beginFrame(), 3u);
    EXPECT_EQ(window.beginFrame(), 0u);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_TRUE(window.onRenderedFrame().profileComplete_);
}

TEST(AutoProfileWindowTest, SecondRestartStartsTheCountAgain) {
    AutoProfileWindow window(3);
    EXPECT_TRUE(window.requestRestart());
    EXPECT_EQ(window.beginFrame(), 1u);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_TRUE(window.requestRestart());
    EXPECT_EQ(window.beginFrame(), 2u);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_TRUE(window.onRenderedFrame().profileComplete_);
}

TEST(AutoProfileWindowTest, ReconfiguringDropsAPendingRestart) {
    AutoProfileWindow window(3);
    EXPECT_TRUE(window.requestRestart());
    window.configureProfileFrames(2);
    EXPECT_EQ(window.beginFrame(), 0u);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_TRUE(window.onRenderedFrame().profileComplete_);
}

TEST(AutoProfileWindowTest, HoldAndRestartAreInertWithoutAProfileCount) {
    AutoProfileWindow window;
    EXPECT_FALSE(window.hold());
    EXPECT_FALSE(window.requestRestart());
    EXPECT_EQ(window.beginFrame(), 0u);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
}

TEST(AutoProfileWindowTest, ExitAfterFramesRemainsAbsoluteAcrossWindowStates) {
    AutoProfileWindow running(5);
    running.setExitAfterFrames(3);
    running.onRenderedFrame();
    running.onRenderedFrame();
    EXPECT_TRUE(running.onRenderedFrame().exitAfterFramesComplete_);

    AutoProfileWindow held(5);
    held.setExitAfterFrames(3);
    held.hold();
    held.onRenderedFrame();
    held.onRenderedFrame();
    EXPECT_TRUE(held.onRenderedFrame().exitAfterFramesComplete_);

    AutoProfileWindow restarted(5);
    restarted.setExitAfterFrames(3);
    restarted.onRenderedFrame();
    restarted.requestRestart();
    restarted.beginFrame();
    restarted.onRenderedFrame();
    EXPECT_TRUE(restarted.onRenderedFrame().exitAfterFramesComplete_);
}

} // namespace
