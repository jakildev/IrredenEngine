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

TEST(AutoProfileWindowTest, RestartEndsTheHold) {
    AutoProfileWindow window(3);
    EXPECT_TRUE(window.hold());
    for (int frame = 0; frame < 4; ++frame) {
        EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    }

    EXPECT_EQ(window.restart(), 5u);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_TRUE(window.onRenderedFrame().profileComplete_);
}

TEST(AutoProfileWindowTest, RestartedFrameIsTheFirstCountedFrame) {
    for (const std::uint32_t restartFrame : {2u, 5u}) {
        AutoProfileWindow window(3);
        for (std::uint32_t frame = 1; frame < restartFrame; ++frame) {
            window.onRenderedFrame();
        }
        EXPECT_EQ(window.restart(), restartFrame);
        EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
        EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
        EXPECT_TRUE(window.onRenderedFrame().profileComplete_);
    }
}

TEST(AutoProfileWindowTest, SecondRestartStartsTheCountAgain) {
    AutoProfileWindow window(3);
    EXPECT_EQ(window.restart(), 1u);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_EQ(window.restart(), 2u);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_FALSE(window.onRenderedFrame().profileComplete_);
    EXPECT_TRUE(window.onRenderedFrame().profileComplete_);
}

TEST(AutoProfileWindowTest, HoldAndRestartAreInertWithoutAProfileCount) {
    AutoProfileWindow window;
    EXPECT_FALSE(window.hold());
    EXPECT_EQ(window.restart(), 0u);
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
    restarted.restart();
    restarted.onRenderedFrame();
    EXPECT_TRUE(restarted.onRenderedFrame().exitAfterFramesComplete_);
}

} // namespace
