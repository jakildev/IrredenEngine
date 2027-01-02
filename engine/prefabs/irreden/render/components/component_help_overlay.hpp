#ifndef COMPONENT_HELP_OVERLAY_H
#define COMPONENT_HELP_OVERLAY_H

#include <cstdint>
#include <string>
#include <vector>

namespace IRComponents {

// A pointer gesture that a creation reads itself and no command or camera
// drag binding describes: the gesture, then what it does.
struct HelpOverlayRow {
    std::string binding_;
    std::string body_;
};

// Singleton row holding the help overlay's visibility and the creation's own
// rows for its Mouse section, read via
// `IRPrefab::HelpOverlay::` (`help_overlay_state.hpp`). World-scoped
// mutable state lives on a singleton component rather than a header global
// or a RenderManager field — see `.claude/rules/cpp-globals.md` and
// `engine/prefabs/irreden/render/CLAUDE.md` §"Exposing system public API".
//
// `Command<TOGGLE_HELP_OVERLAY>` flips it — a plain value mutation, safe
// from a command callback firing mid input-system tick. `System<HELP_OVERLAY>`
// reads it once per frame in `beginTick` and early-returns everywhere when
// hidden, so a creation that never opens the overlay pays nothing.
struct C_HelpOverlayState {
    bool visible_ = false;
    std::vector<HelpOverlayRow> mouseRows_;
    /// Raised by every change of `mouseRows_`; the overlay rebuilds on it.
    std::uint32_t mouseRowsRevision_ = 0;
};

} // namespace IRComponents

#endif /* COMPONENT_HELP_OVERLAY_H */
