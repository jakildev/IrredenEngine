#ifndef SETTINGS_MENU_STATE_H
#define SETTINGS_MENU_STATE_H

#include <irreden/render/components/component_settings_menu.hpp>
#include <irreden/render/overlay_state.hpp>

namespace IRPrefab::SettingsMenu {

using State = Overlay::State<IRComponents::C_SettingsMenuState,
                             &IRComponents::C_SettingsMenuState::open_>;

inline IRComponents::C_SettingsMenuState &state() {
    return State::state();
}

inline void ensureStateSingleton() {
    State::ensureStateSingleton();
}

inline void setOpen(bool open) {
    State::set(open);
}

inline bool isOpen() {
    return State::get();
}

} // namespace IRPrefab::SettingsMenu

#endif /* SETTINGS_MENU_STATE_H */
