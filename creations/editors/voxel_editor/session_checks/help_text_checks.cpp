#include "session_checks.hpp"

#include "../help_text_workflow.hpp"
#include "../panels/panels.hpp"
#include "session_check_binding.hpp"

#include <irreden/ir_command.hpp>
#include <irreden/ir_platform.hpp>

#include <irreden/command/action_registry.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/widget_actions.hpp>
#include <irreden/render/widgets.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

namespace {

// The visible control whose help line opens with "<name>:", or the one bound
// to the action.
IREntity::EntityId findHelpControl(const Session::HelpControl &control) {
    if (control.actionId_ != nullptr)
        return IRPrefab::Widget::actionWidget(control.actionId_);
    const std::string opening = std::string(control.name_) + ":";
    IREntity::EntityId found = IREntity::kNullEntity;
    IREntity::forEachComponent<C_HoverHelp>([&](IREntity::EntityId id, const C_HoverHelp &help) {
        if (IRPrefab::HoverHelp::text(help.textId_).starts_with(opening) &&
            IRPrefab::Widget::isVisible(id))
            found = id;
    });
    return found;
}

// Whether the strip is drawn and shows its whole line, unshortened.
bool stripShowsAll(std::string &actual) {
    const auto strip = IRPrefab::HoverHelp::stripRect();
    const auto text = IRPrefab::HoverHelp::currentText();
    const auto spec = IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    const int width = IRPrefab::Text::measure(text, spec).size_.x;
    const int room = strip.z - 2 * IRSystem::kHoverHelpTextInsetPx;
    actual = std::string(text) + " [" + std::to_string(width) + " of " + std::to_string(room) + "]";
    return strip.z > 0 && width <= room;
}

bool oneSentence(std::string_view text) {
    return text.ends_with('.') && text.find(". ") == std::string_view::npos;
}

// Whether @p text holds a word that names a key or a pointer gesture.
bool namesAnInput(std::string_view text) {
    constexpr std::array<std::string_view, 20> kInputs{
        "alt",  "option", "shift", "ctrl", "control", "cmd",   "fn",     "space", "enter", "escape",
        "home", "f1",     "swipe", "drag", "pinch",   "click", "scroll", "hold",  "press", "key"
    };
    std::string word;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const unsigned char letter = i < text.size() ? static_cast<unsigned char>(text[i]) : ' ';
        if (std::isalnum(letter) != 0) {
            word += static_cast<char>(std::tolower(letter));
            continue;
        }
        if (std::find(kInputs.begin(), kInputs.end(), word) != kInputs.end() ||
            (word.size() == 1 && word != "a"))
            return true;
        word.clear();
    }
    return text.find('=') != std::string_view::npos;
}

// Whether the F1 panel holds the row exactly once, its body in the column.
bool overlayListsOnce(const std::string &text, std::string binding, std::string_view body) {
    binding.resize(static_cast<std::size_t>(IRSystem::kHelpOverlayBindingColumnChars), ' ');
    const std::string row = binding + std::string(body);
    const auto at = text.find(row);
    return at != std::string::npos && text.find(row, at + 1) == std::string::npos;
}

bool overlayLists(
    std::span<const std::pair<const char *, const char *>> rows, std::string &actual
) {
    const std::string text = IRPrefab::HelpOverlay::builtText();
    bool ok =
        IRPrefab::HelpOverlay::isVisible() && IRPrefab::HelpOverlay::lastGlyphCommandCount() > 0;
    for (const auto &[binding, body] : rows) {
        if (overlayListsOnce(text, binding, body))
            continue;
        actual += (actual.empty() ? "missing or repeated: " : ", ") + std::string(binding);
        ok = false;
    }
    if (actual.empty())
        actual = std::to_string(rows.size()) + " rows";
    return ok;
}

} // namespace

void prepareHelpText(EditorState &editor, int shotIndex) {
    if (editor.sessionAssertShotIndex_ == shotIndex)
        return;
    IRPrefab::HoverHelp::showStrip(true);
    if (shotIndex != Session::kHelpTextRebindShot)
        return;
    const bool moved = IRCommand::actions()
                           .replaceChord(
                               "editor.clear_loft",
                               {Session::kClearLoftKey},
                               {Session::kMovedClearLoftKey}
                           )
                           .ok();
    IR_ASSERT(moved, "help_text: Clear Loft kept its key");
}

