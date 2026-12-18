#include <irreden/ir_input.hpp>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_window.hpp>

#include <algorithm>

#include <irreden/input/input_manager.hpp>

namespace IRInput {

namespace detail {

GamepadPollDiff diffGamepadPoll(
    const GamepadButtonState &previous, const GLFWgamepadstate &current, bool succeeded
) {
    GamepadPollDiff diff;
    for (int axis = 0; axis < kNumGamepadAxes; ++axis) {
        diff.axes_[axis] =
            succeeded ? current.axes[axis] : gamepadAxisRestValue(static_cast<GamepadAxes>(axis));
    }
    for (int button = 0; button < kNumGamepadButtons; ++button) {
        const bool down = succeeded && current.buttons[button] == GLFW_PRESS;
        diff.down_[button] = down;
        diff.pressed_[button] = down && !previous[button];
        diff.released_[button] = !down && previous[button];
    }
    return diff;
}

} // namespace detail

void EventInputState::resize(int numButtons) {
    buttonStates_.resize(numButtons, ButtonStatuses::NOT_HELD);
    pressAccumulator_.resize(numButtons, false);
    releaseAccumulator_.resize(numButtons, false);
    mousePosition_ = {0.0, 0.0};
}

void EventInputState::resizeGamepads(int numGamepads) {
    const std::size_t oldSize = gamepadAxes_.size();
    gamepadButtonStates_.resize(numGamepads);
    gamepadPressAccumulators_.resize(numGamepads);
    gamepadReleaseAccumulators_.resize(numGamepads);
    gamepadAxes_.resize(numGamepads);
    for (std::size_t gamepad = oldSize; gamepad < gamepadAxes_.size(); ++gamepad) {
        gamepadButtonStates_[gamepad].fill(ButtonStatuses::NOT_HELD);
        gamepadPressAccumulators_[gamepad].fill(false);
        gamepadReleaseAccumulators_[gamepad].fill(false);
        for (int axis = 0; axis < kNumGamepadAxes; ++axis) {
            gamepadAxes_[gamepad][axis] = gamepadAxisRestValue(static_cast<GamepadAxes>(axis));
        }
    }
}

InputManager::InputManager()
    : m_scrollEntitiesThisFrame{}
    , m_buttonPressesThisFrame{}
    , m_buttonReleasesThisFrame{} {
    m_buttonPressesThisFrame.resize(static_cast<int>(kNumKeyMouseButtons));
    m_buttonReleasesThisFrame.resize(static_cast<int>(kNumKeyMouseButtons));

    for (IRTime::Events event : kTrackedEvents) {
        m_eventStates[event].resize(static_cast<int>(kNumKeyMouseButtons));
    }

    initKeyMouseButtonEntities();
    initGamepads();

    g_inputManager = this;
    IRE_LOG_INFO("Created InputManager");
}

InputManager::~InputManager() {
    if (g_inputManager == this) {
        g_inputManager = nullptr;
    }
    IRE_LOG_INFO("Destroyed InputManager");
}

void InputManager::tick() {
    ++m_inputTick;
    for (const EntityId entity : m_scrollEntitiesThisFrame) {
        if (IREntity::entityExists(entity)) {
            IREntity::getEntityManager().destroyEntity(entity);
        }
    }
    m_scrollEntitiesThisFrame.clear();
    m_scrollStepsThisFrame = 0;
    m_scrollOffsetThisFrame = IRMath::dvec2(0.0, 0.0);
    m_pointerGesturesThisFrame.clear();
    m_fileDropsThisFrame.clear();
    std::fill(m_buttonPressesThisFrame.begin(), m_buttonPressesThisFrame.end(), 0);
    std::fill(m_buttonReleasesThisFrame.begin(), m_buttonReleasesThisFrame.end(), 0);

    if (m_syntheticInputActive) {
        drainInjectedInput();
        return;
    }

    processKeyMouseButtons(
        IRWindow::getWindow().getKeysPressedToProcess(),
        ButtonStatuses::PRESSED
    );
    processKeyMouseButtons(
        IRWindow::getWindow().getKeysReleasedToProcess(),
        ButtonStatuses::RELEASED
    );
    processKeyMouseButtons(
        IRWindow::getWindow().getMouseButtonsPressedToProcess(),
        ButtonStatuses::PRESSED
    );
    processKeyMouseButtons(
        IRWindow::getWindow().getMouseButtonsReleasedToProcess(),
        ButtonStatuses::RELEASED
    );
    processScrolls(IRWindow::getWindow().getScrollsToProcess());
    processPointerGestures(IRWindow::getWindow().getPointerGesturesToProcess());
    processFileDrops(IRWindow::getWindow().getFileDropsToProcess());
    pollGamepads();
}

void InputManager::advanceInputState(IRTime::Events event) {
    m_currentEvent = event;
    EventInputState &state = m_eventStates[event];
    const int numButtons = static_cast<int>(state.buttonStates_.size());

    for (int i = 0; i < numButtons; ++i) {
        const bool pressed = state.pressAccumulator_[i];
        const bool released = state.releaseAccumulator_[i];
        state.buttonStates_[i] = nextButtonStatus(state.buttonStates_[i], pressed, released);
    }
    for (std::size_t gamepad = 0; gamepad < state.gamepadButtonStates_.size(); ++gamepad) {
        for (int button = 0; button < kNumGamepadButtons; ++button) {
            state.gamepadButtonStates_[gamepad][button] = nextButtonStatus(
                state.gamepadButtonStates_[gamepad][button],
                state.gamepadPressAccumulators_[gamepad][button],
                state.gamepadReleaseAccumulators_[gamepad][button]
            );
        }
        state.gamepadPressAccumulators_[gamepad].fill(false);
        state.gamepadReleaseAccumulators_[gamepad].fill(false);
    }

    std::fill(state.pressAccumulator_.begin(), state.pressAccumulator_.end(), false);
    std::fill(state.releaseAccumulator_.begin(), state.releaseAccumulator_.end(), false);
    if (m_syntheticInputActive) {
        state.mousePosition_ = m_syntheticCursorScreen;
    } else {
        IRWindow::getCursorPosition(state.mousePosition_);
    }
}

ButtonStatuses InputManager::getButtonStatus(KeyMouseButtons button) const {
    return currentEventState().buttonStates_.at(static_cast<int>(button));
}

bool InputManager::checkButtonPressed(KeyMouseButtons button) const {
    ButtonStatuses status = getButtonStatus(button);
    return status == ButtonStatuses::PRESSED || status == ButtonStatuses::PRESSED_AND_RELEASED;
}

bool InputManager::checkButtonDown(KeyMouseButtons button) const {
    ButtonStatuses status = getButtonStatus(button);
    return status == ButtonStatuses::PRESSED || status == ButtonStatuses::HELD;
}

bool InputManager::checkButtonReleased(KeyMouseButtons button) const {
    ButtonStatuses status = getButtonStatus(button);
    return status == ButtonStatuses::RELEASED || status == ButtonStatuses::PRESSED_AND_RELEASED;
}

bool InputManager::checkButton(KeyMouseButtons button, ButtonStatuses status) const {
    if (status == ButtonStatuses::PRESSED) {
        return checkButtonPressed(button);
    }
    if (status == ButtonStatuses::RELEASED) {
        return checkButtonReleased(button);
    }
    if (status == ButtonStatuses::HELD) {
        return checkButtonDown(button);
    }
    IR_ASSERT(false, "Invalid button status to check");
    return false;
}

vec2 InputManager::getMousePosition() const {
    return vec2(currentEventState().mousePosition_);
}

int InputManager::getButtonPressesThisFrame(KeyMouseButtons button) const {
    return m_buttonPressesThisFrame.at(static_cast<int>(button));
}

int InputManager::getButtonReleasesThisFrame(KeyMouseButtons button) const {
    return m_buttonReleasesThisFrame.at(static_cast<int>(button));
}

bool InputManager::hasAnyButtonPressedThisFrame() const {
    for (const int presses : m_buttonPressesThisFrame) {
        if (presses > 0) {
            return true;
        }
    }
    return false;
}

bool InputManager::checkGamepadButton(
    GamepadButtons button, ButtonStatuses status, int irGamepadId
) const {
    IR_ASSERT(
        status == ButtonStatuses::PRESSED || status == ButtonStatuses::HELD ||
            status == ButtonStatuses::RELEASED,
        "Invalid button status to check"
    );
    const ButtonStatuses current = getGamepadButtonStatus(button, irGamepadId);
    if (status == ButtonStatuses::PRESSED) {
        return current == ButtonStatuses::PRESSED ||
               current == ButtonStatuses::PRESSED_AND_RELEASED;
    }
    if (status == ButtonStatuses::RELEASED) {
        return current == ButtonStatuses::RELEASED ||
               current == ButtonStatuses::PRESSED_AND_RELEASED;
    }
    return current == ButtonStatuses::PRESSED || current == ButtonStatuses::HELD;
}

ButtonStatuses InputManager::getGamepadButtonStatus(GamepadButtons button, int irGamepadId) const {
    IR_ASSERT(
        irGamepadId >= 0 && irGamepadId < static_cast<int>(m_gamepadsConnected.size()),
        "Gamepad {} has no state",
        irGamepadId
    );
    return currentEventState().gamepadButtonStates_[irGamepadId][button];
}

float InputManager::getGamepadAxis(GamepadAxes axis, int irGamepadId) const {
    IR_ASSERT(
        irGamepadId >= 0 && irGamepadId < static_cast<int>(m_gamepadsConnected.size()),
        "Gamepad {} has no state",
        irGamepadId
    );
    return currentEventState().gamepadAxes_[irGamepadId][axis];
}

void InputManager::applyButtonEvent(KeyMouseButtons irButton, ButtonStatuses status) {
    IR_ASSERT(
        status == ButtonStatuses::PRESSED || status == ButtonStatuses::RELEASED,
        "applyButtonEvent only accepts PRESSED or RELEASED, got {}",
        static_cast<int>(status)
    );
    if (status == ButtonStatuses::PRESSED) {
        ++m_buttonPressesThisFrame[irButton];
        for (auto &[event, eventState] : m_eventStates) {
            eventState.pressAccumulator_[static_cast<int>(irButton)] = true;
        }
    }
    if (status == ButtonStatuses::RELEASED) {
        ++m_buttonReleasesThisFrame[irButton];
        for (auto &[event, eventState] : m_eventStates) {
            eventState.releaseAccumulator_[static_cast<int>(irButton)] = true;
        }
    }
}

void InputManager::applyGamepadButtonEvent(
    int gamepadId, GamepadButtons button, ButtonStatuses status
) {
    IR_ASSERT(
        status == ButtonStatuses::PRESSED || status == ButtonStatuses::RELEASED,
        "applyGamepadButtonEvent only accepts PRESSED or RELEASED, got {}",
        static_cast<int>(status)
    );
    for (auto &[event, eventState] : m_eventStates) {
        if (status == ButtonStatuses::PRESSED) {
            eventState.gamepadPressAccumulators_[gamepadId][button] = true;
        } else {
            eventState.gamepadReleaseAccumulators_[gamepadId][button] = true;
        }
    }
}

void InputManager::setGamepadAxis(int gamepadId, GamepadAxes axis, float value) {
    for (auto &[event, eventState] : m_eventStates) {
        eventState.gamepadAxes_[gamepadId][axis] = value;
    }
}

void InputManager::applyGamepadPollResult(
    int gamepadId, const detail::GamepadPollDiff &diff, bool succeeded
) {
    for (int button = 0; button < kNumGamepadButtons; ++button) {
        if (diff.pressed_[button]) {
            applyGamepadButtonEvent(
                gamepadId,
                static_cast<GamepadButtons>(button),
                ButtonStatuses::PRESSED
            );
        }
        if (diff.released_[button]) {
            applyGamepadButtonEvent(
                gamepadId,
                static_cast<GamepadButtons>(button),
                ButtonStatuses::RELEASED
            );
        }
    }
    for (int axis = 0; axis < kNumGamepadAxes; ++axis) {
        setGamepadAxis(gamepadId, static_cast<GamepadAxes>(axis), diff.axes_[axis]);
    }
    m_polledGamepadButtons[gamepadId] = diff.down_;
    if (!succeeded) {
        m_gamepadsConnected[gamepadId] = false;
    }
}

void InputManager::resizeGamepadStorage(int numGamepads) {
    if (numGamepads <= static_cast<int>(m_gamepadsConnected.size())) {
        return;
    }
    m_gamepadsConnected.resize(numGamepads, false);
    m_polledGamepadButtons.resize(numGamepads);
    for (auto &[event, eventState] : m_eventStates) {
        eventState.resizeGamepads(numGamepads);
    }
}

void InputManager::pollGamepads() {
    for (std::size_t gamepad = 0; gamepad < m_gamepadJoystickIds.size(); ++gamepad) {
        if (!m_gamepadsConnected[gamepad]) {
            continue;
        }
        GLFWgamepadstate state{};
        const bool succeeded =
            IRWindow::getWindow().tryGetGamepadState(m_gamepadJoystickIds[gamepad], state);
        const detail::GamepadPollDiff diff =
            detail::diffGamepadPoll(m_polledGamepadButtons[gamepad], state, succeeded);
        applyGamepadPollResult(static_cast<int>(gamepad), diff, succeeded);
    }
}

void InputManager::processKeyMouseButtons(std::queue<int> &queueOfButtons, ButtonStatuses status) {
    while (!queueOfButtons.empty()) {
        const int button = queueOfButtons.front();
        queueOfButtons.pop();

        const KeyMouseButtons irButton = keyMouseButtonFromGlfw(button);
        if (irButton == kNullButton) {
            IRE_LOG_DEBUG(
                "Dropped unmapped button={}, status={}",
                button,
                static_cast<int>(status)
            );
            continue;
        }
        applyButtonEvent(irButton, status);

        IRE_LOG_DEBUG("Processed button={}, status={}", button, static_cast<int>(status));
    }
}

void InputManager::drainInjectedInput() {
    // Latch the pending cursor once per frame so every pipeline-event snapshot
    // this frame reads the same position (mirrors GLFW's per-frame cursor).
    m_syntheticCursorScreen = m_syntheticCursorPending;

    while (!m_injectedButtons.empty()) {
        const auto &[button, status] = m_injectedButtons.front();
        applyButtonEvent(button, status);
        m_injectedButtons.pop();

        IRE_LOG_DEBUG(
            "Processed button={}, status={}",
            static_cast<int>(button),
            static_cast<int>(status)
        );
    }

    while (!m_injectedGamepadButtons.empty()) {
        const InjectedGamepadButton event = m_injectedGamepadButtons.front();
        m_injectedGamepadButtons.pop();
        resizeGamepadStorage(event.gamepadId_ + 1);
        std::fill(
            m_gamepadsConnected.begin(),
            m_gamepadsConnected.begin() + event.gamepadId_ + 1,
            true
        );
        applyGamepadButtonEvent(event.gamepadId_, event.button_, event.status_);
    }
    while (!m_injectedGamepadAxes.empty()) {
        const InjectedGamepadAxis event = m_injectedGamepadAxes.front();
        m_injectedGamepadAxes.pop();
        resizeGamepadStorage(event.gamepadId_ + 1);
        std::fill(
            m_gamepadsConnected.begin(),
            m_gamepadsConnected.begin() + event.gamepadId_ + 1,
            true
        );
        setGamepadAxis(event.gamepadId_, event.axis_, event.value_);
    }

    // Scroll injection reuses the GLFW scroll path and its one-frame entity lifetime.
    processScrolls(m_injectedScrolls);
    processPointerGestures(m_injectedPointerGestures);
    processFileDrops(m_injectedFileDrops);
}

void InputManager::processPointerGestures(std::queue<PointerGestureEvent> &events) {
    while (!events.empty()) {
        m_pointerGesturesThisFrame.push_back(events.front());
        events.pop();
    }
}

void InputManager::processFileDrops(std::queue<FileDropEvent> &events) {
    while (!events.empty()) {
        m_fileDropsThisFrame.push_back(std::move(events.front()));
        events.pop();
    }
}

void InputManager::processScrolls(std::queue<std::pair<double, double>> &queueOfScrolls) {
    while (!queueOfScrolls.empty()) {
        std::pair<double, double> scroll = queueOfScrolls.front();
        EntityId entityScroll = IREntity::createEntity<kMouseScroll>(scroll.first, scroll.second);
        m_scrollEntitiesThisFrame.push_back(entityScroll);
        if (scroll.second > 0.0) {
            ++m_scrollStepsThisFrame;
        } else if (scroll.second < 0.0) {
            --m_scrollStepsThisFrame;
        }
        m_scrollOffsetThisFrame += IRMath::dvec2(scroll.first, scroll.second);
        queueOfScrolls.pop();

        IRE_LOG_DEBUG("Processed scroll xoffset={}, yoffset={}", scroll.first, scroll.second);
    }
}

void InputManager::initKeyMouseButtonEntities() {
    for (int i = 0; i < KeyMouseButtons::kNumKeyMouseButtons; ++i) {
        EntityId entityNewButton = Prefab<kKeyMouseButton>::create(static_cast<KeyMouseButtons>(i));
        m_keyMouseButtonEntities.insert({static_cast<KeyMouseButtons>(i), entityNewButton});
    }
}

void InputManager::initGamepads() {
    for (int i = GLFW_JOYSTICK_1; i <= GLFW_JOYSTICK_LAST; i++) {
        if (IRWindow::getWindow().joystickPresent(i) &&
            IRWindow::getWindow().joystickIsGamepad(i)) {
            m_gamepadJoystickIds.push_back(i);
        }
    }
    resizeGamepadStorage(static_cast<int>(m_gamepadJoystickIds.size()));
    std::fill(m_gamepadsConnected.begin(), m_gamepadsConnected.end(), true);
}

EventInputState &InputManager::currentEventState() {
    return m_eventStates[m_currentEvent];
}

const EventInputState &InputManager::currentEventState() const {
    return m_eventStates.at(m_currentEvent);
}

void InputManager::beginSyntheticInput() {
    m_syntheticInputActive = true;
    IRE_LOG_INFO("InputManager: synthetic input active (GLFW input suppressed)");
}

void InputManager::injectMouseMove(IRMath::ivec2 screenPx) {
    IR_ASSERT(m_syntheticInputActive, "injectMouseMove requires beginSyntheticInput()");
    m_syntheticCursorPending =
        IRMath::dvec2(static_cast<double>(screenPx.x), static_cast<double>(screenPx.y));
}

void InputManager::injectButton(KeyMouseButtons button, ButtonStatuses status) {
    IR_ASSERT(m_syntheticInputActive, "injectButton requires beginSyntheticInput()");
    m_injectedButtons.push({button, status});
    switch (button) {
    case kKeyButtonLeftShift:
    case kKeyButtonRightShift:
    case kKeyButtonLeftControl:
    case kKeyButtonRightControl:
    case kKeyButtonLeftAlt:
    case kKeyButtonRightAlt:
    case kKeyButtonLeftSuper:
    case kKeyButtonRightSuper:
        m_syntheticButtonsDown[button] = status == ButtonStatuses::PRESSED;
        break;
    default:
        break;
    }
}

void InputManager::injectGamepadButton(
    GamepadButtons button, ButtonStatuses status, int irGamepadId
) {
    IR_ASSERT(m_syntheticInputActive, "injectGamepadButton requires beginSyntheticInput()");
    IR_ASSERT(
        irGamepadId >= 0 && irGamepadId <= GLFW_JOYSTICK_LAST,
        "Gamepad id {} is outside the synthetic range",
        irGamepadId
    );
    IR_ASSERT(
        status == ButtonStatuses::PRESSED || status == ButtonStatuses::RELEASED,
        "injectGamepadButton only accepts PRESSED or RELEASED"
    );
    m_injectedGamepadButtons.push({button, status, irGamepadId});
}

void InputManager::injectGamepadAxis(GamepadAxes axis, float value, int irGamepadId) {
    IR_ASSERT(m_syntheticInputActive, "injectGamepadAxis requires beginSyntheticInput()");
    IR_ASSERT(
        irGamepadId >= 0 && irGamepadId <= GLFW_JOYSTICK_LAST,
        "Gamepad id {} is outside the synthetic range",
        irGamepadId
    );
    m_injectedGamepadAxes.push({axis, value, irGamepadId});
}

void InputManager::injectScroll(double xOffset, double yOffset) {
    PointerGestureEvent event;
    event.scroll_ = {xOffset, yOffset};
    event.windowPoint_ = m_syntheticCursorPending;
    const auto down = [this](KeyMouseButtons left, KeyMouseButtons right) {
        return m_syntheticButtonsDown[left] || m_syntheticButtonsDown[right];
    };
    event.modifiers_ =
        (down(kKeyButtonLeftShift, kKeyButtonRightShift) ? kModifierShift : 0) |
        (down(kKeyButtonLeftControl, kKeyButtonRightControl) ? kModifierControl : 0) |
        (down(kKeyButtonLeftAlt, kKeyButtonRightAlt) ? kModifierAlt : 0) |
        (down(kKeyButtonLeftSuper, kKeyButtonRightSuper) ? kModifierSuper : 0);
    injectPointerGesture(event);
}

void InputManager::injectPointerGesture(const PointerGestureEvent &event) {
    IR_ASSERT(m_syntheticInputActive, "injectPointerGesture requires beginSyntheticInput()");
    m_injectedPointerGestures.push(event);
    if (event.kind_ == PointerGestureKind::SCROLL &&
        (event.scroll_.x != 0.0 || event.scroll_.y != 0.0))
        m_injectedScrolls.push({event.scroll_.x, event.scroll_.y});
}

void InputManager::injectFileDrop(FileDropEvent event) {
    IR_ASSERT(m_syntheticInputActive, "injectFileDrop requires beginSyntheticInput()");
    m_injectedFileDrops.push(std::move(event));
}

} // namespace IRInput
