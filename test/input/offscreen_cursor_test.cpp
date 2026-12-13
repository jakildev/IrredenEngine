#include <gtest/gtest.h>

#include "../common/hidden_window.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/time/ir_time_types.hpp>

#include <optional>

// The raw cursor is varied by moving the hidden window, never with
// glfwSetCursorPos: that warps the host's real pointer on Cocoa and X11.
// GLFW reports the cursor relative to the window, so a window move shifts the
// raw sample while the person at the machine keeps their mouse.
namespace {

using IRWindow::WindowMode;

constexpr IRMath::ivec2 kPlacementA{40, 60};
constexpr IRMath::ivec2 kPlacementB{240, 220};

IRMath::dvec2 rawCursor(IRWindow::IRGLFWWindow &window) {
    IRMath::dvec2 raw{0.0, 0.0};
    glfwGetCursorPos(window.getRawWindow(), &raw.x, &raw.y);
    return raw;
}

IRMath::dvec2 reportedCursor(IRWindow::IRGLFWWindow &window) {
    IRMath::dvec2 reported{0.0, 0.0};
    window.getCursorPosition(reported.x, reported.y);
    return reported;
}

void placeWindow(IRWindow::IRGLFWWindow &window, IRMath::ivec2 position) {
    glfwSetWindowPos(window.getRawWindow(), position.x, position.y);
}

TEST(OffscreenCursorPolicyTest, OnlyOffscreenReplacesTheLiveSample) {
    const IRMath::dvec2 live{123.5, 45.25};
    for (const WindowMode mode : {WindowMode::NORMAL, WindowMode::BACKGROUND, WindowMode::HIDDEN}) {
        EXPECT_EQ(IRWindow::cursorPositionForMode(mode, live), live)
            << IRWindow::windowModeName(mode);
    }
    EXPECT_EQ(
        IRWindow::cursorPositionForMode(WindowMode::OFFSCREEN, live),
        IRWindow::kOffscreenCursorPoints
    );
}

TEST(OffscreenCursorPolicyTest, TheOffscreenCursorIsOutsideEveryWindow) {
    EXPECT_LT(IRWindow::kOffscreenCursorPoints.x, 0.0);
    EXPECT_LT(IRWindow::kOffscreenCursorPoints.y, 0.0);
}

TEST(OffscreenCursorWindowTest, OffscreenReportsTheSentinelWhereverTheHostCursorIs) {
    IRTest::HiddenWindow hidden;
    if (!hidden.open(WindowMode::OFFSCREEN)) {
        GTEST_SKIP() << "no GLFW window on this host";
    }
    IRWindow::IRGLFWWindow &window = hidden.window();

    placeWindow(window, kPlacementA);
    const IRMath::dvec2 rawA = rawCursor(window);
    const IRMath::dvec2 reportedA = reportedCursor(window);
    IRMath::dvec2 publicA{0.0, 0.0};
    IRWindow::getCursorPosition(publicA);

    placeWindow(window, kPlacementB);
    const IRMath::dvec2 rawB = rawCursor(window);
    const IRMath::dvec2 reportedB = reportedCursor(window);
    IRMath::dvec2 publicB{0.0, 0.0};
    IRWindow::getCursorPosition(publicB);

    ASSERT_NE(rawA, rawB) << "the window move did not change GLFW's raw cursor sample";
    EXPECT_EQ(reportedA, IRWindow::kOffscreenCursorPoints);
    EXPECT_EQ(reportedB, IRWindow::kOffscreenCursorPoints);
    EXPECT_EQ(publicA, IRWindow::kOffscreenCursorPoints);
    EXPECT_EQ(publicB, IRWindow::kOffscreenCursorPoints);
}

TEST(OffscreenCursorWindowTest, HiddenReportsTheLiveHostCursor) {
    IRTest::HiddenWindow hidden;
    if (!hidden.open(WindowMode::HIDDEN)) {
        GTEST_SKIP() << "no GLFW window on this host";
    }
    IRWindow::IRGLFWWindow &window = hidden.window();

    // Each sample is bracketed by two raw reads: the pointer is the host's, so
    // the parity check only holds when it stayed still across the three reads.
    const auto sampleAt = [&window](IRMath::ivec2 placement) {
        placeWindow(window, placement);
        const IRMath::dvec2 before = rawCursor(window);
        const IRMath::dvec2 reported = reportedCursor(window);
        const IRMath::dvec2 after = rawCursor(window);
        if (before == after) {
            EXPECT_EQ(reported, before) << "placement " << placement.x << "," << placement.y;
        }
        return reported;
    };
    const IRMath::dvec2 reportedA = sampleAt(kPlacementA);
    const IRMath::dvec2 reportedB = sampleAt(kPlacementB);
    EXPECT_NE(reportedA, reportedB) << "a window move must move the reported cursor";
}

// m_window is declared FIRST so it is destroyed LAST: the input manager reads
// it while it lives.
class OffscreenCursorInputTest : public testing::Test {
  protected:
    void SetUp() override {
        if (!m_window.open(WindowMode::OFFSCREEN)) {
            GTEST_SKIP() << "no GLFW window on this host";
        }
        m_entityManager.emplace();
        m_inputManager.emplace();
    }

    void TearDown() override {
        m_inputManager.reset();
        m_entityManager.reset();
    }

    void pumpFrame() {
        IRInput::getInputManager().tick();
        IRInput::getInputManager().advanceInputState(IRTime::Events::INPUT);
    }

    IRTest::HiddenWindow m_window;
    std::optional<IREntity::EntityManager> m_entityManager;
    std::optional<IRInput::InputManager> m_inputManager;
};

TEST_F(OffscreenCursorInputTest, TheFrameSnapshotReadsTheSentinelAtEveryHostPosition) {
    const IRMath::vec2 sentinel{IRWindow::kOffscreenCursorPoints};
    for (const IRMath::ivec2 placement : {kPlacementA, kPlacementB}) {
        placeWindow(m_window.window(), placement);
        pumpFrame();
        EXPECT_EQ(IRInput::getMousePosition(), sentinel)
            << "placement " << placement.x << "," << placement.y;
    }
}

TEST_F(OffscreenCursorInputTest, TheScreenSpaceCursorStaysOutsideTheWindow) {
    pumpFrame();
    IRMath::ivec2 size{0, 0};
    IRWindow::getWindowSize(size);
    const IRMath::vec2 screen = IRInput::getMousePositionScreen();
    EXPECT_LT(screen.x, 0.0f);
    EXPECT_TRUE(screen.y < 0.0f || screen.y > static_cast<float>(size.y)) << screen.y;
}

TEST_F(OffscreenCursorInputTest, SyntheticInputOverridesTheSentinel) {
    IRInput::beginSyntheticInput();
    IRInput::injectMouseMove({7, 9});
    pumpFrame();
    EXPECT_EQ(IRInput::getMousePosition(), IRMath::vec2(7, 9));
}

} // namespace
