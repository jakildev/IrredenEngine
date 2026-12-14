// FrameDataGuiCanvasToScreen, shared by v_gui_canvas_to_screen.glsl
// and f_gui_canvas_to_screen.glsl.
layout (std140, binding = 2) uniform FrameDataGuiCanvasToScreen {
    mat4 mpMatrix;
    // Screen pixels covered by one canvas texel on each axis.
    vec2 texelScreenPx;
    // TrixelSampleLayout of the canvas: 1 displays lattice triangles, anything
    // else the rectangular texels of a full-resolution GUI canvas.
    int sampleLayout;
    int _pad;
};
