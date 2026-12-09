#ifndef IR_INPUT_TYPES_H
#define IR_INPUT_TYPES_H

// #include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <array>
#include <cstdint>
#include <string_view>
#include <unordered_map>

namespace IRInput {
/// Physical device categories that can produce input events.
enum InputDevices { kKeyboard, kGamepad, kMouse, kMidi };

/// Per-button state machine tracked by `InputManager`.
/// Transitions each pipeline event via `advanceInputState(event)`:
/// ```
/// NOT_HELD → (press)                → PRESSED
/// PRESSED  → (held next frame)      → HELD
/// HELD     → (release)              → RELEASED
/// RELEASED → (idle next frame)      → NOT_HELD
/// PRESSED  → (release in same frame)→ PRESSED_AND_RELEASED
/// ```
enum ButtonStatuses { NOT_HELD, PRESSED, HELD, RELEASED, PRESSED_AND_RELEASED };

/// Categories of input source used when registering commands.
enum InputTypes { KEY_MOUSE, GAMEPAD, MIDI_NOTE, MIDI_CC };

/// Bitmask type for keyboard modifier state.
using KeyModifierMask = uint8_t;
/// No modifiers held.
constexpr KeyModifierMask kModifierNone = 0;
/// Shift is held.
constexpr KeyModifierMask kModifierShift = 1 << 0;
/// Control is held.
constexpr KeyModifierMask kModifierControl = 1 << 1;
/// Alt is held.
constexpr KeyModifierMask kModifierAlt = 1 << 2;
/// Super is held (Command on macOS).
constexpr KeyModifierMask kModifierSuper = 1 << 3;
constexpr KeyModifierMask kModifierAll =
    kModifierShift | kModifierControl | kModifierAlt | kModifierSuper;

constexpr bool
modifiersMatch(KeyModifierMask required, KeyModifierMask blocked, KeyModifierMask held) {
    return (held & required) == required && (held & blocked) == 0;
}

/// MIDI output event types (note-on / note-off) for MIDI-out commands.
enum OutputTypes { kMidiOutNotePressed, kMidiOutNoteReleased };

/// Unified keyboard + mouse button identifiers.
enum KeyMouseButtons {
    kNullButton = 0,
    kKeyButtonMinus,
    kKeyButtonEqual,
    kKeyButtonLeftControl,
    kKeyButtonRightControl,
    kKeyButtonEnter,
    kKeyButtonTab,
    kKeyButtonBackspace,
    kKeyButtonInsert,
    kKeyButtonDelete,
    kKeyButtonEscape,
    kKeyButtonUp,
    kKeyButtonDown,
    kKeyButtonLeft,
    kKeyButtonRight,
    kKeyButtonPageUp,
    kKeyButtonPageDown,
    kKeyButtonHome,
    kKeyButtonEnd,
    kKeyButtonCapsLock,
    kKeyButtonScrollLock,
    kKeyButtonNumLock,
    kKeyButtonPrintScreen,
    kKeyButtonPause,
    kKeyButtonF1,
    kKeyButtonF2,
    kKeyButtonF3,
    kKeyButtonF4,
    kKeyButtonF5,
    kKeyButtonF6,
    kKeyButtonF7,
    kKeyButtonF8,
    kKeyButtonF9,
    kKeyButtonF10,
    kKeyButtonF11,
    kKeyButtonF12,
    kKeyButtonF13,
    kKeyButtonF14,
    kKeyButtonF15,
    kKeyButtonF16,
    kKeyButtonF17,
    kKeyButtonF18,
    kKeyButtonF19,
    kKeyButtonF20,
    kKeyButtonF21,
    kKeyButtonF22,
    kKeyButtonF23,
    kKeyButtonF24,
    kKeyButtonF25,
    kKeyButtonKP0,
    kKeyButtonKP1,
    kKeyButtonKP2,
    kKeyButtonKP3,
    kKeyButtonKP4,
    kKeyButtonKP5,
    kKeyButtonKP6,
    kKeyButtonKP7,
    kKeyButtonKP8,
    kKeyButtonKP9,
    kKeyButtonKPDecimal,
    kKeyButtonKPDivide,
    kKeyButtonKPMultiply,
    kKeyButtonKPSubtract,
    kKeyButtonKPAdd,
    kKeyButtonKPEnter,
    kKeyButtonKPEqual,
    kKeyButtonLeftShift,
    kKeyButtonRightShift,
    kKeyButtonLeftAlt,
    kKeyButtonRightAlt,
    kKeyButtonLeftSuper,
    kKeyButtonRightSuper,
    kKeyButtonMenu,
    kKeyButtonSpace,
    kKeyButtonApostrophe,
    kKeyButtonComma,
    kKeyButtonPeriod,
    kKeyButtonSlash,
    kKeyButtonSemicolon,
    kKeyButtonBackslash,
    kKeyButtonLeftBracket,
    kKeyButtonRightBracket,
    kKeyButtonGraveAccent,
    kKeyButtonWorld1,
    kKeyButtonWorld2,
    kKeyButtonA,
    kKeyButtonB,
    kKeyButtonC,
    kKeyButtonD,
    kKeyButtonE,
    kKeyButtonF,
    kKeyButtonG,
    kKeyButtonH,
    kKeyButtonI,
    kKeyButtonJ,
    kKeyButtonK,
    kKeyButtonL,
    kKeyButtonM,
    kKeyButtonN,
    kKeyButtonO,
    kKeyButtonP,
    kKeyButtonQ,
    kKeyButtonR,
    kKeyButtonS,
    kKeyButtonT,
    kKeyButtonU,
    kKeyButtonV,
    kKeyButtonW,
    kKeyButtonX,
    kKeyButtonY,
    kKeyButtonZ,
    kKeyButton0,
    kKeyButton1,
    kKeyButton2,
    kKeyButton3,
    kKeyButton4,
    kKeyButton5,
    kKeyButton6,
    kKeyButton7,
    kKeyButton8,
    kKeyButton9,

