#include <gtest/gtest.h>

#include "../common/hidden_window.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/input/systems/system_input_gamepad.hpp>
#include <irreden/time/ir_time_types.hpp>

#include <optional>
#include <stdexcept>

namespace IRInput::detail {

struct InputManagerTestAccess {
    static void applyGamepadPollResult(
        InputManager &manager, int gamepadId, const GamepadPollDiff &diff, bool succeeded
    ) {
        manager.applyGamepadPollResult(gamepadId, diff, succeeded);
    }
};

} // namespace IRInput::detail

namespace {

using namespace IRInput;

TEST(NextButtonStatusTest, CoversEveryStateAndEdgeCombination) {
    for (int currentValue = NOT_HELD; currentValue <= PRESSED_AND_RELEASED; ++currentValue) {
        const auto current = static_cast<ButtonStatuses>(currentValue);
        for (const bool pressed : {false, true}) {
            for (const bool released : {false, true}) {
                ButtonStatuses expected = current;
                if (pressed && released) {
                    expected = PRESSED_AND_RELEASED;
                } else if (pressed) {
                    expected = PRESSED;
                } else if (released) {
                    expected = RELEASED;
                } else if (current == PRESSED) {
                    expected = HELD;
                } else if (current == RELEASED || current == PRESSED_AND_RELEASED) {
                    expected = NOT_HELD;
                }
                EXPECT_EQ(nextButtonStatus(current, pressed, released), expected)
                    << currentValue << " " << pressed << " " << released;
            }
        }
    }
}

TEST(GamepadPollDiffTest, ReportsEdgesHeldStateAndFailedPollRestValues) {
    GamepadButtonState previous{};
    previous[kGamepadButtonB] = true;
    previous[kGamepadButtonX] = true;
    GLFWgamepadstate raw{};
    raw.buttons[kGamepadButtonA] = GLFW_PRESS;
    raw.buttons[kGamepadButtonX] = GLFW_PRESS;
    raw.axes[kGamepadAxisLeftX] = 0.25f;
    raw.axes[kGamepadAxisLeftTrigger] = 0.75f;

    const IRInput::detail::GamepadPollDiff live =
        IRInput::detail::diffGamepadPoll(previous, raw, true);
    EXPECT_TRUE(live.pressed_[kGamepadButtonA]);
    EXPECT_TRUE(live.released_[kGamepadButtonB]);
    EXPECT_TRUE(live.down_[kGamepadButtonX]);
    EXPECT_FALSE(live.pressed_[kGamepadButtonX]);
    EXPECT_FALSE(live.released_[kGamepadButtonX]);
    EXPECT_FLOAT_EQ(live.axes_[kGamepadAxisLeftX], 0.25f);
    EXPECT_FLOAT_EQ(live.axes_[kGamepadAxisLeftTrigger], 0.75f);

    const IRInput::detail::GamepadPollDiff failed =
        IRInput::detail::diffGamepadPoll(previous, raw, false);
    EXPECT_TRUE(failed.released_[kGamepadButtonB]);
    EXPECT_TRUE(failed.released_[kGamepadButtonX]);
    EXPECT_FLOAT_EQ(failed.axes_[kGamepadAxisLeftX], 0.0f);
    EXPECT_FLOAT_EQ(failed.axes_[kGamepadAxisLeftTrigger], -1.0f);
}

class GamepadInputTest : public testing::Test {
  protected:
    void SetUp() override {
        if (!m_window.open()) {
            GTEST_SKIP() << "no GLFW window on this host";
        }
        m_entities.emplace();
        m_systems.emplace();
        m_input.emplace();
        IRInput::beginSyntheticInput();
    }

    void TearDown() override {
        m_input.reset();
        m_systems.reset();
        m_entities.reset();
    }

    void tick() {
        IRInput::getInputManager().tick();
    }

    void advance(IRTime::Events event) {
        IRInput::getInputManager().advanceInputState(event);
    }

