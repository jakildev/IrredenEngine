#version 450 core
layout(location = 0) in vec2 aPos;

struct ScreenTextInstance {
    ivec2 origin;
    ivec2 size;
    ivec2 atlasOrigin;
    ivec2 atlasSize;
    uint color;
    uint kind;
    uint scale;
    uint page;
};
layout(std430, binding = 12) readonly buffer ScreenTextInstances {
    ScreenTextInstance instances[];
};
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

out vec2 PixelPosition;
out vec2 AtlasPosition;
flat out vec4 GlyphColor;
flat out uint InstanceKind;

void main() {
    ScreenTextInstance instance = instances[firstInstance + gl_InstanceID];
    vec2 corner = aPos + vec2(0.5);
    PixelPosition = vec2(instance.origin) + corner * vec2(instance.size);
    AtlasPosition = vec2(instance.atlasOrigin) + corner * vec2(instance.atlasSize);
    GlyphColor = unpackUnorm4x8(instance.color);
    InstanceKind = instance.kind;
    gl_Position = vec4(PixelPosition.x / viewport.x * 2.0 - 1.0,
        1.0 - PixelPosition.y / viewport.y * 2.0, 0.0, 1.0);
}
