#include <gtest/gtest.h>

#include <irreden/ir_platform.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/world/live_resize_frame_hook.hpp>

namespace {

using IRPlatform::OperatingSystem;
using IRWindow::WindowMode;

TEST(LiveResizeFrameHookTest, ArmingRequiresSupportedHostAndEveryInteractiveCondition) {
    for (const OperatingSystem operatingSystem : {
             OperatingSystem::LINUX,
             OperatingSystem::MACOS,
             OperatingSystem::WINDOWS,
         }) {
        const bool supported = operatingSystem != OperatingSystem::LINUX;
        EXPECT_EQ(
            IREngine::shouldDrawLiveResizeFrames(operatingSystem, true, false, WindowMode::NORMAL),
            supported
        );
        EXPECT_FALSE(
            IREngine::shouldDrawLiveResizeFrames(operatingSystem, false, false, WindowMode::NORMAL)
        );
        EXPECT_FALSE(
            IREngine::shouldDrawLiveResizeFrames(operatingSystem, true, true, WindowMode::NORMAL)
        );
        EXPECT_FALSE(
            IREngine::shouldDrawLiveResizeFrames(
                operatingSystem,
                true,
                false,
                WindowMode::BACKGROUND
            )
        );
        EXPECT_FALSE(
            IREngine::shouldDrawLiveResizeFrames(operatingSystem, true, false, WindowMode::HIDDEN)
        );
        EXPECT_FALSE(
            IREngine::shouldDrawLiveResizeFrames(
                operatingSystem,
                true,
                false,
                WindowMode::OFFSCREEN
            )
        );
    }
}

class LiveResizeFrameHookWindowTest : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!IRPlatform::kIsMacOS) {
            GTEST_SKIP() << "macOS delivers hidden-window size callbacks synchronously.";
        }
        if (!glfwInit()) {
            GTEST_SKIP() << "glfwInit failed — no display / headless host without a GPU.";
        }
        for (int i = 0; i < IRWindow::kNumWindowHints; ++i) {
            const auto &[hint, value] = IRWindow::getWindowHint(i);
            glfwWindowHint(hint, value);
        }
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        GLFWwindow *probe = glfwCreateWindow(16, 16, "live-resize-hook-probe", nullptr, nullptr);
        const bool available = probe != nullptr;
        if (probe != nullptr) {
            glfwDestroyWindow(probe);
        }
        glfwTerminate();
        if (!available) {
            GTEST_SKIP() << "No window with the engine's context hints on this host.";
        }
    }
};

TEST_F(LiveResizeFrameHookWindowTest, ArmedResizeDrawsAtTheNewFramebufferSizeAndDisarmStopsIt) {
    IRWindow::IRGLFWWindow window{{320, 240}, false, 0, "", WindowMode::HIDDEN};
    int frames = 0;
    IRMath::ivec2 observedFramebuffer{0};
    IREngine::LiveResizeFrameHook hook(window, [&]() {
        ++frames;
        IRWindow::getFramebufferSize(observedFramebuffer);
    });

    hook.arm();
    window.setWindowSize({400, 300});
    IRMath::ivec2 currentFramebuffer{0};
    IRWindow::getFramebufferSize(currentFramebuffer);
    EXPECT_EQ(frames, 1);
    EXPECT_EQ(observedFramebuffer, currentFramebuffer);
    EXPECT_EQ(hook.framesDrawn(), 1u);

    hook.disarm();
    window.setWindowSize({440, 330});
    EXPECT_EQ(frames, 1);
}

TEST_F(LiveResizeFrameHookWindowTest, ResizeRaisedInsideTheDrawDoesNotReenterIt) {
    IRWindow::IRGLFWWindow window{{320, 240}, false, 0, "", WindowMode::HIDDEN};
    int depth = 0;
    int maxDepth = 0;
    bool nestedResizeIssued = false;
    IREngine::LiveResizeFrameHook hook(window, [&]() {
        ++depth;
        maxDepth = IRMath::max(maxDepth, depth);
        if (!nestedResizeIssued) {
            nestedResizeIssued = true;
            window.setWindowSize({420, 310});
        }
        --depth;
    });

    hook.arm();
    window.setWindowSize({400, 300});
    hook.disarm();
    EXPECT_TRUE(nestedResizeIssued);
    EXPECT_EQ(maxDepth, 1);
}

} // namespace