    kMouseButtonNull,
    kMouseButtonLeft,
    kMouseButtonRight,
    kMouseButtonMiddle,

    kNumKeyMouseButtons
};

struct KeyMouseButtonInfo {
    KeyMouseButtons button_;
    int glfwCode_;
    std::string_view label_;
    const char *luaName_;
    std::string_view cppName_;
};

constexpr int kNoGlfwCode = -2;

#define IR_KEY_MOUSE_BUTTON_INFO(button, glfwCode, label, luaName)                                 \
    KeyMouseButtonInfo {                                                                           \
        button, glfwCode, label, luaName, #button                                                  \
    }
inline constexpr std::array<KeyMouseButtonInfo, kNumKeyMouseButtons> kKeyMouseButtonInfo = {{
    IR_KEY_MOUSE_BUTTON_INFO(kNullButton, GLFW_KEY_UNKNOWN, "?", nullptr),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonMinus, GLFW_KEY_MINUS, "-", "MINUS"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonEqual, GLFW_KEY_EQUAL, "=", "EQUAL"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonLeftControl, GLFW_KEY_LEFT_CONTROL, "LCTRL", "LEFT_CONTROL"),
    IR_KEY_MOUSE_BUTTON_INFO(
        kKeyButtonRightControl, GLFW_KEY_RIGHT_CONTROL, "RCTRL", "RIGHT_CONTROL"
    ),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonEnter, GLFW_KEY_ENTER, "ENTER", "ENTER"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonTab, GLFW_KEY_TAB, "TAB", "TAB"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonBackspace, GLFW_KEY_BACKSPACE, "BACKSPACE", "BACKSPACE"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonInsert, GLFW_KEY_INSERT, "INS", "INSERT"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonDelete, GLFW_KEY_DELETE, "DEL", "DELETE"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonEscape, GLFW_KEY_ESCAPE, "ESC", "ESCAPE"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonUp, GLFW_KEY_UP, "UP", "UP"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonDown, GLFW_KEY_DOWN, "DOWN", "DOWN"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonLeft, GLFW_KEY_LEFT, "LEFT", "LEFT"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonRight, GLFW_KEY_RIGHT, "RIGHT", "RIGHT"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonPageUp, GLFW_KEY_PAGE_UP, "PGUP", "PAGE_UP"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonPageDown, GLFW_KEY_PAGE_DOWN, "PGDN", "PAGE_DOWN"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonHome, GLFW_KEY_HOME, "HOME", "HOME"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonEnd, GLFW_KEY_END, "END", "END"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonCapsLock, GLFW_KEY_CAPS_LOCK, "CAPSLOCK", "CAPS_LOCK"),
    IR_KEY_MOUSE_BUTTON_INFO(
        kKeyButtonScrollLock, GLFW_KEY_SCROLL_LOCK, "SCROLLLOCK", "SCROLL_LOCK"
    ),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonNumLock, GLFW_KEY_NUM_LOCK, "NUMLOCK", "NUM_LOCK"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonPrintScreen, GLFW_KEY_PRINT_SCREEN, "PRTSC", "PRINT_SCREEN"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonPause, GLFW_KEY_PAUSE, "PAUSE", "PAUSE"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF1, GLFW_KEY_F1, "F1", "F1"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF2, GLFW_KEY_F2, "F2", "F2"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF3, GLFW_KEY_F3, "F3", "F3"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF4, GLFW_KEY_F4, "F4", "F4"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF5, GLFW_KEY_F5, "F5", "F5"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF6, GLFW_KEY_F6, "F6", "F6"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF7, GLFW_KEY_F7, "F7", "F7"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF8, GLFW_KEY_F8, "F8", "F8"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF9, GLFW_KEY_F9, "F9", "F9"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF10, GLFW_KEY_F10, "F10", "F10"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF11, GLFW_KEY_F11, "F11", "F11"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF12, GLFW_KEY_F12, "F12", "F12"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF13, GLFW_KEY_F13, "F13", "F13"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF14, GLFW_KEY_F14, "F14", "F14"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF15, GLFW_KEY_F15, "F15", "F15"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF16, GLFW_KEY_F16, "F16", "F16"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF17, GLFW_KEY_F17, "F17", "F17"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF18, GLFW_KEY_F18, "F18", "F18"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF19, GLFW_KEY_F19, "F19", "F19"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF20, GLFW_KEY_F20, "F20", "F20"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF21, GLFW_KEY_F21, "F21", "F21"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF22, GLFW_KEY_F22, "F22", "F22"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF23, GLFW_KEY_F23, "F23", "F23"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF24, GLFW_KEY_F24, "F24", "F24"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF25, GLFW_KEY_F25, "F25", "F25"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP0, GLFW_KEY_KP_0, "KP0", "KP_0"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP1, GLFW_KEY_KP_1, "KP1", "KP_1"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP2, GLFW_KEY_KP_2, "KP2", "KP_2"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP3, GLFW_KEY_KP_3, "KP3", "KP_3"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP4, GLFW_KEY_KP_4, "KP4", "KP_4"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP5, GLFW_KEY_KP_5, "KP5", "KP_5"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP6, GLFW_KEY_KP_6, "KP6", "KP_6"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP7, GLFW_KEY_KP_7, "KP7", "KP_7"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP8, GLFW_KEY_KP_8, "KP8", "KP_8"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKP9, GLFW_KEY_KP_9, "KP9", "KP_9"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKPDecimal, GLFW_KEY_KP_DECIMAL, "KP.", "KP_DECIMAL"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKPDivide, GLFW_KEY_KP_DIVIDE, "KP/", "KP_DIVIDE"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKPMultiply, GLFW_KEY_KP_MULTIPLY, "KP*", "KP_MULTIPLY"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKPSubtract, GLFW_KEY_KP_SUBTRACT, "KP-", "KP_SUBTRACT"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKPAdd, GLFW_KEY_KP_ADD, "KP+", "KP_ADD"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKPEnter, GLFW_KEY_KP_ENTER, "KPENTER", "KP_ENTER"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonKPEqual, GLFW_KEY_KP_EQUAL, "KP=", "KP_EQUAL"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonLeftShift, GLFW_KEY_LEFT_SHIFT, "LSHIFT", "LEFT_SHIFT"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonRightShift, GLFW_KEY_RIGHT_SHIFT, "RSHIFT", "RIGHT_SHIFT"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonLeftAlt, GLFW_KEY_LEFT_ALT, "LALT", "LEFT_ALT"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonRightAlt, GLFW_KEY_RIGHT_ALT, "RALT", "RIGHT_ALT"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonLeftSuper, GLFW_KEY_LEFT_SUPER, "LSUPER", "LEFT_SUPER"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonRightSuper, GLFW_KEY_RIGHT_SUPER, "RSUPER", "RIGHT_SUPER"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonMenu, GLFW_KEY_MENU, "MENU", "MENU"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonSpace, GLFW_KEY_SPACE, "SPACE", "SPACE"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonApostrophe, GLFW_KEY_APOSTROPHE, "'", "APOSTROPHE"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonComma, GLFW_KEY_COMMA, ",", "COMMA"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonPeriod, GLFW_KEY_PERIOD, ".", "PERIOD"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonSlash, GLFW_KEY_SLASH, "/", "SLASH"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonSemicolon, GLFW_KEY_SEMICOLON, ";", "SEMICOLON"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonBackslash, GLFW_KEY_BACKSLASH, "\\", "BACKSLASH"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonLeftBracket, GLFW_KEY_LEFT_BRACKET, "[", "LEFT_BRACKET"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonRightBracket, GLFW_KEY_RIGHT_BRACKET, "]", "RIGHT_BRACKET"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonGraveAccent, GLFW_KEY_GRAVE_ACCENT, "~", "GRAVE"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonWorld1, GLFW_KEY_WORLD_1, "WORLD1", "WORLD_1"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonWorld2, GLFW_KEY_WORLD_2, "WORLD2", "WORLD_2"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonA, GLFW_KEY_A, "A", "A"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonB, GLFW_KEY_B, "B", "B"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonC, GLFW_KEY_C, "C", "C"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonD, GLFW_KEY_D, "D", "D"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonE, GLFW_KEY_E, "E", "E"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonF, GLFW_KEY_F, "F", "F"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonG, GLFW_KEY_G, "G", "G"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonH, GLFW_KEY_H, "H", "H"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonI, GLFW_KEY_I, "I", "I"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonJ, GLFW_KEY_J, "J", "J"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonK, GLFW_KEY_K, "K", "K"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonL, GLFW_KEY_L, "L", "L"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonM, GLFW_KEY_M, "M", "M"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonN, GLFW_KEY_N, "N", "N"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonO, GLFW_KEY_O, "O", "O"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonP, GLFW_KEY_P, "P", "P"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonQ, GLFW_KEY_Q, "Q", "Q"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonR, GLFW_KEY_R, "R", "R"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonS, GLFW_KEY_S, "S", "S"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonT, GLFW_KEY_T, "T", "T"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonU, GLFW_KEY_U, "U", "U"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonV, GLFW_KEY_V, "V", "V"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonW, GLFW_KEY_W, "W", "W"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonX, GLFW_KEY_X, "X", "X"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonY, GLFW_KEY_Y, "Y", "Y"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButtonZ, GLFW_KEY_Z, "Z", "Z"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton0, GLFW_KEY_0, "0", "NUM_0"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton1, GLFW_KEY_1, "1", "NUM_1"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton2, GLFW_KEY_2, "2", "NUM_2"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton3, GLFW_KEY_3, "3", "NUM_3"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton4, GLFW_KEY_4, "4", "NUM_4"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton5, GLFW_KEY_5, "5", "NUM_5"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton6, GLFW_KEY_6, "6", "NUM_6"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton7, GLFW_KEY_7, "7", "NUM_7"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton8, GLFW_KEY_8, "8", "NUM_8"),
    IR_KEY_MOUSE_BUTTON_INFO(kKeyButton9, GLFW_KEY_9, "9", "NUM_9"),
    IR_KEY_MOUSE_BUTTON_INFO(kMouseButtonNull, kNoGlfwCode, "?", nullptr),
    IR_KEY_MOUSE_BUTTON_INFO(kMouseButtonLeft, GLFW_MOUSE_BUTTON_LEFT, "MOUSE L", "MOUSE_LEFT"),
    IR_KEY_MOUSE_BUTTON_INFO(kMouseButtonRight, GLFW_MOUSE_BUTTON_RIGHT, "MOUSE R", "MOUSE_RIGHT"),
    IR_KEY_MOUSE_BUTTON_INFO(
        kMouseButtonMiddle, GLFW_MOUSE_BUTTON_MIDDLE, "MOUSE M", "MOUSE_MIDDLE"
    ),
}};
#undef IR_KEY_MOUSE_BUTTON_INFO

