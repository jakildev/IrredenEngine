#ifndef IR_LAUNCHER_HELP_CHECKS_HPP
#define IR_LAUNCHER_HELP_CHECKS_HPP

// What the option_help session asserts about the launcher's help text. Every
// reading comes from the live widgets, never from a copy of the script's text.

#include "session_targets.hpp"

#include <irreden/ir_command.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/command/action_registry.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widgets.hpp>

#include <string>
#include <string_view>

namespace IRLauncher {

enum class HelpFact {
    FACT_SHOWN,    ///< the status line is whole, fits, and holds `text_`
    NO_LINE,       ///< the status and error lines are both empty
    STATUS_BACK,   ///< the target's own status starts with `text_`
    ERROR_SHOWN,   ///< the error line starts with `text_` and replaces the status
    HEADER_BARE,   ///< the header holds the product name and no other label
    KEY_ON_BUTTON, ///< button `widget_` shows the key of command `text_` if it fits
    KEY_ON_LABEL,  ///< label `widget_` shows the key of command `text_` if it fits
    KEY_IS,        ///< command `text_` is bound to key `widget_` alone
};

/// The running session's script, which knows the marked widgets.
const SessionScript &sessionScript();

struct HelpCheck {
    HelpFact fact_;
    const char *text_ = "";
    const char *widget_ = "";
};

/// The key of the first command registered as @p name, as the widgets show it.
inline std::string shortcutLabel(std::string_view name) {
    for (const auto &row : IRCommand::getCommandManager().getCommandRegistrations()) {
        if (row.name == name) {
            return IRCommand::modifierString(row.requiredModifiers) +
                   IRCommand::keyButtonToString(row.button);
        }
    }
    return {};
}

/// Moves the launcher's Build and Filter commands to keys no script names.
/// The adopted rows keep their bodies, and the registry publishes the new keys
/// to dispatch and to `getCommandRegistrations()` alike.
inline void rebindLauncherKeys() {
    auto &actions = IRCommand::actions();
    actions.adoptNamedCommands("launcher");
    const auto move =
        [&](const char *id, IRInput::KeyMouseButtons from, IRInput::KeyMouseButtons to) {
            const bool moved = actions.replaceChord(id, {from}, {to}).ok();
            IR_ASSERT(moved, "option_help: a launcher command kept its key");
        };
    move("launcher.build", IRInput::kKeyButtonB, IRInput::kKeyButtonN);
    move("launcher.filter", IRInput::kKeyButtonSlash, IRInput::kKeyButtonK);
}

namespace detail {

inline std::string labelText(const SessionScript &script, const char *name) {
    const auto id = script.widget(name);
    return id ? IREntity::getComponent<IRComponents::C_WidgetLabel>(*id).text_
              : "<no " + std::string(name) + ">";
}

inline int captionWidth(
    const std::string &text, IRRender::TextSize size, const IRComponents::WidgetFont &font
) {
    const auto themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    return IRPrefab::Text::measure(
               text,
               IRPrefab::Widget::detail::widgetTextSpec(themeText, size, font)
    )
        .size_.x;
}

inline bool headerBare(const SessionScript &script, std::string &actual) {
    const auto tree = script.widget("treePanel");
    if (!tree) {
        actual = "no catalog panel";
        return false;
    }
    const int headerEnd = IREntity::getComponent<IRComponents::C_GuiPosition>(*tree).pos_.y;
    bool named = false;
    bool bare = true;
    IREntity::forEachComponent<IRComponents::C_WidgetLabel>(
        [&](IREntity::EntityId id, const IRComponents::C_WidgetLabel &label) {
            if (label.text_.empty() || !IRPrefab::Widget::isVisible(id) ||
                IREntity::getComponent<IRComponents::C_GuiPosition>(id).pos_.y >= headerEnd) {
                return;
            }
            actual += (actual.empty() ? "" : "|") + label.text_;
            named = named || label.text_ == "Irreden";
            bare = bare && (label.text_ == "Irreden" || label.text_ == "Launcher");
        }
    );
    return named && bare;
}

} // namespace detail

inline bool helpHolds(const void *context, std::string &actual) {
    const auto &check = *static_cast<const HelpCheck *>(context);
    const auto &script = sessionScript();
    const std::string wanted = check.text_;
    actual.clear();
    switch (check.fact_) {
    case HelpFact::FACT_SHOWN: {
        const auto label = script.widget("launchStatus");
        const auto panel = script.widget("detailsPanel");
        if (!label || !panel) {
            actual = "no status line";
            return false;
        }
        const auto &status = IREntity::getComponent<IRComponents::C_WidgetLabel>(*label);
        const int width = detail::captionWidth(status.text_, status.textSize_, status.font_);
        const int left = IREntity::getComponent<IRComponents::C_GuiPosition>(*label).pos_.x;
        const int end = IREntity::getComponent<IRComponents::C_GuiPosition>(*panel).pos_.x +
                        IREntity::getComponent<IRComponents::C_Widget>(*panel).size_.x;
        actual =
            status.text_ + " [" + std::to_string(left + width) + " of " + std::to_string(end) + "]";
        return status.text_.find(wanted) != std::string::npos &&
               status.text_.find("...") == std::string::npos && left + width <= end;
    }
    case HelpFact::NO_LINE:
        actual =
            detail::labelText(script, "launchStatus") + detail::labelText(script, "launchError");
        return actual.empty();
    case HelpFact::STATUS_BACK:
        actual = detail::labelText(script, "launchStatus");
        return actual.starts_with(wanted);
    case HelpFact::ERROR_SHOWN:
        actual = detail::labelText(script, "launchError");
        return actual.starts_with(wanted) && detail::labelText(script, "launchStatus").empty();
    case HelpFact::HEADER_BARE:
        return detail::headerBare(script, actual);
    case HelpFact::KEY_ON_BUTTON: {
        const auto id = script.widget(check.widget_);
        const std::string key = shortcutLabel(wanted);
        if (!id || key.empty()) {
            actual = "no such button or key";
            return false;
        }
        const auto &button = IREntity::getComponent<IRComponents::C_WidgetButton>(*id);
        const int width = IREntity::getComponent<IRComponents::C_Widget>(*id).size_.x;
        const std::string both = wanted + " (" + key + ")";
        const bool fits = detail::captionWidth(both, button.textSize_, button.font_) + 4 <= width;
        actual = button.label_ + (fits ? " [fits]" : " [too narrow for a key]");
        return button.label_ == (fits ? both : wanted);
    }
    case HelpFact::KEY_ON_LABEL: {
        const auto id = script.widget(check.widget_);
        const auto field = script.widget("filter");
        const std::string key = shortcutLabel(wanted);
        if (!id || !field || key.empty()) {
            actual = "no such label or key";
            return false;
        }
        const auto &label = IREntity::getComponent<IRComponents::C_WidgetLabel>(*id);
        const int room = IREntity::getComponent<IRComponents::C_GuiPosition>(*field).pos_.x -
                         IREntity::getComponent<IRComponents::C_GuiPosition>(*id).pos_.x;
        const bool fits = detail::captionWidth(key, label.textSize_, label.font_) + 2 <= room;
        actual = "'" + label.text_ + (fits ? "' [fits]" : "' [too narrow for a key]");
        return label.text_ == (fits ? key : "");
    }
    case HelpFact::KEY_IS:
        actual = shortcutLabel(wanted);
        return actual == check.widget_;
    }
    return false;
}

} // namespace IRLauncher

#endif /* IR_LAUNCHER_HELP_CHECKS_HPP */
