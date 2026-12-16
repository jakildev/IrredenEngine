#ifndef IRREDEN_COMPONENT_WINDOW_SIZED_GUI_H
#define IRREDEN_COMPONENT_WINDOW_SIZED_GUI_H

namespace IRComponents {

// Attach to the GUI canvas before the first frame of a desktop tool.
// The framebuffer and GUI follow physical window pixels. World canvases
// retain their authored size. Hide the world composite for tools that
// show scene objects exclusively through secondary viewports.
struct C_WindowSizedGui {
    bool viewportOnly_ = false;
};

} // namespace IRComponents

#endif
