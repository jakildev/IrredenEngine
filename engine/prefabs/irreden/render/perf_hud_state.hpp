#ifndef PERF_HUD_STATE_H
#define PERF_HUD_STATE_H

#include <irreden/render/components/component_perf_hud.hpp>
#include <irreden/render/overlay_state.hpp>

// Accessors for the perf HUD's state singleton, split from the component the
// same way `help_overlay_state.hpp` splits from
// `components/component_help_overlay.hpp` — `components/` stays POD-only, and
// the adoption surface (`perf_hud.hpp`) includes the system whose `create()`
// calls `ensureStateSingleton()`, so the accessors cannot live there without
// an include cycle.
namespace IRPrefab::PerfHud {

using State = Overlay::State<IRComponents::C_PerfHudState,
                             &IRComponents::C_PerfHudState::visible_>;

inline IRComponents::C_PerfHudState &state() {
    return State::state();
}

inline void ensureStateSingleton() {
    State::ensureStateSingleton();
}

inline void setVisible(bool visible) {
    State::set(visible);
}

inline bool isVisible() {
    return State::get();
}

// Anchor corner. Setup-time: the system reads it once per frame, so a change
// lands on the next RENDER tick.
inline void setCorner(IRComponents::PerfHudCorner corner) {
    state().corner_ = corner;
}

inline IRComponents::PerfHudCorner corner() {
    return state().corner_;
}

} // namespace IRPrefab::PerfHud

#endif /* PERF_HUD_STATE_H */
