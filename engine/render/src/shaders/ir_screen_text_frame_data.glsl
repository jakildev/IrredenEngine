// ScreenTextFrameData, shared by v_screen_text.glsl
// and f_screen_text.glsl.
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
