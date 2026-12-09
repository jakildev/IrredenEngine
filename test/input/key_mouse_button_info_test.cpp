#include <gtest/gtest.h>

#include <irreden/ir_command.hpp>
#include <irreden/ir_input.hpp>

#include <array>
#include <string_view>

namespace {

struct LegacyLabel {
    IRInput::KeyMouseButtons button_;
    std::string_view label_;
};

constexpr auto kLegacyLabels = std::to_array<LegacyLabel>({
    {IRInput::kKeyButtonA, "A"},
    {IRInput::kKeyButtonB, "B"},
    {IRInput::kKeyButtonC, "C"},
    {IRInput::kKeyButtonD, "D"},
    {IRInput::kKeyButtonE, "E"},
    {IRInput::kKeyButtonF, "F"},
    {IRInput::kKeyButtonG, "G"},
    {IRInput::kKeyButtonH, "H"},
    {IRInput::kKeyButtonI, "I"},
    {IRInput::kKeyButtonJ, "J"},
    {IRInput::kKeyButtonK, "K"},
    {IRInput::kKeyButtonL, "L"},
    {IRInput::kKeyButtonM, "M"},
    {IRInput::kKeyButtonN, "N"},
    {IRInput::kKeyButtonO, "O"},
    {IRInput::kKeyButtonP, "P"},
    {IRInput::kKeyButtonQ, "Q"},
    {IRInput::kKeyButtonR, "R"},
    {IRInput::kKeyButtonS, "S"},
    {IRInput::kKeyButtonT, "T"},
    {IRInput::kKeyButtonU, "U"},
    {IRInput::kKeyButtonV, "V"},
    {IRInput::kKeyButtonW, "W"},
    {IRInput::kKeyButtonX, "X"},
    {IRInput::kKeyButtonY, "Y"},
    {IRInput::kKeyButtonZ, "Z"},
    {IRInput::kKeyButton0, "0"},
    {IRInput::kKeyButton1, "1"},
    {IRInput::kKeyButton2, "2"},
    {IRInput::kKeyButton3, "3"},
    {IRInput::kKeyButton4, "4"},
    {IRInput::kKeyButton5, "5"},
    {IRInput::kKeyButton6, "6"},
    {IRInput::kKeyButton7, "7"},
    {IRInput::kKeyButton8, "8"},
    {IRInput::kKeyButton9, "9"},
    {IRInput::kKeyButtonF1, "F1"},
    {IRInput::kKeyButtonF2, "F2"},
    {IRInput::kKeyButtonF3, "F3"},
    {IRInput::kKeyButtonF4, "F4"},
    {IRInput::kKeyButtonF5, "F5"},
    {IRInput::kKeyButtonF6, "F6"},
    {IRInput::kKeyButtonF7, "F7"},
    {IRInput::kKeyButtonF8, "F8"},
    {IRInput::kKeyButtonF9, "F9"},
    {IRInput::kKeyButtonF10, "F10"},
    {IRInput::kKeyButtonF11, "F11"},
    {IRInput::kKeyButtonF12, "F12"},
    {IRInput::kKeyButtonSpace, "SPACE"},
    {IRInput::kKeyButtonEnter, "ENTER"},
    {IRInput::kKeyButtonTab, "TAB"},
    {IRInput::kKeyButtonEscape, "ESC"},
    {IRInput::kKeyButtonBackspace, "BACKSPACE"},
    {IRInput::kKeyButtonMinus, "-"},
    {IRInput::kKeyButtonEqual, "="},
    {IRInput::kKeyButtonGraveAccent, "~"},
    {IRInput::kKeyButtonLeftShift, "LSHIFT"},
    {IRInput::kKeyButtonRightShift, "RSHIFT"},
    {IRInput::kKeyButtonLeftControl, "LCTRL"},
    {IRInput::kKeyButtonRightControl, "RCTRL"},
    {IRInput::kKeyButtonLeftAlt, "LALT"},
    {IRInput::kKeyButtonRightAlt, "RALT"},
    {IRInput::kKeyButtonUp, "UP"},
    {IRInput::kKeyButtonDown, "DOWN"},
    {IRInput::kKeyButtonLeft, "LEFT"},
    {IRInput::kKeyButtonRight, "RIGHT"},
    {IRInput::kKeyButtonComma, ","},
    {IRInput::kKeyButtonPeriod, "."},
    {IRInput::kKeyButtonSlash, "/"},
    {IRInput::kKeyButtonSemicolon, ";"},
    {IRInput::kKeyButtonApostrophe, "'"},
    {IRInput::kKeyButtonLeftBracket, "["},
    {IRInput::kKeyButtonRightBracket, "]"},
    {IRInput::kKeyButtonBackslash, "\\"},
    {IRInput::kKeyButtonDelete, "DEL"},
    {IRInput::kKeyButtonInsert, "INS"},
    {IRInput::kKeyButtonHome, "HOME"},
    {IRInput::kKeyButtonEnd, "END"},
    {IRInput::kKeyButtonPageUp, "PGUP"},
    {IRInput::kKeyButtonPageDown, "PGDN"},
    {IRInput::kKeyButtonKPAdd, "KP+"},
    {IRInput::kKeyButtonKPSubtract, "KP-"},
    {IRInput::kKeyButtonKPMultiply, "KP*"},
    {IRInput::kKeyButtonKPDivide, "KP/"},
    {IRInput::kKeyButtonKPEnter, "KPENTER"},
    {IRInput::kMouseButtonLeft, "MOUSE L"},
    {IRInput::kMouseButtonRight, "MOUSE R"},
    {IRInput::kMouseButtonMiddle, "MOUSE M"},
});
static_assert(kLegacyLabels.size() == 88);

TEST(KeyMouseButtonInfoTest, ExistingLabelsStayByteIdentical) {
    for (const LegacyLabel &entry : kLegacyLabels) {
        EXPECT_EQ(IRCommand::keyButtonToString(entry.button_), entry.label_);
    }
}

TEST(KeyMouseButtonInfoTest, GlfwLookupIsTotal) {
    EXPECT_EQ(IRInput::keyMouseButtonFromGlfw(GLFW_MOUSE_BUTTON_4), IRInput::kNullButton);
    EXPECT_EQ(IRInput::keyMouseButtonFromGlfw(GLFW_KEY_A), IRInput::kKeyButtonA);
    EXPECT_EQ(IRInput::keyMouseButtonFromGlfw(GLFW_MOUSE_BUTTON_LEFT), IRInput::kMouseButtonLeft);
}

TEST(KeyMouseButtonInfoTest, NewlyLabeledKeysAreAssignable) {
    EXPECT_TRUE(IRCommand::isAssignableChord({IRInput::kKeyButtonKP5, 0}));
    EXPECT_TRUE(IRCommand::isAssignableChord({IRInput::kKeyButtonCapsLock, 0}));
}

TEST(KeyMouseButtonInfoTest, EveryAssignableKeyRoundTripsForEveryModifierMask) {
    for (int key = IRInput::kNullButton + 1; key < IRInput::kMouseButtonNull; ++key) {
        const auto button = static_cast<IRInput::KeyMouseButtons>(key);
        if (!IRCommand::isAssignableChord({button, IRInput::kModifierNone})) {
            continue;
        }
        for (IRInput::KeyModifierMask modifiers = 0; modifiers < 8; ++modifiers) {
            const IRCommand::KeyChord chord{button, modifiers};
            EXPECT_EQ(IRCommand::parseChordToken(IRCommand::chordToken(chord)), chord)
                << "button=" << key << " modifiers=" << static_cast<int>(modifiers);
        }
    }
}

} // namespace
