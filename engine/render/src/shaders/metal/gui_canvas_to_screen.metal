#include <metal_stdlib>
using namespace metal;

#include "ir_gui_canvas_sample.metal"

// Screen-resolution composite of the GUI canvas; mirrors
// shaders/v_gui_canvas_to_screen.glsl + f_gui_canvas_to_screen.glsl. Each texel
// displays as the lattice triangle localTrixelFramebufferSamplePosition
// selects. Minimum-footprint samples use hard ownership; larger footprints
// anti-alias analytically against the texel across each edge.

struct VertexIn {
    float2 position [[attribute(0)]];
};

struct FrameDataGuiCanvasToScreen {
    float4x4 mpMatrix;
    // Screen pixels covered by one canvas texel on each axis.
    float2 texelScreenPx;
    // TrixelSampleLayout of the canvas: 1 displays lattice triangles, anything
    // else the rectangular texels of a full-resolution GUI canvas.
    int sampleLayout;
    int _pad;
};

struct VertexOut {
    float4 position [[position]];
    float2 canvasPositionFromCenter;
};

vertex VertexOut v_gui_canvas_to_screen(
    VertexIn in [[stage_in]],
    texture2d<float> canvasColors [[texture(0)]],
    constant FrameDataGuiCanvasToScreen& frameData [[buffer(2)]]
) {
    VertexOut out;
    const float2 canvasSize = float2(canvasColors.get_width(), canvasColors.get_height());
    out.position = frameData.mpMatrix * float4(in.position, 1.0, 1.0);
    out.position.y = -out.position.y;
    // The clip negation above already puts canvas row 0 at the top of the
    // screen target, so unlike the framebuffer gather the canvas V is not
    // flipped here.
    out.canvasPositionFromCenter = float2(in.position.x, in.position.y) * canvasSize;
    return out;
}

fragment float4 f_gui_canvas_to_screen(
    VertexOut in [[stage_in]],
    texture2d<float> canvasColors [[texture(0)]],
    constant FrameDataGuiCanvasToScreen& frameData [[buffer(2)]]
) {
    const int2 canvasSize = int2(canvasColors.get_width(), canvasColors.get_height());
    const float2 p = in.canvasPositionFromCenter + 0.5f * float2(canvasSize);
    const float4 color = sampleGuiCanvas(canvasColors, p, frameData.texelScreenPx, frameData.sampleLayout);
    if (color.a < 1.0f / 255.0f) {
        discard_fragment();
    }
    // Straight alpha out: the screen blend is (srcAlpha, 1 - srcAlpha).
    return float4(color.rgb / color.a, color.a);
}