namespace detail {
constexpr bool keyMouseButtonInfoIsAligned() {
    for (std::size_t i = 0; i < kKeyMouseButtonInfo.size(); ++i) {
        if (static_cast<std::size_t>(kKeyMouseButtonInfo[i].button_) != i) {
            return false;
        }
    }
    return true;
}

constexpr bool keyMouseButtonGlfwCodesAreUnique() {
    if (kKeyMouseButtonInfo[static_cast<std::size_t>(kMouseButtonNull)].glfwCode_ != kNoGlfwCode) {
        return false;
    }
    for (std::size_t i = 0; i < kKeyMouseButtonInfo.size(); ++i) {
        if (kKeyMouseButtonInfo[i].glfwCode_ == kNoGlfwCode) {
            if (i != static_cast<std::size_t>(kMouseButtonNull)) {
                return false;
            }
            continue;
        }
        for (std::size_t j = i + 1; j < kKeyMouseButtonInfo.size(); ++j) {
            if (kKeyMouseButtonInfo[i].glfwCode_ == kKeyMouseButtonInfo[j].glfwCode_) {
                return false;
            }
        }
    }
    return true;
}

constexpr bool keyMouseButtonLabelsAreValid() {
    for (int i = kNullButton + 1; i < kMouseButtonNull; ++i) {
        const std::string_view label = kKeyMouseButtonInfo[static_cast<std::size_t>(i)].label_;
        if (label == "?") {
            return false;
        }
        for (const char character : label) {
            if ((character >= 'a' && character <= 'z') || character == ' ' || character == '\t' ||
                character == '\n' || character == '\r') {
                return false;
            }
        }
        for (int j = i + 1; j < kMouseButtonNull; ++j) {
            if (label == kKeyMouseButtonInfo[static_cast<std::size_t>(j)].label_) {
                return false;
            }
        }
    }
    for (int i = kMouseButtonNull + 1; i < kNumKeyMouseButtons; ++i) {
        if (kKeyMouseButtonInfo[static_cast<std::size_t>(i)].label_ == "?") {
            return false;
        }
    }
    return true;
}

constexpr bool keyMouseButtonLuaNamesAreValid() {
    for (std::size_t i = 0; i < kKeyMouseButtonInfo.size(); ++i) {
        const char *name = kKeyMouseButtonInfo[i].luaName_;
        const bool sentinel = i == static_cast<std::size_t>(kNullButton) ||
                              i == static_cast<std::size_t>(kMouseButtonNull);
        if (sentinel != (name == nullptr)) {
            return false;
        }
        if (name == nullptr) {
            continue;
        }
        for (std::size_t j = i + 1; j < kKeyMouseButtonInfo.size(); ++j) {
            const char *other = kKeyMouseButtonInfo[j].luaName_;
            if (other != nullptr && std::string_view(name) == other) {
                return false;
            }
        }
    }
    return true;
}
} // namespace detail

