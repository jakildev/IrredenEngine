#ifndef COMPONENT_SETTINGS_MENU_H
#define COMPONENT_SETTINGS_MENU_H

namespace IRComponents {

// Singleton row holding whether the settings menu is open. Same
// world-scoped-state pattern as `C_HelpOverlayState`: a singleton component
// rather than a header global or a RenderManager field, per
// `.claude/rules/cpp-globals.md` and
// `engine/prefabs/irreden/render/CLAUDE.md` §"Exposing system public API".
//
// `Command<TOGGLE_SETTINGS_MENU>` flips it — a plain value mutation, safe from
// a command callback firing mid input-system tick. `System<SETTINGS_MENU>`
// reads it once per frame and spawns/destroys the menu's widget entities on
// the edges, so a creation that never opens the menu owns no widgets and pays
// one bool read per frame.
struct C_SettingsMenuState {
    bool open_ = false;
};

} // namespace IRComponents

#endif /* COMPONENT_SETTINGS_MENU_H */
