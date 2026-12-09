#include <gtest/gtest.h>

#include "../common/hidden_window.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/time/ir_time_types.hpp>

#include <optional>

namespace {

using IRInput::ButtonStatuses;
using IRInput::KeyMouseButtons;

// m_window is declared FIRST so it is destroyed LAST: the input manager reads
// it while it lives.
class UnmappedButtonTest : public testing::Test {
  protected:
    void SetUp() override {
        if (!m_window.open()) {
            GTEST_SKIP() << "no GLFW window on this host";
        }
        m_entityManager.emplace();
        m_inputManager.emplace();
    }

    void TearDown() override {
        m_inputManager.reset();
        m_entityManager.reset();
    }

    IRTest::HiddenWindow m_window;
    std::optional<IREntity::EntityManager> m_entityManager;
    std::optional<IRInput::InputManager> m_inputManager;
};

TEST_F(UnmappedButtonTest, AnUnmappedMouseButtonIsDroppedAndTheMappedOnesStillLand) {
    // GLFW mouse button 4 (a side button) has no row in the table.
    ASSERT_EQ(IRInput::kMapGLFWtoIRKeyMouseButtons.count(GLFW_MOUSE_BUTTON_4), 0u);

    IRWindow::IRGLFWWindow &window = m_window.window();
    window.getMouseButtonsPressedToProcess().push(GLFW_MOUSE_BUTTON_4);
    window.getMouseButtonsPressedToProcess().push(GLFW_MOUSE_BUTTON_LEFT);
    window.getMouseButtonsReleasedToProcess().push(GLFW_MOUSE_BUTTON_5);

    EXPECT_NO_THROW(IRInput::getInputManager().tick());

    EXPECT_TRUE(window.getMouseButtonsPressedToProcess().empty());
    EXPECT_TRUE(window.getMouseButtonsReleasedToProcess().empty());
    EXPECT_EQ(
        IRInput::getInputManager().getButtonPressesThisFrame(KeyMouseButtons::kMouseButtonLeft),
        1
    );
}

TEST_F(UnmappedButtonTest, AnUnmappedKeyIsDroppedWithoutThrowing) {
    constexpr int kUnlistedKey = GLFW_KEY_LAST + 1;
    ASSERT_EQ(IRInput::kMapGLFWtoIRKeyMouseButtons.count(kUnlistedKey), 0u);

    IRWindow::IRGLFWWindow &window = m_window.window();
    window.getKeysPressedToProcess().push(kUnlistedKey);
    window.getKeysReleasedToProcess().push(kUnlistedKey);

    EXPECT_NO_THROW(IRInput::getInputManager().tick());

    EXPECT_TRUE(window.getKeysPressedToProcess().empty());
    EXPECT_TRUE(window.getKeysReleasedToProcess().empty());
}

} // namespace
