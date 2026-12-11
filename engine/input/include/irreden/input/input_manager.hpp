#ifndef INPUT_MANAGER_H
#define INPUT_MANAGER_H

#include <irreden/ir_profile.hpp>

#include <irreden/input/ir_input_types.hpp>
#include <irreden/input/components/component_keyboard_key_status.hpp>
#include <irreden/input/components/component_key_mouse_button.hpp>
#include <irreden/input/components/component_mouse_position.hpp>
#include <irreden/input/entities/entity_key_mouse_button.hpp>
#include <irreden/time/ir_time_types.hpp>
#include <irreden/window/file_drop.hpp>
#include <irreden/window/pointer_gesture.hpp>

#include <array>
#include <cstdint>
#include <unordered_map>
#include <queue>
#include <utility>
#include <span>
#include <vector>

using namespace IRComponents;
using namespace IREntity;

namespace IRInput {

using IRWindow::FileDropEvent;
using IRWindow::hasGesturePhase;
using IRWindow::PointerGestureEvent;
using IRWindow::PointerGestureKind;
using IRWindow::PointerGesturePhase;
using IRWindow::PointerGestureSource;

constexpr int kNumTrackedEvents = 3;
constexpr std::array<IRTime::Events, kNumTrackedEvents> kTrackedEvents = {
    IRTime::Events::INPUT, IRTime::Events::UPDATE, IRTime::Events::RENDER
};

using GamepadButtonState = std::array<bool, kNumGamepadButtons>;
using GamepadButtonStatuses = std::array<ButtonStatuses, kNumGamepadButtons>;
using GamepadAxesState = std::array<float, kNumGamepadAxes>;

namespace detail {

struct InputManagerTestAccess;

struct GamepadPollDiff {
    GamepadButtonState down_{};
    GamepadButtonState pressed_{};
    GamepadButtonState released_{};
    GamepadAxesState axes_{};
};

GamepadPollDiff diffGamepadPoll(
    const GamepadButtonState &previous, const GLFWgamepadstate &current, bool succeeded
);

} // namespace detail

struct EventInputState {
    std::vector<ButtonStatuses> buttonStates_;
    std::vector<bool> pressAccumulator_;
    std::vector<bool> releaseAccumulator_;
    std::vector<GamepadButtonStatuses> gamepadButtonStates_;
    std::vector<GamepadButtonState> gamepadPressAccumulators_;
    std::vector<GamepadButtonState> gamepadReleaseAccumulators_;
    std::vector<GamepadAxesState> gamepadAxes_;
    IRMath::dvec2 mousePosition_;

    void resize(int numButtons);
    void resizeGamepads(int numGamepads);
};

class InputManager {
  public:
    InputManager();
    ~InputManager();

    void tick();
    void advanceInputState(IRTime::Events event);
    std::uint64_t inputTick() const {
        return m_inputTick;
    }
    IRTime::Events currentEvent() const {
        return m_currentEvent;
    }

    ButtonStatuses getButtonStatus(KeyMouseButtons button) const;
    bool checkButtonPressed(KeyMouseButtons button) const;
    bool checkButtonDown(KeyMouseButtons button) const;
    bool checkButtonReleased(KeyMouseButtons button) const;
    bool checkButton(KeyMouseButtons button, ButtonStatuses status) const;
    IRMath::vec2 getMousePosition() const;
    int getButtonPressesThisFrame(KeyMouseButtons button) const;
    int getButtonReleasesThisFrame(KeyMouseButtons button) const;
    bool hasAnyButtonPressedThisFrame() const;
    // This frame's summed wheel steps (+1 per event with yoffset > 0, -1 per
    // event below, the CAMERA_SCROLL_ZOOM rule) and raw offset sum. Filled in
    // `tick()`, so INPUT, UPDATE and RENDER readers see the same value even
    // after LIFETIME destroys the C_MouseScroll entities.
    int getScrollSteps() const {
        return m_scrollStepsThisFrame;
    }
    IRMath::vec2 getScrollOffset() const {
        return IRMath::vec2(m_scrollOffsetThisFrame);
    }
    std::span<const PointerGestureEvent> getPointerGestures() const {
        return m_pointerGesturesThisFrame;
    }
    // The file drops delivered this frame, in arrival order. Filled in
    // `tick()` and unchanged across INPUT, UPDATE and RENDER; the view expires
    // at the next `tick()`, and a drop nobody read by then is gone.
    std::span<const FileDropEvent> getFileDrops() const {
        return m_fileDropsThisFrame;
    }
    bool
    checkGamepadButton(GamepadButtons button, ButtonStatuses status, int irGamepadId = 0) const;
    ButtonStatuses getGamepadButtonStatus(GamepadButtons button, int irGamepadId = 0) const;
    float getGamepadAxis(GamepadAxes axis, int irGamepadId = 0) const;

