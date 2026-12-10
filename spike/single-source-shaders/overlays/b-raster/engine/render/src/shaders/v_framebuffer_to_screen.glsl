/*
 * Project: Irreden Engine
 * File: v_framebuffer_to_screen.glsl
 * Author: Evin Killian jakildev@gmail.com
 * Created Date: October 2023
 * -----
 * Modified By: <your_name> <Month> <YYYY>
 */

#version 450 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aTexCoords;

out vec2 TexCoords;

layout (binding = 0) uniform sampler2D screenTexture;
layout (binding = 1) uniform sampler2D depthTexture;

layout (std140, binding = 2) uniform FrameData {
    mat4 model;
    vec2 textureOffset;
};

#include "v_framebuffer_to_screen_body.glsl"
