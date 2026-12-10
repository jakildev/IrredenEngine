#include "ir_glsl_dialect.metal"

// Route (b): both entry declarations and the backend origin adapters are written by hand;
// each stage's body is the GLSL body, compiled inside a context struct.

struct VertexIn {
    float2 position [[attribute(0)]];
    float2 texCoords [[attribute(1)]];
};

struct FrameDataFramebuffer {
    float4x4 model;
    float2 textureOffset;
};

struct VertexOut {
    float4 position [[position]];
    float2 texCoords;
};

struct FramebufferToScreenVertexContext {
    float2 aPos;
    float2 aTexCoords;
    sampler2D screenTexture;
    constant float4x4 &model;
    constant float2 &textureOffset;
    float2 TexCoords;
    float4 gl_Position;

#include "../v_framebuffer_to_screen_body.glsl"
};

struct FramebufferToScreenFragmentContext {
    float2 TexCoords;
    sampler2D screenTexture;
    float4 FragColor;

#include "../f_framebuffer_to_screen_body.glsl"
};

vertex VertexOut v_framebuffer_to_screen(
    VertexIn in [[stage_in]],
    texture2d<float> screenTexture [[texture(0)]],
    constant FrameDataFramebuffer& frameData [[buffer(2)]]
) {
    constexpr sampler screenSampler(coord::normalized, address::clamp_to_edge, filter::nearest);
    FramebufferToScreenVertexContext context{
        in.position,
        float2(in.texCoords.x, 1.0 - in.texCoords.y),
        sampler2D{screenTexture, screenSampler},
        frameData.model,
        frameData.textureOffset,
        float2(0.0),
        float4(0.0)
    };
    context.main();
    VertexOut out;
    out.position = context.gl_Position;
    out.position.y = -out.position.y;
    out.texCoords = context.TexCoords;
    return out;
}

fragment float4 f_framebuffer_to_screen(
    VertexOut in [[stage_in]],
    texture2d<float> screenTexture [[texture(0)]]
) {
    constexpr sampler screenSampler(coord::normalized, address::clamp_to_edge, filter::nearest);
    FramebufferToScreenFragmentContext context{
        in.texCoords, sampler2D{screenTexture, screenSampler}, float4(0.0)
    };
    context.main();
    return context.FragColor;
}
