#version 450 core


// Screen-resolution composite of the GUI canvas. Each texel displays as the
// lattice triangle localTrixelFramebufferSamplePosition selects. Minimum-
// footprint samples use hard ownership; larger footprints anti-alias against
// the texel across each edge instead of inheriting the game-resolution grid.

in vec2 CanvasPositionFromCenter;

layout (binding = 0) uniform sampler2D canvasColors;

layout (std140, binding = 2) uniform FrameDataGuiCanvasToScreen {
    mat4 mpMatrix;
    // Screen pixels covered by one canvas texel on each axis.
    vec2 texelScreenPx;
    // TrixelSampleLayout of the canvas: 1 displays lattice triangles, anything
    // else the rectangular texels of a full-resolution GUI canvas.
    int sampleLayout;
    int _pad;
};

out vec4 FragColor;

#include "ir_gui_canvas_sample.glsl"

void main() {
    vec2 p = CanvasPositionFromCenter + 0.5 * vec2(textureSize(canvasColors, 0));
    vec4 color = sampleGuiCanvas(p, texelScreenPx, sampleLayout);
    if (color.a < 1.0 / 255.0) {
        discard;
    }
    // Straight alpha out: the screen blend is (srcAlpha, 1 - srcAlpha).
    FragColor = vec4(color.rgb / color.a, color.a);
}