static_assert(
    kKeyMouseButtonInfo.size() == static_cast<std::size_t>(kNumKeyMouseButtons),
    "KeyMouseButtonInfo needs one row per KeyMouseButtons value"
);
static_assert(
    detail::keyMouseButtonInfoIsAligned(),
    "KeyMouseButtonInfo rows must stay in KeyMouseButtons order"
);
static_assert(
    detail::keyMouseButtonGlfwCodesAreUnique(),
    "KeyMouseButtonInfo GLFW codes must be unique except for the mouse-null sentinel"
);
static_assert(
    detail::keyMouseButtonLabelsAreValid(),
    "Key labels must be unique uppercase tokens without whitespace"
);
static_assert(
    detail::keyMouseButtonLuaNamesAreValid(),
    "KeyMouseButtonInfo Lua names must be present and unique except on sentinels"
);

constexpr KeyMouseButtons keyMouseButtonFromGlfw(int glfwCode) noexcept {
    for (const KeyMouseButtonInfo &info : kKeyMouseButtonInfo) {
        if (info.glfwCode_ == glfwCode) {
            return info.button_;
        }
    }
    return kNullButton;
}

constexpr std::string_view keyMouseButtonLabel(int button) noexcept {
    if (button < 0 || button >= kNumKeyMouseButtons) {
        return "?";
    }
    return kKeyMouseButtonInfo[static_cast<std::size_t>(button)].label_;
}