    IRTest::HiddenWindow m_window;
    std::optional<IREntity::EntityManager> m_entities;
    std::optional<IRSystem::SystemManager> m_systems;
    std::optional<IRInput::InputManager> m_input;
};

TEST_F(GamepadInputTest, SameFramePressAndReleaseAdvancesToNotHeldNextFrame) {
    IRInput::injectGamepadButton(kGamepadButtonA, PRESSED);
    IRInput::injectGamepadButton(kGamepadButtonA, RELEASED);
    tick();
    advance(IRTime::Events::INPUT);
    EXPECT_EQ(
        IRInput::getInputManager().getGamepadButtonStatus(kGamepadButtonA),
        PRESSED_AND_RELEASED
    );

    tick();
    advance(IRTime::Events::INPUT);
    EXPECT_EQ(IRInput::getInputManager().getGamepadButtonStatus(kGamepadButtonA), NOT_HELD);
}

TEST_F(GamepadInputTest, GamepadAndKeyboardSharePerEventSnapshots) {
    IRInput::injectGamepadButton(kGamepadButtonA, PRESSED);
    IRInput::injectButton(kKeyButtonSpace, PRESSED);
    tick();

    const auto expectSame = [this](IRTime::Events event, ButtonStatuses expected) {
        advance(event);
        EXPECT_EQ(IRInput::getInputManager().getGamepadButtonStatus(kGamepadButtonA), expected);
        EXPECT_EQ(IRInput::getInputManager().getButtonStatus(kKeyButtonSpace), expected);
    };
    expectSame(IRTime::Events::INPUT, PRESSED);
    expectSame(IRTime::Events::UPDATE, PRESSED);
    expectSame(IRTime::Events::UPDATE, HELD);
    expectSame(IRTime::Events::RENDER, PRESSED);
}

TEST_F(GamepadInputTest, AxisValuesAreStableAcrossEventsAndUseGlfwRestValues) {
    IRInput::injectGamepadAxis(kGamepadAxisLeftX, 0.5f);
    tick();
    for (const IRTime::Events event : kTrackedEvents) {
        advance(event);
        EXPECT_FLOAT_EQ(IRInput::getGamepadAxis(kGamepadAxisLeftX), 0.5f);
        EXPECT_FLOAT_EQ(IRInput::getGamepadAxis(kGamepadAxisLeftTrigger), -1.0f);
    }
}

TEST_F(GamepadInputTest, FailedPollLeavesDisconnectedPadReadableAtRest) {
    IRInput::injectGamepadButton(kGamepadButtonA, PRESSED);
    IRInput::injectGamepadAxis(kGamepadAxisLeftX, 0.5f);
    tick();
    advance(IRTime::Events::INPUT);
    advance(IRTime::Events::INPUT);

    GamepadButtonState previous{};
    previous[kGamepadButtonA] = true;
    const GLFWgamepadstate raw{};
    const IRInput::detail::GamepadPollDiff failed =
        IRInput::detail::diffGamepadPoll(previous, raw, false);
    IRInput::detail::InputManagerTestAccess::applyGamepadPollResult(
        IRInput::getInputManager(),
        0,
        failed,
        false
    );

    advance(IRTime::Events::INPUT);
    EXPECT_EQ(IRInput::getInputManager().getGamepadButtonStatus(kGamepadButtonA), RELEASED);
    EXPECT_FLOAT_EQ(IRInput::getGamepadAxis(kGamepadAxisLeftX), 0.0f);
    EXPECT_FLOAT_EQ(IRInput::getGamepadAxis(kGamepadAxisLeftTrigger), -1.0f);

    advance(IRTime::Events::INPUT);
    EXPECT_EQ(IRInput::getInputManager().getGamepadButtonStatus(kGamepadButtonA), NOT_HELD);
}

#ifndef IR_RELEASE
TEST_F(GamepadInputTest, InvalidIdAndStatusAssert) {
    EXPECT_THROW(IRInput::getGamepadAxis(kGamepadAxisLeftX), std::runtime_error);
    EXPECT_THROW(IRInput::injectGamepadButton(kGamepadButtonA, PRESSED, -1), std::runtime_error);
    EXPECT_THROW(IRInput::injectGamepadButton(kGamepadButtonA, HELD), std::runtime_error);
    EXPECT_THROW(IRInput::injectGamepadAxis(kGamepadAxisLeftX, 0.0f, -1), std::runtime_error);
    IRInput::injectGamepadButton(kGamepadButtonA, PRESSED);
    tick();
    advance(IRTime::Events::INPUT);
    EXPECT_THROW(IRInput::checkGamepadButton(kGamepadButtonA, NOT_HELD), std::runtime_error);
}
#endif

TEST_F(GamepadInputTest, DeprecatedSystemExecutesWithoutMatchingEntities) {
    const IRSystem::SystemId id = IRSystem::createSystem<IRSystem::INPUT_GAMEPAD>();
    m_systems->setTimingEnabled(true);
    m_systems->executeSystem(id);
    EXPECT_GT(m_systems->getTimingAccum(id).callCount_, 0u);
    EXPECT_EQ(m_systems->getTimingAccum(id).totalEntityCount_, 0u);
}

} // namespace
