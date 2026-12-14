#include <metal_stdlib>
using namespace metal;

#include "ir_gui_canvas_sample.metal"

struct ScreenTextInstance {
    int2 origin;
    int2 size;
    int2 atlasOrigin;
    int2 atlasSize;
    uint color;
    uint kind;
    uint scale;
    uint page;
};
struct ScreenTextFrameData {
    float2 viewport;
    float2 canvasOrigin;
    float2 texelScreenPx;
    int sampleLayout;
    uint firstInstance;
    int framebufferTarget;
    int padding0;
    int padding1;
    int padding2;
};
struct VertexIn {
    float2 position [[attribute(0)]];
};
struct VertexOut {
    float4 position [[position]];
    float2 pixelPosition;
    float2 atlasPosition;
    float4 glyphColor [[flat]];
    uint kind [[flat]];
};

vertex VertexOut v_screen_text(
    VertexIn in [[stage_in]], uint instanceId [[instance_id]],
    const device ScreenTextInstance *instances [[buffer(12)]],
    constant ScreenTextFrameData &frame [[buffer(2)]]
) {
    ScreenTextInstance instance = instances[frame.firstInstance + instanceId];
    float2 corner = in.position + float2(0.5f);
    VertexOut out;
    out.pixelPosition = float2(instance.origin) + corner * float2(instance.size);
    out.atlasPosition = float2(instance.atlasOrigin) + corner * float2(instance.atlasSize);
    out.glyphColor = float4(instance.color & 255u, (instance.color >> 8u) & 255u,
        (instance.color >> 16u) & 255u, instance.color >> 24u) / 255.0f;
    out.kind = instance.kind;
    // The shared quad convention uses bottom-up clip coordinates before the Metal adapter.
    // The main framebuffer's rows run up the screen, so a draw into it keeps them.
    out.position = float4(out.pixelPosition / frame.viewport * 2.0f - 1.0f, 0.0f, 1.0f);
    if (frame.framebufferTarget == 0) {
        out.position.y = -out.position.y;
    }
    return out;
}

fragment float4 f_screen_text(
    VertexOut in [[stage_in]], texture2d<float> canvasColors [[texture(0)]],
    texture2d<float> glyphAtlas [[texture(1)]],
    constant ScreenTextFrameData &frame [[buffer(2)]]
) {
    if (in.kind == 1u) {
        const float4 color = sampleGuiCanvas(canvasColors,
            (in.pixelPosition - frame.canvasOrigin) / frame.texelScreenPx,
            frame.texelScreenPx, frame.sampleLayout);
        if (color.a < 1.0f / 255.0f) {
            discard_fragment();
        }
        return float4(color.rgb / color.a, color.a);
    }
    const float coverage = glyphAtlas.read(uint2(floor(in.atlasPosition))).r;
    return float4(in.glyphColor.rgb, in.glyphColor.a * coverage);
}
