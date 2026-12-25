#pragma once

namespace IRRender {

// The startup image uses the same layer tree as the first drawable. Sizes
// are in backing pixels. Cocoa retains its own copy of the RGBA8 pixels.
void showMetalLoadingScreen(
    void *glfwWindow,
    const unsigned char *pixels,
    int width,
    int height,
    int displayWidth,
    int displayHeight
);
// Removes the startup image once this drawable reaches the display. Returns
// false when no image remains, so the caller can stop registering drawables.
// Call it for every drawable until then: a drawable can be discarded, or, on
// a cold shader compile, never report its presentation at all.
bool dismissMetalLoadingScreenOnPresent(void *drawable);

// Configures the CAMetalLayer attached to the GLFW window's NSView,
// and returns the layer as an opaque pointer (bridges to CA::MetalLayer*).
// glfwWindow: raw GLFWwindow*
// mtlDevice:  MTL::Device* cast to void*
void *createMetalLayerForWindow(void *glfwWindow, void *mtlDevice);

// Makes drawable presentation participate in the active Core Animation
// transaction. Live-resize frames enable it only for their own frame.
void setMetalPresentsWithTransaction(void *layerPtr, bool enabled);

} // namespace IRRender