vec2 resolveHelpControlAim(vec2 point) {
    if (point.x != -2.0f)
        return point;
    const auto &control = Session::kHelpControls.at(static_cast<std::size_t>(point.y));
    const auto widget = findHelpControl(control);
    if (widget == IREntity::kNullEntity)
        return vec2(0.0f);
    const auto pos = IREntity::getComponent<C_GuiPosition>(widget).pos_;
    const auto size = IREntity::getComponent<C_Widget>(widget).size_;
    return vec2(pos) + (control.panel_ ? vec2(30, 6) : vec2(size) * 0.5f);
}

namespace Session {

bool evaluateHelpTextCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<HelpTextCheck>(context);
    const auto &loft = editor.loftTool_;
    const auto painted = std::count(loft.maskXZ_.begin(), loft.maskXZ_.end(), true) +
                         std::count(loft.maskYZ_.begin(), loft.maskYZ_.end(), true);
    switch (check.kind_) {
    case HelpTextKind::GUIDE: {
        const auto index = static_cast<std::size_t>(check.index_);
        const std::string_view guide = kWorkspaceGuides[index];
        const bool whole = stripShowsAll(actual);
        return whole && static_cast<int>(editor.workspace_) == check.index_ &&
               IRPrefab::HoverHelp::currentText().ends_with(guide) &&
               guide.starts_with(std::string(kWorkspaceLabels[index]) + ": ") &&
               oneSentence(guide) && !namesAnInput(guide);
    }
    case HelpTextKind::GESTURE_ROWS: {
        std::vector<std::pair<const char *, const char *>> rows{
            {"RIGHT DRAG", "ORBIT CAMERA"},
            {"SCROLL WHEEL", "ZOOM CAMERA"},
            {"SPACE+LEFT DRAG", "PAN CAMERA"},
            {"ALT+LEFT DRAG", "ORBIT CAMERA"},
            {"ALT+SHIFT+DRAG", "ROLL CAMERA"},
            {"SHIFT+DRAG", "LOFT MASK: MIRROR THE CELLS"},
            {"SHIFT+DRAG", "LINE TOOL: DRAW VERTICALLY"},
            {"HOLD ALT", "SHOW SHORTCUT KEYS"},
            {"HOME", "RESET CAMERA"},
        };
        if constexpr (IRPlatform::kIsMacOS) {
            rows.insert(
                rows.end(),
                {{"SWIPE", "ORBIT CAMERA"},
                 {"SHIFT+SWIPE", "PAN CAMERA"},
                 {"PINCH", "ZOOM CAMERA"},
                 {"CMD+0", "RESET CAMERA"}}
            );
        }
        return overlayLists(rows, actual);
    }
    case HelpTextKind::LOFT_CAPTION:
        actual = std::string(loft.caption_);
        return loft.active_ && !loft.caption_.empty() && !namesAnInput(loft.caption_);
    case HelpTextKind::MASK_PAINTED:
        actual = std::to_string(painted) + " cells";
        return loft.active_ && painted > 0;
    case HelpTextKind::MASK_CLEARED:
        actual = std::to_string(painted) + " cells";
        return loft.active_ && painted == 0;
    case HelpTextKind::LOFT_ROWS: {
        const std::string moved = IRCommand::keyButtonToString(kMovedClearLoftKey);
        const std::array<std::pair<const char *, const char *>, 3> rows{{
            {moved.c_str(), "CLEAR LOFT"},
            {"F", "LOFT MODE"},
            {"ENTER", "STAMP LOFT"},
        }};
        return overlayLists(rows, actual);
    }
    case HelpTextKind::CONTROL_HOVER: {
        const HelpControl &control = kHelpControls[static_cast<std::size_t>(check.index_)];
        const auto widget = findHelpControl(control);
        const auto text = IRPrefab::HoverHelp::currentText();
        const bool whole = stripShowsAll(actual);
        return whole && widget != IREntity::kNullEntity &&
               IRPrefab::HoverHelp::currentSource() == widget && oneSentence(text) &&
               text.starts_with(control.name_);
    }
    }
    return false;
}

} // namespace Session

} // namespace IRVoxelEditor
