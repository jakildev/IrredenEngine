#ifndef COMMAND_H
#define COMMAND_H

#include <irreden/ir_input.hpp>

#include <irreden/command/ir_command_types.hpp>

namespace IRCommand {

template <CommandTypes CommandType> class CommandStruct;

template <> class CommandStruct<COMMAND_BUTTON> {
  public:
    template <typename Function>
    CommandStruct(
        IRInput::InputTypes type,
        IRInput::ButtonStatuses triggerStatus,
        int button,
        Function func,
        IRInput::KeyModifierMask requiredModifiers = IRInput::kModifierNone,
        IRInput::KeyModifierMask blockedModifiers = IRInput::kModifierNone
    )
        : m_type(type)
        , m_button{button}
        , m_triggerStatus{triggerStatus}
        , m_requiredModifiers{requiredModifiers}
        , m_blockedModifiers{blockedModifiers}
        , m_func([func]() { func(); }) {}

    void execute() const {
        m_func();
    }

    const IRInput::InputTypes getType() const {
        return m_type;
    }

    const int getButton() const {
        return m_button;
    }

    const IRInput::ButtonStatuses getTriggerStatus() const {
        return m_triggerStatus;
    }

    const IRInput::KeyModifierMask getRequiredModifiers() const {
        return m_requiredModifiers;
    }

    const IRInput::KeyModifierMask getBlockedModifiers() const {
        return m_blockedModifiers;
    }

    /// An inactive row never dispatches and is invisible to every query; it
    /// keeps its slot so outstanding `CommandId`s stay valid.
    bool isActive() const {
        return m_active;
    }

    /// A latch-release row fires on its button's release whatever the held
    /// modifiers, capture or specificity say, and never joins a bare group:
    /// its body decides whether a hold is live. Action holds use it so a
    /// chord whose modifier comes up first still ends the hold.
    bool isLatchRelease() const {
        return m_latchRelease;
    }

    void rebind(
        int button,
        IRInput::KeyModifierMask requiredModifiers,
        IRInput::KeyModifierMask blockedModifiers
    ) {
        m_button = button;
        m_requiredModifiers = requiredModifiers;
        m_blockedModifiers = blockedModifiers;
    }

    void setActive(bool active) {
        m_active = active;
    }

    void setLatchRelease(bool latchRelease) {
        m_latchRelease = latchRelease;
    }

    /// True for a row the action registry owns. Such a row dispatches like any
    /// other; only the action conflict check tells it apart from a plain one.
    bool isActionRow() const {
        return m_actionRow;
    }

    void setActionRow(bool actionRow) {
        m_actionRow = actionRow;
    }

  private:
    IRInput::InputTypes m_type;
    IRInput::ButtonStatuses m_triggerStatus;
    int m_button;
    IRInput::KeyModifierMask m_requiredModifiers;
    IRInput::KeyModifierMask m_blockedModifiers;
    bool m_active = true;
    bool m_latchRelease = false;
    bool m_actionRow = false;
    std::function<void()> m_func;
};

} // namespace IRCommand

#endif /* COMMAND_H */
