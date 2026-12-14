// FrameDataImageToFramebuffer, shared by v_image_to_framebuffer.glsl
// and f_image_to_framebuffer.glsl.
#include "ir_canvas_image_command.glsl"

layout (std140, binding = 2) uniform FrameDataImageToFramebuffer {
    ivec2 targetSize;
    ivec2 padding;
    CanvasImageCommand command;
};
