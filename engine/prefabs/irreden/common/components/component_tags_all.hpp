#ifndef COMPONENT_TAGS_ALL_H
#define COMPONENT_TAGS_ALL_H

// DEPRECATED — use <irreden/render/components/component_gui_canvas.hpp> instead.
#include <irreden/render/components/component_gui_canvas.hpp>
// Remove once the module-layering forwarding window closes.

namespace IRComponents {

struct C_ChunkVisibleThisFrame {};
struct C_GuiElement {};
struct C_MidiIn {};
struct C_MidiOut {};
struct C_HasGravity {};
// struct C_MainCanvas{};
// struct C_BackgroundCanvas{};
// struct C_IsGamepad{};

} // namespace IRComponents

#endif /* COMPONENT_TAGS_ALL_H */
