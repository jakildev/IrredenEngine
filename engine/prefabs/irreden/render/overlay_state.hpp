#ifndef OVERLAY_STATE_H
#define OVERLAY_STATE_H

#include <irreden/ir_command.hpp>
#include <irreden/ir_entity.hpp>

namespace IRPrefab::Overlay {

template <typename StateT, bool StateT::*Flag> struct State {
    static StateT &state() {
        return IREntity::singleton<StateT>();
    }

    static void ensureStateSingleton() {
        state();
    }

    static void set(bool value) {
        state().*Flag = value;
    }

    static void toggle() {
        auto &stateValue = state();
        stateValue.*Flag = !(stateValue.*Flag);
    }

    static bool get() {
        return state().*Flag;
    }
};

template <IRCommand::CommandNames CommandName>
IRCommand::CommandId registerToggleCommand(int button) {
    return IRCommand::createCommand<CommandName>(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        button
    );
}

} // namespace IRPrefab::Overlay

#endif /* OVERLAY_STATE_H */
