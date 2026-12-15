// FrameDataFramebufferGlitch, shared by v_framebuffer_glitch.glsl
// and f_framebuffer_glitch.glsl.
layout (std140, binding = 2) uniform FrameDataFramebufferGlitch {
    mat4 mvpMatrix;
    // Period tick low/high words, then hold tick low/high words.
    uvec4 tickWords;
    // seed, cell threshold, depth probe start, depth enabled.
    uvec4 hashInputs;
    // Framebuffer pixels per trixel (xy) and per cell (zw).
    ivec4 trixelStep;
    // Band counts: tear, hold, cells; then the bar count.
    ivec4 counts;
    // Split and depth-tear x offsets in framebuffer pixels.
    ivec4 offsets;
    // Depth-hold blend, depth half-width (normalized depth), bar strength.
    vec4 strengths;
    // Rows [x, y) of each band; tear bands carry their x shift in z.
    ivec4 tearBands[6];
    ivec4 holdBands[6];
    ivec4 cellBands[6];
    ivec4 barRows;
    ivec4 barColours;
};