    // Synthetic input: deterministic injection so a headless run can
    // drive the cursor and buttons without GLFW — the missing primitive the
    // GUI/mouse verification harness depends on. `beginSyntheticInput`
    // flips the manager to consume injected events for the rest of the run,
    // mirroring `IRVideo::isAutoCaptureActive()`'s run-scoped fixed-step flip.
    // When inactive the GLFW path stays byte-identical to today.
    void beginSyntheticInput();
    bool isSyntheticInputActive() const {
        return m_syntheticInputActive;
    }
    // Set the cursor (screen pixels, GLFW's space) for the next frame's snapshot.
    void injectMouseMove(IRMath::ivec2 screenPx);
    // Enqueue a button press/release, applied at the next frame boundary.
    void injectButton(KeyMouseButtons button, ButtonStatuses status);
    void injectGamepadButton(GamepadButtons button, ButtonStatuses status, int irGamepadId = 0);
    void injectGamepadAxis(GamepadAxes axis, float value, int irGamepadId = 0);
    // Enqueue a scroll delta, applied at the next frame boundary.
    void injectScroll(double xOffset, double yOffset);
    void injectPointerGesture(const PointerGestureEvent &event);
    // Enqueue a file drop, delivered at the next frame boundary. The cursor
    // snapshot is unchanged.
    void injectFileDrop(FileDropEvent event);

  private:
    friend struct detail::InputManagerTestAccess;

    std::unordered_map<KeyMouseButtons, EntityId> m_keyMouseButtonEntities;
    std::vector<int> m_gamepadJoystickIds;
    std::vector<bool> m_gamepadsConnected;
    std::vector<GamepadButtonState> m_polledGamepadButtons;

    std::vector<EntityId> m_scrollEntitiesThisFrame;
    int m_scrollStepsThisFrame = 0;
    IRMath::dvec2 m_scrollOffsetThisFrame{0.0, 0.0};
    std::vector<PointerGestureEvent> m_pointerGesturesThisFrame;
    std::vector<FileDropEvent> m_fileDropsThisFrame;
    std::vector<int> m_buttonPressesThisFrame;
    std::vector<int> m_buttonReleasesThisFrame;

    std::unordered_map<IRTime::Events, EventInputState> m_eventStates;
    IRTime::Events m_currentEvent = IRTime::Events::INPUT;

    // Synthetic-input state (see the public inject API above). When
    // `m_syntheticInputActive` is set, `tick()` drains these injected queues
    // instead of the GLFW window queues and `advanceInputState` snapshots
    // `m_syntheticCursorScreen` instead of the live GLFW cursor. The pending
    // cursor is latched into the current one once per `tick()` so every
    // pipeline-event snapshot in a frame reads the same position.
    bool m_syntheticInputActive = false;
    IRMath::dvec2 m_syntheticCursorScreen{0.0, 0.0};
    IRMath::dvec2 m_syntheticCursorPending{0.0, 0.0};
    std::queue<std::pair<KeyMouseButtons, ButtonStatuses>> m_injectedButtons;
    struct InjectedGamepadButton {
        GamepadButtons button_;
        ButtonStatuses status_;
        int gamepadId_;
    };
    struct InjectedGamepadAxis {
        GamepadAxes axis_;
        float value_;
        int gamepadId_;
    };
    std::queue<InjectedGamepadButton> m_injectedGamepadButtons;
    std::queue<InjectedGamepadAxis> m_injectedGamepadAxes;
    std::queue<std::pair<double, double>> m_injectedScrolls;
    std::queue<PointerGestureEvent> m_injectedPointerGestures;
    std::queue<FileDropEvent> m_injectedFileDrops;
    std::array<bool, kNumKeyMouseButtons> m_syntheticButtonsDown{};
    std::uint64_t m_inputTick = 0;

    void processKeyMouseButtons(std::queue<int> &queueOfButtons, ButtonStatuses status);

    void processScrolls(std::queue<std::pair<double, double>> &queueOfScrolls);
    void processPointerGestures(std::queue<PointerGestureEvent> &events);
    void processFileDrops(std::queue<FileDropEvent> &events);

    // Records one button event into the per-event accumulators + frame counters.
    // Shared by the GLFW drain (`processKeyMouseButtons`) and synthetic injection.
    void applyButtonEvent(KeyMouseButtons button, ButtonStatuses status);
    void applyGamepadButtonEvent(int gamepadId, GamepadButtons button, ButtonStatuses status);
    void setGamepadAxis(int gamepadId, GamepadAxes axis, float value);
    void applyGamepadPollResult(int gamepadId, const detail::GamepadPollDiff &diff, bool succeeded);
    void resizeGamepadStorage(int numGamepads);
    void pollGamepads();

    // Drains the injected queues into the same per-event state the GLFW path
    // writes; the synthetic counterpart of the `tick()` GLFW drain.
    void drainInjectedInput();

    void initKeyMouseButtonEntities();
    void initGamepads();

    EventInputState &currentEventState();
    const EventInputState &currentEventState() const;
};

} // namespace IRInput

#endif /* INPUT_MANAGER_H */