/// Gamepad button identifiers (Xbox-style layout).
/// Mapped from GLFW gamepad button codes via @ref kGLFWtoGamepadButtons.
/// Only gamepad 0 is polled; multi-gamepad support requires engine changes.
enum GamepadButtons {
    kGamepadButtonA,
    kGamepadButtonB,
    kGamepadButtonX,
    kGamepadButtonY,
    kGamepadButtonLeftBumper,
    kGamepadButtonRightBumper,
    kGamepadButtonBack,
    kGamepadButtonStart,
    kGamepadButtonGuide,
    kGamepadButtonLeftThumb,
    kGamepadButtonRightThumb,
    kGamepadButtonDPadUp,
    kGamepadButtonDPadRight,
    kGamepadButtonDPadDown,
    kGamepadButtonDPadLeft,

    kNumGamepadButtons
};

/// Gamepad analogue axis identifiers (left/right stick + triggers).
/// Mapped from GLFW gamepad axis codes via @ref kGLFWtoGamepadAxes.
enum GamepadAxes {
    kGamepadAxisLeftX,
    kGamepadAxisLeftY,
    kGamepadAxisRightX,
    kGamepadAxisRightY,
    kGamepadAxisLeftTrigger,
    kGamepadAxisRightTrigger,

    kNumGamepadAxes
};

