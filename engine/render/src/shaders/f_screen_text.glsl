#version 450 core
layout(binding = 0) uniform sampler2D canvasColors;
layout(binding = 1) uniform sampler2D glyphAtlas;
layout(std140, binding = 2) uniform ScreenTextFrameData {
    vec2 viewport;
    vec2 canvasOrigin;
    vec2 texelScreenPx;
    int sampleLayout;
    uint firstInstance;
    int framebufferTarget;
    int padding0;
    int padding1;
    int padding2;
};

#include "ir_gui_canvas_sample.glsl"

in vec2 PixelPosition;
in vec2 AtlasPosition;
flat in vec4 GlyphColor;
flat in uint InstanceKind;
out vec4 FragColor;

void main() {
    if (InstanceKind == 1u) {
        vec4 color = sampleGuiCanvas((PixelPosition - canvasOrigin) / texelScreenPx,
            texelScreenPx, sampleLayout);
        if (color.a < 1.0 / 255.0) {
            discard;
        }
        FragColor = vec4(color.rgb / color.a, color.a);
    } else {
        float coverage = texelFetch(glyphAtlas, ivec2(floor(AtlasPosition)), 0).r;
        FragColor = vec4(GlyphColor.rgb, GlyphColor.a * coverage);
    }
}
