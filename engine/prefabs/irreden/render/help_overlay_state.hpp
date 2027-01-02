#ifndef HELP_OVERLAY_STATE_H
#define HELP_OVERLAY_STATE_H

#include <irreden/render/components/component_help_overlay.hpp>
#include <irreden/render/overlay_state.hpp>

#include <utility>
#include <vector>

// Accessors for the help overlay's visibility singleton, split from the
// component the same way `widget_theme.hpp` splits from
// `components/component_widget_theme.hpp` — `components/` stays POD-only.
// This is a third header rather than the accessors living in the adoption
// surface (`help_overlay.hpp`) because that direction cycles:
// `help_overlay.hpp` includes `systems/system_help_overlay.hpp`, whose
// `create()` calls `ensureStateSingleton()`. Both the system and the
// adoption surface include this header instead.
namespace IRPrefab::HelpOverlay {

using State =
    Overlay::State<IRComponents::C_HelpOverlayState, &IRComponents::C_HelpOverlayState::visible_>;

inline IRComponents::C_HelpOverlayState &state() {
    return State::state();
}

inline void ensureStateSingleton() {
    State::ensureStateSingleton();
}

// Flip / query helpers so callers (the toggle command, a creation that wants
// the overlay open at startup, a GUI test predicate) never spell the
// singleton lookup themselves.
inline void setVisible(bool visible) {
    State::set(visible);
}

inline bool isVisible() {
    return State::get();
}

// The rows the overlay lists after the standard ones in its Mouse section.
// They are text only: whoever reads the gesture publishes its row, and no row
// repeats a camera drag binding, which the overlay already lists.
inline void setMouseRows(std::vector<IRComponents::HelpOverlayRow> rows) {
    auto &overlay = state();
    overlay.mouseRows_ = std::move(rows);
    ++overlay.mouseRowsRevision_;
}

} // namespace IRPrefab::HelpOverlay

#endif /* HELP_OVERLAY_STATE_H */