/// Translates raw GLFW gamepad button indices to engine @ref GamepadButtons values.
const std::unordered_map<int, GamepadButtons> kGLFWtoGamepadButtons = {
    {GLFW_GAMEPAD_BUTTON_A, kGamepadButtonA},
    {GLFW_GAMEPAD_BUTTON_B, kGamepadButtonB},
    {GLFW_GAMEPAD_BUTTON_X, kGamepadButtonX},
    {GLFW_GAMEPAD_BUTTON_Y, kGamepadButtonY},
    {GLFW_GAMEPAD_BUTTON_LEFT_BUMPER, kGamepadButtonLeftBumper},
    {GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER, kGamepadButtonRightBumper},
    {GLFW_GAMEPAD_BUTTON_BACK, kGamepadButtonBack},
    {GLFW_GAMEPAD_BUTTON_START, kGamepadButtonStart},
    {GLFW_GAMEPAD_BUTTON_GUIDE, kGamepadButtonGuide},
    {GLFW_GAMEPAD_BUTTON_LEFT_THUMB, kGamepadButtonLeftThumb},
    {GLFW_GAMEPAD_BUTTON_RIGHT_THUMB, kGamepadButtonRightThumb},
    {GLFW_GAMEPAD_BUTTON_DPAD_UP, kGamepadButtonDPadUp},
    {GLFW_GAMEPAD_BUTTON_DPAD_RIGHT, kGamepadButtonDPadRight},
    {GLFW_GAMEPAD_BUTTON_DPAD_DOWN, kGamepadButtonDPadDown},
    {GLFW_GAMEPAD_BUTTON_DPAD_LEFT, kGamepadButtonDPadLeft}
};

/// Translates raw GLFW gamepad axis indices to engine @ref GamepadAxes values.
const std::unordered_map<int, GamepadAxes> kGLFWtoGamepadAxes = {
    {GLFW_GAMEPAD_AXIS_LEFT_X, kGamepadAxisLeftX},
    {GLFW_GAMEPAD_AXIS_LEFT_Y, kGamepadAxisLeftY},
    {GLFW_GAMEPAD_AXIS_RIGHT_X, kGamepadAxisRightX},
    {GLFW_GAMEPAD_AXIS_RIGHT_Y, kGamepadAxisRightY},
    {GLFW_GAMEPAD_AXIS_LEFT_TRIGGER, kGamepadAxisLeftTrigger},
    {GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER, kGamepadAxisRightTrigger}
};

} // namespace IRInput

#endif /* IR_INPUT_TYPES_H */
